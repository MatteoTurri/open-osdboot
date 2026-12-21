/* The single precision routines, generated from config/fp-bit.c as
   config/mips/t-r5900 does.  */

#define FLOAT
#ifdef __MIPSEL__
#define FLOAT_BIT_ORDER_MISMATCH
#endif
#define US_SOFTWARE_GOFAST
#define NO_DENORMALS
#define LARGEST_EXPONENT_IS_NORMAL
#include "config/fp-bit.c"
