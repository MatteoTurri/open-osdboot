/* Allocator lock: recursive, per thread, on a kernel semaphore created at start-up. */

#include <malloc.h>
#include <eekernel.h>

extern int __sce_sema_id;

static int lock_owner = -1;
static int lock_count = 0;

void
__malloc_lock (ptr)
     struct _reent *ptr;
{
  int tid = GetThreadId ();

  if (lock_owner == tid)
    {
      lock_count++;
      return;
    }
  WaitSema (__sce_sema_id);
  lock_owner = tid;
  lock_count++;
}

void
__malloc_unlock (ptr)
     struct _reent *ptr;
{
  if (--lock_count == 0)
    {
      lock_owner = -1;
      SignalSema (__sce_sema_id);
    }
}
