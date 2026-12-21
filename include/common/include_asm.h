#ifndef INCLUDE_ASM_H
#define INCLUDE_ASM_H

/*
 * INCLUDE_ASM(dir, name): the function name, assembled where the macro stands
 * from dir/name.s (dir from the top of the tree). Its C is given beside it,
 * under NON_MATCHING.
 */
#define INCLUDE_ASM(dir, name) __asm__(".include \"" dir "/" #name ".s\"")

#endif
