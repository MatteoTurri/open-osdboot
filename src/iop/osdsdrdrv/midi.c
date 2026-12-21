/* osdsdrdrv: Sequence playback and sample bank transfers for the MIDI server. */

#include <ioman.h>
#include <kerror.h>
#include <cslmidi.h>
#include <midi_common.h>
#include <modhsyn.h>
#include <modmidi.h>
#include <stdio.h>
#include <sysclib.h>
#include <sysmem.h>
#include <timrman.h>
#include "driver.h"
#include "midi.h"

#define TICK_USEC 4167
#define MIDI_STACK_SIZE 0x800
#define SEQUENCE_BYTES 1024
#define DIRECT_CAPACITY (SDR_STREAM_SIZE - sizeof(sceCslMidiStream) - sizeof(int))
#define MIDI_TRANSFER_CHANNEL 1
#define RESERVED_VOICES (3 << 22)
#define STOP_VOICES ((1 << 20) - 1)
#define FILE_ERROR "file open failed. %s \n"
#define TRANSFER_ERROR "sceHSyn_VoisTrans Error\n"

typedef struct {
	int thread, id;
	u_int interval;
} MidiTimer;

typedef struct {
	sceCslMidiStream output;
	u_char data[DIRECT_CAPACITY];
	int pending;
} DirectInput;

static int playback_mode = SEQUENCE_MODE;
static sceCslCtx sequencer;
static sceCslBuffGrp sequence_lists[2];
static sceCslBuffCtx sequence_inputs[2], sequence_outputs[1];
static struct {
	sceCslMidiStream output;
	u_char data[SEQUENCE_BYTES];
} messages;
static sceMidiEnv sequence_env;
static sceCslCtx synth;
static sceCslBuffGrp synth_lists[1];
static sceCslBuffCtx synth_inputs[4];
static sceHSynEnv synth_env[2];
static DirectInput direct, submitted;

int sdr_midi_thread_id, osd_sdr_shutdown_sema, sdr_transfer_size, midi_status_flags, sdr_stop_requested;
u_char *transfer_data;
MidiTimer midi_timer;
sceHSyn_VoiceStat sdr_monitor;

u_int midi_alarm(void *arg)
{
	MidiTimer *timer = arg;

	iWakeupThread(timer->thread);
	return timer->interval;
}

int midi_thread(void)
{
	while (!sdr_stop_requested) {
		SleepThread();
		if (direct.pending) {
			memcpy(&submitted, &direct, sizeof(direct));
			direct.pending = 0;
		}
		if (playback_mode == SONG_MODE) {
			midi_status_flags = sceMidi_GetEnv(&sequencer, 0)->status;
			if (midi_status_flags == sceMidiStat_ready)
				midi_status_flags = 0;
			else if (!(midi_status_flags & sceMidiSongStat_inPlay) && !sdr_monitor.pendingVoiceCount
			    && !sdr_monitor.workVoiceCount)
				midi_status_flags = 0;
		} else {
			midi_status_flags = sceMidi_isInPlay(&sequencer, 0);
		}
		sceMidi_ATick(&sequencer);
		sceHSyn_ATick(&synth);
	}
	if (SignalSema(osd_sdr_shutdown_sema))
		printf("SignalSema Error!\n");
	return 0;
}

int create_midi_thread(void)
{
	struct ThreadParam thread;
	struct ThreadInfo info;
	int id;

	ReferThreadStatus(TH_SELF, &info);
	thread.attr = TH_C;
	thread.entry = (void (*)())midi_thread;
	thread.initPriority = info.currentPriority - 1;
	thread.stackSize = MIDI_STACK_SIZE;
	thread.option = 0;
	id = CreateThread(&thread);
	return id;
}

int setup_midi_timer(MidiTimer *timer)
{
	SysClock clock;
	int id;

	USec2SysClock(TICK_USEC, &clock);
	timer->interval = clock.low;
	id = AllocHardTimer(TC_SYSCLOCK, 32, 1);
	if (id <= 0) {
		printf("Can NOT allocate hard timer ...\n");
		return -1;
	}
	timer->id = id;
	if (SetTimerHandler(id, timer->interval, midi_alarm, timer)) {
		printf("Can NOT set timeup timer handler ...\n");
		return -1;
	}
	if (SetupHardTimer(id, TC_SYSCLOCK, TM_NO_GATE, 1)) {
		printf("Can NOT setup hard timer ...\n");
		return -1;
	}
	return 0;
}

int start_midi_timer(MidiTimer *timer)
{
	if (StartHardTimer(timer->id)) {
		printf("Can NOT start hard timer ...\n");
		return -1;
	}
	return 0;
}

int free_midi_timer(MidiTimer *timer)
{
	if (FreeHardTimer(timer->id)) {
		printf("Can NOT free hard timer ...\n");
		return -1;
	}
	return 0;
}

int stop_midi_timer(MidiTimer *timer)
{
	int result = StopHardTimer(timer->id);

	if (result && result != KE_TIMER_NOT_INUSE) {
		printf("Can NOT stop hard timer ...\n");
		return -1;
	}
	return 0;
}

int accept_meta(u_char type, u_char *data, u_int length, u_int arg)
{
	return 1;
}

int accept_control(sceMidiLoopInfo *info, u_int arg)
{
	return 1;
}

u_int transpose_note(u_int message, u_int arg)
{
	if ((message & MIDI_STATUS_MASK) == MIDI_NOTE_ON || (message & MIDI_STATUS_MASK) == MIDI_NOTE_OFF)
		message += 4 << 8;
	return message;
}

void init_contexts(void)
{
	submitted.output.buffsize = DIRECT_CAPACITY;
	submitted.output.validsize = 0;
	direct.output.buffsize = DIRECT_CAPACITY;
	direct.output.validsize = 0;

	sequencer.callBack = sequencer.extmod = NULL;
	sequencer.buffGrpNum = 2;
	sequencer.buffGrp = sequence_lists;
	sequence_lists[0].buffNum = 2;
	sequence_lists[0].buffCtx = sequence_inputs;
	sequence_lists[1].buffNum = 1;
	sequence_lists[1].buffCtx = sequence_outputs;
	sequence_inputs[0].sema = 0;
	sequence_inputs[0].buff = NULL;
	sequence_inputs[1].sema = 0;
	sequence_inputs[1].buff = &sequence_env;
	sequence_outputs[0].sema = 0;
	sequence_outputs[0].buff = &messages;
	messages.output.buffsize = sizeof(messages);
	messages.output.validsize = 0;

	synth.callBack = synth.extmod = NULL;
	synth.buffGrpNum = 1;
	synth.buffGrp = synth_lists;
	synth_lists[0].buffNum = 4;
	synth_lists[0].buffCtx = synth_inputs;
	synth_inputs[0].sema = 0;
	synth_inputs[0].buff = &messages;
	synth_inputs[1].sema = 0;
	synth_inputs[1].buff = &synth_env[0];
	synth_inputs[2].sema = 0;
	synth_inputs[2].buff = &submitted;
	synth_inputs[3].sema = 0;
	synth_inputs[3].buff = &synth_env[1];
	return;
}

int get_file_size(const char *path)
{
	long size;
	int fd;

	fd = open(path, O_RDONLY);
	if (fd < 0) {
		printf(FILE_ERROR, path);
		return -1;
	}
	if ((size = lseek(fd, 0, SEEK_END)) < 0) { /* NOTE: bug: both seek errors leak fd. */
		printf(FILE_ERROR, path);
		return -1;
	}
	if (lseek(fd, 0, SEEK_SET) < 0) {
		printf(FILE_ERROR, path);
		return -1;
	}
	close(fd);
	return size;
}

int load_sequence(void *sequence, int mode, int song)
{
	int channel;

	sequencer.buffGrp[0].buffCtx[0].buff = sequence;
	if (sceMidi_Load(&sequencer, 0)) {
		printf("sceMidi_Load(%d) error\n", channel); /* NOTE: bug: channel is uninitialized. */
		return 1;
	}
	sequence_env.chMsgCallBack = NULL;
	sequence_env.chMsgCallBackPrivateData = (u_int)&messages;
	sequence_env.metaMsgCallBack = accept_meta;
	sequence_env.metaMsgCallBackPrivateData = (u_int)&messages;
	sequence_env.repeatCallBack = accept_control;
	sequence_env.repeatCallBackPrivateData = (u_int)&messages;
	sequence_env.excOutPort = 1;
	for (channel = 0; channel < MIDI_CHANNELS; channel++)
		sequence_env.outPort[channel] = 1;

	if (mode == SONG_MODE) {
		playback_mode = SONG_MODE;
		midi_status_flags = sceMidiStat_ready;
		if (sceMidi_SelectSong(&sequencer, 0, song)) {
			printf("sceMidi_SelectSong Error:%d\n", song);
			return 1;
		}
		if (sceMidi_SongSetLocation(&sequencer, 0, 0, sceMidi_SSL_Now | sceMidi_SSL_WithPreCommand)) {
			printf("sceMidi_songSetLocation Error\n");
			return 1;
		}
	} else {
		playback_mode = SEQUENCE_MODE;
		if (sceMidi_SelectMidi(&sequencer, 0, 0)) {
			printf("sceMidi_SelectMidi Error\n");
			return 1;
		}
		if (sceMidi_MidiSetLocation(&sequencer, 0, 0)) {
			printf("sceMidi_MidiSetLocation Error\n");
			return 1;
		}
	}
	return 0;
}

int transfer_bank_file(BankTransfer *bank)
{
	int remainder, blocks, fd, bytes, offset = 0;

	blocks = bank->size / sdr_transfer_size;
	remainder = bank->size - blocks * sdr_transfer_size; /* redundant as written */
	fd = open(bank->path, O_RDONLY);
	if (fd < 0) {
		printf("bd file open failed. %s \n", bank->path);
		return -1;
	}
	printf(" bd file open %s \n", bank->path);
	while (1) {
		bytes = read(fd, transfer_data,
		    sdr_transfer_size); /* NOTE: bug: read errors become unsigned transfer sizes. */
		if (sceHSyn_VoisTrans(MIDI_TRANSFER_CHANNEL, transfer_data, bank->destination + offset, bytes)) {
			printf(TRANSFER_ERROR);
			return -1; /* NOTE: bug: leaks fd. */
		}
		offset += bytes;
		if (bytes != sdr_transfer_size)
			break;
	}
	close(fd);
	return offset;
}

int transfer_bank(BankTransfer *bank)
{
	if (sceHSyn_VoisTrans(MIDI_TRANSFER_CHANNEL, bank->data, bank->destination, bank->size)) {
		printf(TRANSFER_ERROR);
		return -1;
	}
	return 0;
}

int load_bank(int index, BankTransfer *bank)
{
	int i;

	for (i = 0; i < 2; i++) {
		synth_env[i].priority = 0;
		synth_env[i].lfoWaveNum = 0;
		synth_env[i].lfoWaveTbl = NULL;
		synth_env[i].velocityMapNum = 0;
		synth_env[i].velocityMapTbl = NULL;
	}
	if (sceHSyn_Load(&synth, index, bank->destination, bank->header, 0)) {
		printf("sceHSyn_Load(%d) error\n", 0);
		return -1;
	}
	sceHSyn_SetVoiceStatBuffer(&sdr_monitor);
	return 0;
}

void set_voice_priority(int index, int priority)
{
	synth_env[index].priority = priority & 0xff;
	synth_env[index].maxPolyphony = (priority & 0xff00) >> 8;
	return;
}

void set_midi_volume(int index, int volume)
{
	sceHSyn_SetVolume(&synth, index, volume);
	return;
}

int init_midi(int size)
{
	int state;
	struct SemaParam sema;
	u_int mask[sceHSyn_NumCore];

	sdr_transfer_size = size;
	CpuSuspendIntr(&state);
	transfer_data = AllocSysMemory(ALLOC_FIRST, size, NULL);
	CpuResumeIntr(state);
	sema.attr = SA_THPRI;
	sema.initCount = 0;
	sema.maxCount = 1;
	sdr_stop_requested = 0;
	osd_sdr_shutdown_sema = CreateSema(&sema); /* NOTE: bug: sema.option is uninitialized. */
	if (osd_sdr_shutdown_sema <= 0)
		printf("CreateSema Error\n");
	sdr_midi_thread_id = create_midi_thread();
	midi_timer.thread = sdr_midi_thread_id;
	StartThread(sdr_midi_thread_id, 0);
	setup_midi_timer(&midi_timer);
	init_contexts();
	if (sceHSyn_Init(&synth, TICK_USEC)) {
		printf("sceHSyn_Init Error\n");
		return 1;
	}
	if (sceMidi_Init(&sequencer, TICK_USEC)) {
		printf("sceMidi_Init Error\n");
		return 1;
	}
	mask[0] = RESERVED_VOICES;
	mask[1] = 0;
	sceHSyn_SetReservVoice(mask);
	start_midi_timer(&midi_timer);
	return (int)&direct;
}

int shutdown_midi(int arg)
{
	int state;

	sdr_stop_requested = 1;
	if (osd_sdr_shutdown_sema > 0 && WaitSema(osd_sdr_shutdown_sema)) {
		printf("WaitSema Error!\n");
		return 1;
	}
	if (sdr_midi_thread_id > 0 && DeleteThread(sdr_midi_thread_id)) {
		printf("DeleteThread Error!\n");
		return 1;
	}
	sdr_midi_thread_id = 0;
	if (osd_sdr_shutdown_sema > 0 && DeleteSema(osd_sdr_shutdown_sema)) {
		printf("DeleteSema Error!\n");
		return 1;
	}
	osd_sdr_shutdown_sema = 0;
	CpuSuspendIntr(&state);
	if (transfer_data)
		FreeSysMemory(transfer_data);
	transfer_data = NULL;
	CpuResumeIntr(state);
	if (midi_timer.id > 0) {
		stop_midi_timer(&midi_timer);
		free_midi_timer(&midi_timer);
		midi_timer.id = 0;
	}
	return 0;
}

int stop_midi(int arg)
{
	u_int mask[sceHSyn_NumCore];

	if (playback_mode == SONG_MODE) {
		if (sceMidi_SongPlaySwitch(&sequencer, 0, sceMidi_SongPlayStop)) {
			printf("sceMidi_SongPlaySwitch Error\n");
			return 1;
		}
	} else {
		if (sceMidi_MidiPlaySwitch(&sequencer, 0, sceMidi_MidiPlayStop)) {
			printf("sceMidi_MidiPlaySwitch Error\n");
			return 1;
		}
	}
	mask[0] = RESERVED_VOICES;
	mask[1] = STOP_VOICES;
	sceHSyn_SetReservVoice(mask);
	return 0;
}

int midi_status(void)
{
	return midi_status_flags;
}

int seek_midi(int position)
{
	if (playback_mode == SONG_MODE) {
		if (sceMidi_SongSetLocation(&sequencer, 0, position, sceMidi_SSL_Now | sceMidi_SSL_WithPreCommand)) {
			printf("sceMidi_SongSetLocation Error\n");
			return 1;
		}
	} else {
		if (sceMidi_MidiSetLocation(&sequencer, 0, position)) {
			printf("sceMidi_MidiSetLocation Error\n");
			return 1;
		}
	}
	return 0;
}

int play_midi(int arg)
{
	u_int mask[sceHSyn_NumCore];

	mask[0] = RESERVED_VOICES;
	mask[1] = 0;
	sceHSyn_SetReservVoice(mask);
	if (playback_mode == SONG_MODE) {
		if (sceMidi_SongPlaySwitch(&sequencer, 0, sceMidi_SongPlayStart)) {
			printf("sceMidi_SongPlaySwitch Error\n");
			return 1;
		}
	} else {
		if (sceMidi_MidiPlaySwitch(&sequencer, 0, sceMidi_MidiPlayStart)) {
			printf("sceMidi_MidiPlaySwitch Error\n");
			return 1;
		}
	}
	return 0;
}
