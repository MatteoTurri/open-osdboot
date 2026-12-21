/* Threads compatibility routines for libgcc2 on the EE kernel.  */

#ifndef __gthr_ee_h
#define __gthr_ee_h

#define __GTHREADS 1

typedef int __gthread_mutex_t;

#define __GTHREAD_MUTEX_INIT 0

/* Every mutex is the one kernel semaphore that the kernel library
   creates at startup, with a count of one, for exception handling.  */
extern int __sce_eh_sema_id;

extern int WaitSema (int);
extern int SignalSema (int);

static inline int
__gthread_mutex_lock (__gthread_mutex_t *mutex)
{
  WaitSema (__sce_eh_sema_id);
  return 0;
}

static inline int
__gthread_mutex_unlock (__gthread_mutex_t *mutex)
{
  SignalSema (__sce_eh_sema_id);
  return 0;
}

#endif /* __gthr_ee_h */
