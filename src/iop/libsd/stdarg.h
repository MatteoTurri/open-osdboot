/* Variable arguments: va_arg moves the pointer past the argument, then reads
   the argument back through it. */

#ifndef LIBSD_STDARG_H
#define LIBSD_STDARG_H

typedef char *va_list;

#define va_start(ap, last)  ((ap) = (va_list)__builtin_next_arg(last))
#define va_end(ap)          ((void)0)

/* the slots of the arguments are words, those of eight-byte types aligned to eight bytes */
#define __va_rounded_size(type) \
    (((sizeof(type) + sizeof(int) - 1) / sizeof(int)) * sizeof(int))
#define va_arg(ap, type) \
    ((ap) = (va_list)((__alignof__(type) > 4 ? ((int)(ap) + 8 - 1) & -8 \
                                              : ((int)(ap) + 4 - 1) & -4) \
                      + __va_rounded_size(type)), \
     *(type *)(void *)((ap) - __va_rounded_size(type)))

#endif /* LIBSD_STDARG_H */
