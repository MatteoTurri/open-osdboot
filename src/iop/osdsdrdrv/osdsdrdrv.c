/* osdsdrdrv: Sound server startup and thread priorities. */

#include <ctype.h>
#include <kerror.h>
#include <sif.h>
#include <sifrpc.h>
#include <stdio.h>
#include <sysclib.h>
#include "driver.h"

#define PRIORITY_ARG "thpri="
#define PRIORITY_LEN (sizeof(PRIORITY_ARG) - 1)
#define BAD_PRIORITY " SDR driver error: invalid priority %d\n"
#define CALLBACK_WARNING " SDR driver error: callback th. priority is higher than main th. priority.\n"
#define MAIN_STACK_SIZE 0x800
#define RPC_STACK_SIZE 0x1000
#define LOOP_STACK_SIZE 0x2000

ModuleInfo Module = { "sdr_driver", 0x0105 };

int main_priority, callback_thread_priority;
int main_thread_id, callback_thread_id, sdr_loop_id;

int start(int argc, char **argv)
{
	struct ThreadParam thread;
	int i, priority;
	char *arg;

	FlushDcache();
	printf("SDR driver version 2.0.0 (C)SCEI\n");
	main_priority = SDR_PRIORITY;
	callback_thread_priority = SDR_PRIORITY;
	main_thread_id = 0;
	callback_thread_id = 0;
	for (i = 1; i < argc; i++) {
		if (!strncmp(PRIORITY_ARG, argv[i], PRIORITY_LEN)) {
			arg = argv[i] + PRIORITY_LEN;
			if (isdigit(*arg)) {
				priority = strtol(arg, NULL, 10);
				if (priority < SDR_MIN_PRIORITY || priority > SDR_MAX_PRIORITY) {
					printf(BAD_PRIORITY, priority);
					priority = SDR_PRIORITY;
				}
				main_priority = priority;
			}
			while (isdigit(*arg))
				arg++;
			if (*arg == ',' && isdigit(arg[1])) {
				arg++;
				priority = strtol(arg, NULL, 10);
				if (priority < SDR_MIN_PRIORITY || priority > SDR_MAX_PRIORITY) {
					printf(BAD_PRIORITY, priority);
					priority = SDR_PRIORITY;
				}
				callback_thread_priority = priority;
			}
			if (main_priority > callback_thread_priority) {
				printf(CALLBACK_WARNING);
				callback_thread_priority = main_priority;
			}
			printf(" SDR driver: thread priority: main=%d, callback=%d\n", main_priority,
			    callback_thread_priority);
		}
	}
	thread.attr = TH_C;
	thread.entry = (void (*)())driver_thread;
	thread.initPriority = main_priority;
	thread.stackSize = MAIN_STACK_SIZE;
	thread.option = 0;
	main_thread_id = CreateThread(&thread);
	if (main_thread_id > 0) {
		StartThread(main_thread_id, 0);
		printf(" Exit rsd_main \n");
		return RESIDENT_END;
	} else {
		return NO_RESIDENT_END;
	}
}

int sceSdrChangeThreadPriority(int main_pri, int callback_pri)
{
	struct ThreadInfo info;
	int result;

	if (main_pri < SDR_MIN_PRIORITY || main_pri > SDR_MAX_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	if (callback_pri < SDR_MIN_PRIORITY || callback_pri > SDR_MAX_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	if (main_pri > callback_pri) {
		printf(CALLBACK_WARNING);
		callback_pri = main_pri;
	}
	ReferThreadStatus(TH_SELF, &info);
	ChangeThreadPriority(TH_SELF, SDR_MIN_PRIORITY - 1);
	if (main_thread_id > 0) {
		result = ChangeThreadPriority(main_thread_id, main_pri);
		if (result < 0)
			return result; /* NOTE: bug: leaves the caller at temporary priority. */
	}
	if (callback_thread_id > 0) {
		result = ChangeThreadPriority(callback_thread_id, callback_pri);
		if (result < 0)
			return result; /* NOTE: bug: leaves the caller at temporary priority. */
	} else {
		callback_thread_priority = callback_pri;
	}
	ChangeThreadPriority(TH_SELF, info.currentPriority);
	return 0;
}

int driver_thread(void)
{
	struct ThreadParam thread;
	int id;

	if (!sceSifCheckInit())
		sceSifInit();
	sceSifInitRpc(0);
	printf("sd driver module version 0.6.0 (C)SCEI\n");
	thread.attr = TH_C;
	thread.entry = (void (*)())rpc_thread;
	thread.initPriority = main_priority + 2;
	thread.stackSize = RPC_STACK_SIZE;
	thread.option = 0;
	id = CreateThread(&thread);
	StartThread(id, 0);
	thread.attr = TH_C;
	thread.entry = (void (*)())loop_thread;
	thread.initPriority = main_priority + 3;
	thread.stackSize = LOOP_STACK_SIZE;
	thread.option = 0;
	sdr_loop_id = CreateThread(&thread);
	StartThread(sdr_loop_id, 0);
	SleepThread();
	return 0;
}
