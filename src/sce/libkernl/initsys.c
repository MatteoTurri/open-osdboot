/* libkernl 2340: _InitSys, called by crt0 before main. */

#include <eekernel.h>
#include "libkernl_internal.h"

int __sce_sema_id = 0;
int __sce_eh_sema_id = 0;

/* Creates the locks for malloc and exception handling. */
void supplement_crt0(void)
{
	struct SemaParam sp1;
	struct SemaParam sp2;

	sp1.maxCount = 1;
	sp1.initCount = 1;
	sp2.maxCount = 1;
	sp2.initCount = 1;
	__sce_sema_id = CreateSema(&sp1);
	__sce_eh_sema_id = CreateSema(&sp2);
}

void _InitSys(void)
{
	supplement_crt0();
	InitAlarm();
	InitThread();
}
