/* Packed decimal bytes of the disc drive and real-time clock. */

#ifndef IOP_BCD_H
#define IOP_BCD_H

#define DEC2BCD(x)  (((x) / 10) * 16 + (x) % 10)
#define BCD2DEC(x)  (((x) >> 4) * 10 + ((x) & 0xf))

#endif /* IOP_BCD_H */
