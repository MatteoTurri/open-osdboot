#ifndef _STDARG_H
#define _STDARG_H

#if __GNUC_MINOR__ >= 96

typedef __builtin_va_list __gnuc_va_list;
typedef __gnuc_va_list va_list;

#define va_start(v, l) __builtin_stdarg_start((v), l)
#define va_end(v)      __builtin_va_end(v)
#define va_arg(v, t)   __builtin_va_arg(v, t)

#else

/* The single-float EABI: va_list is a plain pointer, and every argument
 * takes one 8-byte slot. */
typedef char *__gnuc_va_list;
typedef __gnuc_va_list va_list;

#define __va_reg_size 8
#define __va_rounded_size(__TYPE) (((sizeof(__TYPE) + 8 - 1) / 8) * 8)

#define va_start(__AP, __LASTARG)                                           \
    (__AP = ((__gnuc_va_list)__builtin_next_arg(__LASTARG)                  \
             - (__builtin_args_info(2) >= 8 ? 0                             \
                : (8 - __builtin_args_info(2)) * __va_reg_size)))
#define va_end(__AP) ((void)0)

#define __va_next_addr(__AP, __type) ((__AP += __va_reg_size) - __va_reg_size)

#define va_arg(__AP, __type)                                                \
    ((__va_rounded_size(__type) <= __va_reg_size)                           \
     ? *(__type *)(void *)__va_next_addr(__AP, __type)                      \
     : (__builtin_classify_type(*(__type *)0) >= 12 /* record */            \
        ? **(__type **)(void *)__va_next_addr(__AP, __type)                 \
        : *(__type *)(void *)__va_next_addr(__AP, __type)))

#endif

#endif /* _STDARG_H */
