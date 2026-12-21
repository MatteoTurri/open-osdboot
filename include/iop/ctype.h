/* sysclib: the classes of the characters. */

#ifndef IOP_CTYPE_H
#define IOP_CTYPE_H

/* the bits of look_ctype_table() */
#define _U                  0x01    /* upper case */
#define _L                  0x02    /* lower case */
#define _N                  0x04    /* digit */
#define _S                  0x08    /* white space */
#define _P                  0x10    /* punctuation */
#define _C                  0x20    /* control */
#define _X                  0x40    /* hexadecimal digit */
#define _B                  0x80    /* blank */

int look_ctype_table(unsigned int c);
char *get_ctype_table(void);
char _toupper(char c);
char _tolower(char c);

#define isprint(c)          (look_ctype_table(c) & (_P | _U | _L | _N | _B))
#define isupper(c)          (look_ctype_table(c) & _U)
#define islower(c)          (look_ctype_table(c) & _L)
#define isalpha(c)          (look_ctype_table(c) & (_U | _L))
#define isdigit(c)          (look_ctype_table(c) & _N)
#define isspace(c)          (look_ctype_table(c) & _S)

#endif /* IOP_CTYPE_H */
