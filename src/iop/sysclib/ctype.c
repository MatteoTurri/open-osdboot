/* SYSCLIB: the classes of the characters and the conversion of their case. */

#include <ctype.h>

/* the classes of EOF and of the characters 0-127 */
/* clang-format off */
static char _ctype_table[1 + 128] = {
	0,
	_C,     _C,     _C,     _C,     _C,     _C,     _C,     _C,
	_C,     _S,     _S,     _S,     _S,     _S,     _C,     _C,
	_C,     _C,     _C,     _C,     _C,     _C,     _C,     _C,
	_C,     _C,     _C,     _C,     _C,     _C,     _C,     _C,
	_S|_P,  _P,     _P,     _P,     _P,     _P,     _P,     _P,
	_P,     _P,     _P,     _P,     _P,     _P,     _P,     _P,
	_N,     _N,     _N,     _N,     _N,     _N,     _N,     _N,
	_N,     _N,     _P,     _P,     _P,     _P,     _P,     _P,
	_P,     _U|_X,  _U|_X,  _U|_X,  _U|_X,  _U|_X,  _U|_X,  _U,
	_U,     _U,     _U,     _U,     _U,     _U,     _U,     _U,
	_U,     _U,     _U,     _U,     _U,     _U,     _U,     _U,
	_U,     _U,     _U,     _P,     _P,     _P,     _P,     _P,
	_P,     _L|_X,  _L|_X,  _L|_X,  _L|_X,  _L|_X,  _L|_X,  _L,
	_L,     _L,     _L,     _L,     _L,     _L,     _L,     _L,
	_L,     _L,     _L,     _L,     _L,     _L,     _L,     _L,
	_L,     _L,     _L,     _P,     _P,     _P,     _P,     _C,
};
/* clang-format on */

char _toupper(char c)
{
	if (islower(c)) {
		c -= 'a' - 'A';
	}
	return c;
}

char _tolower(char c)
{
	if (isupper(c)) {
		c += 'a' - 'A';
	}
	return c;
}

int look_ctype_table(unsigned int c)
{
	return _ctype_table[c + 1]; /* NOTE: bug: non-ASCII values other than EOF index out of bounds */
}

char *get_ctype_table(void)
{
	return &_ctype_table[1];
}
