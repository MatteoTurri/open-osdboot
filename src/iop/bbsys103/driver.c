/* The Sys1 disc service fills records requested through the authentication image. */

#include <kernel.h>
#include <cdvdman.h>
#include <ioman.h>
#include <sysclib.h>
#include "image.h"
#include "../bbsys/random.h"

#define SYS1_PRIORITY   80
#define SYS1_STACK_SIZE 0x1000

#define CMD_DISC_ID     0x01
#define CMD_TITLE_ID    0x02
#define CMD_ERROR       0x04
#define CMD_KEEP_MASK   0xf0
#define POLL_USEC       500000

#define CNF_LIMIT       1024
#define CNF_PATH_SIZE   21
#define BOOT_NAME_LEN   11

ModuleInfo Module = { "Sys1_driver03", 0x0200 };

static int sys1_thread_id;

static int sys1_load(int argc, char *argv[]);
static int sys1_unload(int argc, char *argv[]);
static int sys1_thread(void *arg);

int start(int argc, char *argv[])
{
	if (argc >= 0)
		return sys1_load(argc, argv);
	else
		return sys1_unload(-argc, argv);
}

static int sys1_load(int argc, char *argv[])
{
	struct ThreadParam param;

	param.attr = TH_C;
	param.entry = (void (*)())sys1_thread;
	param.initPriority = SYS1_PRIORITY;
	param.stackSize = SYS1_STACK_SIZE;
	param.option = 0;
	sys1_thread_id = CreateThread(&param);
	if (sys1_thread_id <= 0)
		goto fail;
	if (StartThread(sys1_thread_id, 0) != 0)
		goto fail;
	return REMOVABLE_RESIDENT_END;

fail:
	if (sys1_thread_id > 0)
		DeleteThread(sys1_thread_id);
	return NO_RESIDENT_END;
}

static int sys1_unload(int argc, char *argv[])
{
	if (TerminateThread(sys1_thread_id) != 0)
		goto fail;
	if (DeleteThread(sys1_thread_id) != 0)
		goto fail;
	return NO_RESIDENT_END;

fail:
	return REMOVABLE_RESIDENT_END;
}

/* The two halves decode to the path of SYSTEM.CNF on cdrom0. */
static void system_cnf_path(char *path)
{
	u_int i;
	u_char left[] = {
		0x39,
		0xb4,
		0xf3,
		0x3a,
		0x1c,
		0xbe,
		0xeb,
		0x33,
		0x1d,
		0xe1,
		0x27,
		0x0e,
		0x28,
		0x3a,
		0xff,
		0x11,
		0x43,
		0x80,
		0x8c,
		0x11,
		0xfb,
	};
	u_char right[] = {
		0x5a,
		0xd0,
		0x81,
		0x55,
		0x71,
		0x8e,
		0xd1,
		0x6f,
		0x4e,
		0xb8,
		0x74,
		0x5a,
		0x6d,
		0x77,
		0xd1,
		0x52,
		0x0d,
		0xc6,
		0xb7,
		0x20,
		0xfb,
	};

	for (i = 0; i < sizeof(left); i++)
		path[i] = left[i] ^ right[i];
	path[sizeof(left) - 1] = 0; /* redundant as written */
}

/* Takes the nine letters and digits of a boot name of the form XXXX_123.45. */
static int read_title_id(char *title)
{
	int fd = -1; /* redundant as written */
	int size = -1;
	char data[CNF_LIMIT];
	char *p;
	int i;
	char path[CNF_PATH_SIZE];

	system_cnf_path(path);
	fd = open(path, 0);
	if (fd < 0)
		goto fail;
	size = lseek(fd, 0, SEEK_END);
	if (size < 0)
		goto fail;
	if (size > CNF_LIMIT)
		size = CNF_LIMIT;
	if (lseek(fd, 0, SEEK_SET) < 0)
		goto fail;
	if (read(fd, data, size) < 0) /* NOTE: bug: a short read leaves part of the buffer uninitialized. */
		goto fail;
	if (close(fd) < 0)
		goto fail;
	fd = -1;

	p = data;
	i = 0;
	while (*p != '\n' && i < size) { /* NOTE: bug: both scans read a byte before checking the limit. */
		p++;
		i++;
	}
	if (i == size)
		goto fail;
	*p = 0;
	p = data;
	i = 0;
	while (*p != ':' && i < size) { /* NOTE: bug: the colon scan can run past the first line. */
		p++;
		i++;
	}
	if (i == size)
		goto fail;
	p += 2;
	if (strlen(p) < BOOT_NAME_LEN)
		goto fail;
	strncpy(title, p, 4);
	strncpy(title + 4, p + 5, 3);
	strncpy(title + 7, p + 9, 2);
	RAND_FILL(data, size);
	RAND_FILL(path, sizeof(path));
	return TITLE_ID_SIZE;

fail:
	if (fd >= 0)
		close(fd);
	RAND_FILL(data, size);
	RAND_FILL(path, sizeof(path));
	return -1;
}

static int sys1_thread(void *arg)
{
	int type;
	volatile u_char *command;
	union {
		u_int word;
		u_char bytes[DISC_ID_SIZE];
	} id;
	u_char title[TITLE_ID_SIZE];
	sceCdCLOCK clock;
	u_char *disc_slot;
	u_char *title_slot;
	u_char disc_record[REC_SIZE];
	u_char title_record[REC_SIZE];
	u_char header[AUTH_HEAD_SIZE];
	u_char *location;
	u_char *image;
	u_char key[] = AUTH_OFFSET_KEY;
	u_char offset_key[DES_KEY_SIZE];
	union {
		u_char bytes[DES_BLOCK_SIZE];
		u_int words[2];
	} offset;

	rnd_init();
	location = (u_char *)AUTH_OFFSET_ADDR;
	des_ecb_enc(key, key + DES_KEY_SIZE, offset_key, 1);
	des_ecb_dec(location, offset_key, offset.bytes, 1);
	image = (u_char *)(offset.words[0] ^ offset.words[1]);
	location = NULL; /* redundant as written */
	RAND_FILL(key, 2 * DES_KEY_SIZE);
	RAND_FILL(offset_key, DES_KEY_SIZE);
	RAND_FILL(offset.bytes, DES_BLOCK_SIZE);

	if (key_header_make(header, AUTH_HEAD_SIZE, AUTH_HEAD_SIZE) < 0)
		return 0;
	if (memcmp(image, header, AUTH_HEAD_SIZE) != 0)
		return 0;
	RAND_FILL(header, sizeof(header));
	if (image_command(&command, image, AUTH_HEAD_SIZE, AUTH_IMAGE_SIZE) < 0)
		return 0;
	*command &= CMD_KEEP_MASK;

	/* The client posts requests in the low nibble of the shared command byte. */
	while (1) {
		if (!(*command & CMD_DISC_ID) && !(*command & CMD_TITLE_ID)) {
			DelayThread(POLL_USEC);
			continue;
		}
		sceCdInit(SCECdINIT);
		sceCdDiskReady(CD_READY_WAIT);
		type = sceCdGetDiskType();
		if (type != SCECdPS2DVD && type != SCECdPS2CD && type != SCECdPS2CDDA)
			goto fail;
		if (type == SCECdPS2DVD)
			sceCdMmode(SCECdDVD);
		else
			sceCdMmode(SCECdCD);
		sceCdDiskReady(CD_READY_WAIT);
		if (sceCdReadClock(&clock) != 1)
			goto fail;
		if (*command & CMD_DISC_ID) {
			if (!sceCdReadDiskID(&id.word))
				goto fail;
			if (disc_record_slot(&disc_slot, image, AUTH_HEAD_SIZE, AUTH_IMAGE_SIZE) < 0)
				goto fail;
			if (make_disc_record(disc_record, id.bytes, (u_char *)&clock) < 0)
				goto fail;
			memcpy(disc_slot, disc_record, REC_SIZE);
		}
		if (*command & CMD_TITLE_ID) {
			if (read_title_id((char *)title) < 0)
				goto fail;
			if (title_record_slot(&title_slot, image, AUTH_HEAD_SIZE, AUTH_IMAGE_SIZE) < 0)
				goto fail;
			if (make_title_record(title_record, title, (u_char *)&clock) < 0)
				goto fail;
			memcpy(title_slot, title_record, REC_SIZE);
		}
		*command &= CMD_KEEP_MASK;
		RAND_FILL(id.bytes, sizeof(id.bytes));
		RAND_FILL(title, sizeof(title));
		RAND_FILL(&clock, DES_BLOCK_SIZE);
		disc_slot = NULL; /* redundant as written */
		title_slot = NULL; /* redundant as written */
		RAND_FILL(disc_record, sizeof(disc_record));
		RAND_FILL(title_record, sizeof(title_record));
		continue;

fail:
		*command = (*command & CMD_KEEP_MASK) + CMD_ERROR;
		RAND_FILL(id.bytes, sizeof(id.bytes));
		RAND_FILL(title, sizeof(title));
		RAND_FILL(&clock, DES_BLOCK_SIZE);
		disc_slot = NULL; /* redundant as written */
		title_slot = NULL; /* redundant as written */
		RAND_FILL(disc_record, sizeof(disc_record));
		RAND_FILL(title_record, sizeof(title_record));
		continue; /* redundant as written */
	}
	return 0; /* redundant as written */
}
