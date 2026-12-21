#ifndef _ASSERT_H
#define _ASSERT_H

void __assert(const char *file, int line, const char *expr);

#ifdef NDEBUG
#define assert(e)   ((void)0)
#else
#define assert(e)   ((e) ? (void)0 : __assert(__FILE__, __LINE__, #e))
#endif

#endif /* _ASSERT_H */
