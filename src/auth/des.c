/*
 * DES and triple DES: key schedule, block cipher, ECB and CBC modes, and
 * CBC contexts that keep the chaining value between calls. Keys and blocks
 * are 8 bytes, most significant byte first; n counts 8-byte blocks.
 */

#include <stdlib.h>
#include "des.h"

/* a block, or a key, as one 64-bit integer */
typedef u_long des_word;

#define DES_ROUNDS      16

/* the subkeys of the rounds */
typedef des_word des_ks[DES_ROUNDS];

#define PERM_OP(a, b, t, n, m) \
    ((t) = ((((a) >> (n)) ^ (b)) & (m)), (b) ^= (t), (a) ^= ((t) << (n)))
#define HPERM_OP(a, t, n, m) \
    ((t) = ((((a) << (16 - (n))) ^ (a)) & (m)), (a) = (a) ^ (t) ^ ((t) >> (16 - (n))))

/* left rotations of the key halves, one entry per round */
static u_char des_shifts[DES_ROUNDS] = {
	1,
	1,
	2,
	2,
	2,
	2,
	2,
	2,
	1,
	2,
	2,
	2,
	2,
	2,
	2,
	1,
};

/* S-boxes combined with the P permutation, for the rotated round input */
/* clang-format off */
static u_int des_sp[8][64] = {
	{
		0x00808200, 0x00000000, 0x00008000, 0x00808202,
		0x00808002, 0x00008202, 0x00000002, 0x00008000,
		0x00000200, 0x00808200, 0x00808202, 0x00000200,
		0x00800202, 0x00808002, 0x00800000, 0x00000002,
		0x00000202, 0x00800200, 0x00800200, 0x00008200,
		0x00008200, 0x00808000, 0x00808000, 0x00800202,
		0x00008002, 0x00800002, 0x00800002, 0x00008002,
		0x00000000, 0x00000202, 0x00008202, 0x00800000,
		0x00008000, 0x00808202, 0x00000002, 0x00808000,
		0x00808200, 0x00800000, 0x00800000, 0x00000200,
		0x00808002, 0x00008000, 0x00008200, 0x00800002,
		0x00000200, 0x00000002, 0x00800202, 0x00008202,
		0x00808202, 0x00008002, 0x00808000, 0x00800202,
		0x00800002, 0x00000202, 0x00008202, 0x00808200,
		0x00000202, 0x00800200, 0x00800200, 0x00000000,
		0x00008002, 0x00008200, 0x00000000, 0x00808002,
	},
	{
		0x40084010, 0x40004000, 0x00004000, 0x00084010,
		0x00080000, 0x00000010, 0x40080010, 0x40004010,
		0x40000010, 0x40084010, 0x40084000, 0x40000000,
		0x40004000, 0x00080000, 0x00000010, 0x40080010,
		0x00084000, 0x00080010, 0x40004010, 0x00000000,
		0x40000000, 0x00004000, 0x00084010, 0x40080000,
		0x00080010, 0x40000010, 0x00000000, 0x00084000,
		0x00004010, 0x40084000, 0x40080000, 0x00004010,
		0x00000000, 0x00084010, 0x40080010, 0x00080000,
		0x40004010, 0x40080000, 0x40084000, 0x00004000,
		0x40080000, 0x40004000, 0x00000010, 0x40084010,
		0x00084010, 0x00000010, 0x00004000, 0x40000000,
		0x00004010, 0x40084000, 0x00080000, 0x40000010,
		0x00080010, 0x40004010, 0x40000010, 0x00080010,
		0x00084000, 0x00000000, 0x40004000, 0x00004010,
		0x40000000, 0x40080010, 0x40084010, 0x00084000,
	},
	{
		0x00000104, 0x04010100, 0x00000000, 0x04010004,
		0x04000100, 0x00000000, 0x00010104, 0x04000100,
		0x00010004, 0x04000004, 0x04000004, 0x00010000,
		0x04010104, 0x00010004, 0x04010000, 0x00000104,
		0x04000000, 0x00000004, 0x04010100, 0x00000100,
		0x00010100, 0x04010000, 0x04010004, 0x00010104,
		0x04000104, 0x00010100, 0x00010000, 0x04000104,
		0x00000004, 0x04010104, 0x00000100, 0x04000000,
		0x04010100, 0x04000000, 0x00010004, 0x00000104,
		0x00010000, 0x04010100, 0x04000100, 0x00000000,
		0x00000100, 0x00010004, 0x04010104, 0x04000100,
		0x04000004, 0x00000100, 0x00000000, 0x04010004,
		0x04000104, 0x00010000, 0x04000000, 0x04010104,
		0x00000004, 0x00010104, 0x00010100, 0x04000004,
		0x04010000, 0x04000104, 0x00000104, 0x04010000,
		0x00010104, 0x00000004, 0x04010004, 0x00010100,
	},
	{
		0x80401000, 0x80001040, 0x80001040, 0x00000040,
		0x00401040, 0x80400040, 0x80400000, 0x80001000,
		0x00000000, 0x00401000, 0x00401000, 0x80401040,
		0x80000040, 0x00000000, 0x00400040, 0x80400000,
		0x80000000, 0x00001000, 0x00400000, 0x80401000,
		0x00000040, 0x00400000, 0x80001000, 0x00001040,
		0x80400040, 0x80000000, 0x00001040, 0x00400040,
		0x00001000, 0x00401040, 0x80401040, 0x80000040,
		0x00400040, 0x80400000, 0x00401000, 0x80401040,
		0x80000040, 0x00000000, 0x00000000, 0x00401000,
		0x00001040, 0x00400040, 0x80400040, 0x80000000,
		0x80401000, 0x80001040, 0x80001040, 0x00000040,
		0x80401040, 0x80000040, 0x80000000, 0x00001000,
		0x80400000, 0x80001000, 0x00401040, 0x80400040,
		0x80001000, 0x00001040, 0x00400000, 0x80401000,
		0x00000040, 0x00400000, 0x00001000, 0x00401040,
	},
	{
		0x00000080, 0x01040080, 0x01040000, 0x21000080,
		0x00040000, 0x00000080, 0x20000000, 0x01040000,
		0x20040080, 0x00040000, 0x01000080, 0x20040080,
		0x21000080, 0x21040000, 0x00040080, 0x20000000,
		0x01000000, 0x20040000, 0x20040000, 0x00000000,
		0x20000080, 0x21040080, 0x21040080, 0x01000080,
		0x21040000, 0x20000080, 0x00000000, 0x21000000,
		0x01040080, 0x01000000, 0x21000000, 0x00040080,
		0x00040000, 0x21000080, 0x00000080, 0x01000000,
		0x20000000, 0x01040000, 0x21000080, 0x20040080,
		0x01000080, 0x20000000, 0x21040000, 0x01040080,
		0x20040080, 0x00000080, 0x01000000, 0x21040000,
		0x21040080, 0x00040080, 0x21000000, 0x21040080,
		0x01040000, 0x00000000, 0x20040000, 0x21000000,
		0x00040080, 0x01000080, 0x20000080, 0x00040000,
		0x00000000, 0x20040000, 0x01040080, 0x20000080,
	},
	{
		0x10000008, 0x10200000, 0x00002000, 0x10202008,
		0x10200000, 0x00000008, 0x10202008, 0x00200000,
		0x10002000, 0x00202008, 0x00200000, 0x10000008,
		0x00200008, 0x10002000, 0x10000000, 0x00002008,
		0x00000000, 0x00200008, 0x10002008, 0x00002000,
		0x00202000, 0x10002008, 0x00000008, 0x10200008,
		0x10200008, 0x00000000, 0x00202008, 0x10202000,
		0x00002008, 0x00202000, 0x10202000, 0x10000000,
		0x10002000, 0x00000008, 0x10200008, 0x00202000,
		0x10202008, 0x00200000, 0x00002008, 0x10000008,
		0x00200000, 0x10002000, 0x10000000, 0x00002008,
		0x10000008, 0x10202008, 0x00202000, 0x10200000,
		0x00202008, 0x10202000, 0x00000000, 0x10200008,
		0x00000008, 0x00002000, 0x10200000, 0x00202008,
		0x00002000, 0x00200008, 0x10002008, 0x00000000,
		0x10202000, 0x10000000, 0x00200008, 0x10002008,
	},
	{
		0x00100000, 0x02100001, 0x02000401, 0x00000000,
		0x00000400, 0x02000401, 0x00100401, 0x02100400,
		0x02100401, 0x00100000, 0x00000000, 0x02000001,
		0x00000001, 0x02000000, 0x02100001, 0x00000401,
		0x02000400, 0x00100401, 0x00100001, 0x02000400,
		0x02000001, 0x02100000, 0x02100400, 0x00100001,
		0x02100000, 0x00000400, 0x00000401, 0x02100401,
		0x00100400, 0x00000001, 0x02000000, 0x00100400,
		0x02000000, 0x00100400, 0x00100000, 0x02000401,
		0x02000401, 0x02100001, 0x02100001, 0x00000001,
		0x00100001, 0x02000000, 0x02000400, 0x00100000,
		0x02100400, 0x00000401, 0x00100401, 0x02100400,
		0x00000401, 0x02000001, 0x02100401, 0x02100000,
		0x00100400, 0x00000000, 0x00000001, 0x02100401,
		0x00000000, 0x00100401, 0x02100000, 0x00000400,
		0x02000001, 0x02000400, 0x00000400, 0x00100001,
	},
	{
		0x08000820, 0x00000800, 0x00020000, 0x08020820,
		0x08000000, 0x08000820, 0x00000020, 0x08000000,
		0x00020020, 0x08020000, 0x08020820, 0x00020800,
		0x08020800, 0x00020820, 0x00000800, 0x00000020,
		0x08020000, 0x08000020, 0x08000800, 0x00000820,
		0x00020800, 0x00020020, 0x08020020, 0x08020800,
		0x00000820, 0x00000000, 0x00000000, 0x08020020,
		0x08000020, 0x08000800, 0x00020820, 0x00020000,
		0x00020820, 0x00020000, 0x08020800, 0x00000800,
		0x00000020, 0x08020020, 0x00000800, 0x00020820,
		0x08000800, 0x00000020, 0x08000020, 0x08020000,
		0x08020020, 0x08000000, 0x00020000, 0x08000820,
		0x00000000, 0x08020820, 0x00020020, 0x08000020,
		0x08020000, 0x08000800, 0x08000820, 0x00000000,
		0x08020820, 0x00020800, 0x00020800, 0x00000820,
		0x00000820, 0x00020020, 0x08000000, 0x08020800,
	},
};

/* key schedule: the PC-2 permutation, six bits of a key half at a time */
static u_int des_skb[8][64] = {
	{
		0x00000000, 0x00000400, 0x01000000, 0x01000400,
		0x00040000, 0x00040400, 0x01040000, 0x01040400,
		0x00002000, 0x00002400, 0x01002000, 0x01002400,
		0x00042000, 0x00042400, 0x01042000, 0x01042400,
		0x00000001, 0x00000401, 0x01000001, 0x01000401,
		0x00040001, 0x00040401, 0x01040001, 0x01040401,
		0x00002001, 0x00002401, 0x01002001, 0x01002401,
		0x00042001, 0x00042401, 0x01042001, 0x01042401,
		0x02000000, 0x02000400, 0x03000000, 0x03000400,
		0x02040000, 0x02040400, 0x03040000, 0x03040400,
		0x02002000, 0x02002400, 0x03002000, 0x03002400,
		0x02042000, 0x02042400, 0x03042000, 0x03042400,
		0x02000001, 0x02000401, 0x03000001, 0x03000401,
		0x02040001, 0x02040401, 0x03040001, 0x03040401,
		0x02002001, 0x02002401, 0x03002001, 0x03002401,
		0x02042001, 0x02042401, 0x03042001, 0x03042401,
	},
	{
		0x00000000, 0x00000002, 0x00080000, 0x00080002,
		0x08000000, 0x08000002, 0x08080000, 0x08080002,
		0x00000100, 0x00000102, 0x00080100, 0x00080102,
		0x08000100, 0x08000102, 0x08080100, 0x08080102,
		0x00010000, 0x00010002, 0x00090000, 0x00090002,
		0x08010000, 0x08010002, 0x08090000, 0x08090002,
		0x00010100, 0x00010102, 0x00090100, 0x00090102,
		0x08010100, 0x08010102, 0x08090100, 0x08090102,
		0x00000010, 0x00000012, 0x00080010, 0x00080012,
		0x08000010, 0x08000012, 0x08080010, 0x08080012,
		0x00000110, 0x00000112, 0x00080110, 0x00080112,
		0x08000110, 0x08000112, 0x08080110, 0x08080112,
		0x00010010, 0x00010012, 0x00090010, 0x00090012,
		0x08010010, 0x08010012, 0x08090010, 0x08090012,
		0x00010110, 0x00010112, 0x00090110, 0x00090112,
		0x08010110, 0x08010112, 0x08090110, 0x08090112,
	},
	{
		0x00000000, 0x00000004, 0x00100000, 0x00100004,
		0x10000000, 0x10000004, 0x10100000, 0x10100004,
		0x00000020, 0x00000024, 0x00100020, 0x00100024,
		0x10000020, 0x10000024, 0x10100020, 0x10100024,
		0x00000800, 0x00000804, 0x00100800, 0x00100804,
		0x10000800, 0x10000804, 0x10100800, 0x10100804,
		0x00000820, 0x00000824, 0x00100820, 0x00100824,
		0x10000820, 0x10000824, 0x10100820, 0x10100824,
		0x20000000, 0x20000004, 0x20100000, 0x20100004,
		0x30000000, 0x30000004, 0x30100000, 0x30100004,
		0x20000020, 0x20000024, 0x20100020, 0x20100024,
		0x30000020, 0x30000024, 0x30100020, 0x30100024,
		0x20000800, 0x20000804, 0x20100800, 0x20100804,
		0x30000800, 0x30000804, 0x30100800, 0x30100804,
		0x20000820, 0x20000824, 0x20100820, 0x20100824,
		0x30000820, 0x30000824, 0x30100820, 0x30100824,
	},
	{
		0x00000000, 0x00001000, 0x00000008, 0x00001008,
		0x00020000, 0x00021000, 0x00020008, 0x00021008,
		0x04000000, 0x04001000, 0x04000008, 0x04001008,
		0x04020000, 0x04021000, 0x04020008, 0x04021008,
		0x00200000, 0x00201000, 0x00200008, 0x00201008,
		0x00220000, 0x00221000, 0x00220008, 0x00221008,
		0x04200000, 0x04201000, 0x04200008, 0x04201008,
		0x04220000, 0x04221000, 0x04220008, 0x04221008,
		0x00000200, 0x00001200, 0x00000208, 0x00001208,
		0x00020200, 0x00021200, 0x00020208, 0x00021208,
		0x04000200, 0x04001200, 0x04000208, 0x04001208,
		0x04020200, 0x04021200, 0x04020208, 0x04021208,
		0x00200200, 0x00201200, 0x00200208, 0x00201208,
		0x00220200, 0x00221200, 0x00220208, 0x00221208,
		0x04200200, 0x04201200, 0x04200208, 0x04201208,
		0x04220200, 0x04221200, 0x04220208, 0x04221208,
	},
	{
		0x00000000, 0x00020000, 0x00000200, 0x00020200,
		0x00000001, 0x00020001, 0x00000201, 0x00020201,
		0x08000000, 0x08020000, 0x08000200, 0x08020200,
		0x08000001, 0x08020001, 0x08000201, 0x08020201,
		0x00002000, 0x00022000, 0x00002200, 0x00022200,
		0x00002001, 0x00022001, 0x00002201, 0x00022201,
		0x08002000, 0x08022000, 0x08002200, 0x08022200,
		0x08002001, 0x08022001, 0x08002201, 0x08022201,
		0x00000002, 0x00020002, 0x00000202, 0x00020202,
		0x00000003, 0x00020003, 0x00000203, 0x00020203,
		0x08000002, 0x08020002, 0x08000202, 0x08020202,
		0x08000003, 0x08020003, 0x08000203, 0x08020203,
		0x00002002, 0x00022002, 0x00002202, 0x00022202,
		0x00002003, 0x00022003, 0x00002203, 0x00022203,
		0x08002002, 0x08022002, 0x08002202, 0x08022202,
		0x08002003, 0x08022003, 0x08002203, 0x08022203,
	},
	{
		0x00000000, 0x00000010, 0x20000000, 0x20000010,
		0x00001000, 0x00001010, 0x20001000, 0x20001010,
		0x00080000, 0x00080010, 0x20080000, 0x20080010,
		0x00081000, 0x00081010, 0x20081000, 0x20081010,
		0x04000000, 0x04000010, 0x24000000, 0x24000010,
		0x04001000, 0x04001010, 0x24001000, 0x24001010,
		0x04080000, 0x04080010, 0x24080000, 0x24080010,
		0x04081000, 0x04081010, 0x24081000, 0x24081010,
		0x00000004, 0x00000014, 0x20000004, 0x20000014,
		0x00001004, 0x00001014, 0x20001004, 0x20001014,
		0x00080004, 0x00080014, 0x20080004, 0x20080014,
		0x00081004, 0x00081014, 0x20081004, 0x20081014,
		0x04000004, 0x04000014, 0x24000004, 0x24000014,
		0x04001004, 0x04001014, 0x24001004, 0x24001014,
		0x04080004, 0x04080014, 0x24080004, 0x24080014,
		0x04081004, 0x04081014, 0x24081004, 0x24081014,
	},
	{
		0x00000000, 0x00100000, 0x00000100, 0x00100100,
		0x02000000, 0x02100000, 0x02000100, 0x02100100,
		0x00000020, 0x00100020, 0x00000120, 0x00100120,
		0x02000020, 0x02100020, 0x02000120, 0x02100120,
		0x00000400, 0x00100400, 0x00000500, 0x00100500,
		0x02000400, 0x02100400, 0x02000500, 0x02100500,
		0x00000420, 0x00100420, 0x00000520, 0x00100520,
		0x02000420, 0x02100420, 0x02000520, 0x02100520,
		0x00200000, 0x00300000, 0x00200100, 0x00300100,
		0x02200000, 0x02300000, 0x02200100, 0x02300100,
		0x00200020, 0x00300020, 0x00200120, 0x00300120,
		0x02200020, 0x02300020, 0x02200120, 0x02300120,
		0x00200400, 0x00300400, 0x00200500, 0x00300500,
		0x02200400, 0x02300400, 0x02200500, 0x02300500,
		0x00200420, 0x00300420, 0x00200520, 0x00300520,
		0x02200420, 0x02300420, 0x02200520, 0x02300520,
	},
	{
		0x00000000, 0x00040000, 0x01000000, 0x01040000,
		0x00010000, 0x00050000, 0x01010000, 0x01050000,
		0x10000000, 0x10040000, 0x11000000, 0x11040000,
		0x10010000, 0x10050000, 0x11010000, 0x11050000,
		0x00000800, 0x00040800, 0x01000800, 0x01040800,
		0x00010800, 0x00050800, 0x01010800, 0x01050800,
		0x10000800, 0x10040800, 0x11000800, 0x11040800,
		0x10010800, 0x10050800, 0x11010800, 0x11050800,
		0x00000008, 0x00040008, 0x01000008, 0x01040008,
		0x00010008, 0x00050008, 0x01010008, 0x01050008,
		0x10000008, 0x10040008, 0x11000008, 0x11040008,
		0x10010008, 0x10050008, 0x11010008, 0x11050008,
		0x00000808, 0x00040808, 0x01000808, 0x01040808,
		0x00010808, 0x00050808, 0x01010808, 0x01050808,
		0x10000808, 0x10040808, 0x11000808, 0x11040808,
		0x10010808, 0x10050808, 0x11010808, 0x11050808,
	},
};
/* clang-format on */

/* one round: R through the S-boxes and P (the tables), with subkey K, into L */
#define D_ENCRYPT(L, R, K) \
    (u = (((R) << 29) | ((R) >> 3)) ^ (u_int)((K) >> 32), \
     t = (((R) << 1) | ((R) >> 31)) ^ (u_int)((K) & 0xffffffff), \
     (L) ^= des_sp[0][(u >> 24) & 0x3f] | des_sp[1][(t >> 24) & 0x3f] | \
            des_sp[2][(u >> 16) & 0x3f] | des_sp[3][(t >> 16) & 0x3f] | \
            des_sp[4][(u >> 8) & 0x3f] | des_sp[5][(t >> 8) & 0x3f] | \
            des_sp[6][u & 0x3f] | des_sp[7][t & 0x3f])

void des_encrypt(des_word in, des_word *out, des_word *ks)
{
	u_int r, l, u, t;

	r = in >> 32;
	l = in & 0xffffffff;
	PERM_OP(r, l, u, 4, 0x0f0f0f0f);
	PERM_OP(r, l, u, 16, 0x0000ffff);
	PERM_OP(l, r, u, 2, 0x33333333);
	PERM_OP(l, r, u, 8, 0x00ff00ff);
	PERM_OP(r, l, u, 1, 0x55555555);

	D_ENCRYPT(r, l, ks[0]);
	D_ENCRYPT(l, r, ks[1]);
	D_ENCRYPT(r, l, ks[2]);
	D_ENCRYPT(l, r, ks[3]);
	D_ENCRYPT(r, l, ks[4]);
	D_ENCRYPT(l, r, ks[5]);
	D_ENCRYPT(r, l, ks[6]);
	D_ENCRYPT(l, r, ks[7]);
	D_ENCRYPT(r, l, ks[8]);
	D_ENCRYPT(l, r, ks[9]);
	D_ENCRYPT(r, l, ks[10]);
	D_ENCRYPT(l, r, ks[11]);
	D_ENCRYPT(r, l, ks[12]);
	D_ENCRYPT(l, r, ks[13]);
	D_ENCRYPT(r, l, ks[14]);
	D_ENCRYPT(l, r, ks[15]);

	PERM_OP(l, r, u, 1, 0x55555555);
	PERM_OP(r, l, u, 8, 0x00ff00ff);
	PERM_OP(r, l, u, 2, 0x33333333);
	PERM_OP(l, r, u, 16, 0x0000ffff);
	PERM_OP(l, r, u, 4, 0x0f0f0f0f);
	*out = r | ((des_word)l << 32);
}

void des_decrypt(des_word in, des_word *out, des_word *ks)
{
	u_int r, l, u, t;

	r = in >> 32;
	l = in & 0xffffffff;
	PERM_OP(r, l, u, 4, 0x0f0f0f0f);
	PERM_OP(r, l, u, 16, 0x0000ffff);
	PERM_OP(l, r, u, 2, 0x33333333);
	PERM_OP(l, r, u, 8, 0x00ff00ff);
	PERM_OP(r, l, u, 1, 0x55555555);

	D_ENCRYPT(r, l, ks[15]);
	D_ENCRYPT(l, r, ks[14]);
	D_ENCRYPT(r, l, ks[13]);
	D_ENCRYPT(l, r, ks[12]);
	D_ENCRYPT(r, l, ks[11]);
	D_ENCRYPT(l, r, ks[10]);
	D_ENCRYPT(r, l, ks[9]);
	D_ENCRYPT(l, r, ks[8]);
	D_ENCRYPT(r, l, ks[7]);
	D_ENCRYPT(l, r, ks[6]);
	D_ENCRYPT(r, l, ks[5]);
	D_ENCRYPT(l, r, ks[4]);
	D_ENCRYPT(r, l, ks[3]);
	D_ENCRYPT(l, r, ks[2]);
	D_ENCRYPT(r, l, ks[1]);
	D_ENCRYPT(l, r, ks[0]);

	PERM_OP(l, r, u, 1, 0x55555555);
	PERM_OP(r, l, u, 8, 0x00ff00ff);
	PERM_OP(r, l, u, 2, 0x33333333);
	PERM_OP(l, r, u, 16, 0x0000ffff);
	PERM_OP(l, r, u, 4, 0x0f0f0f0f);
	*out = r | ((des_word)l << 32);
}

/* rotates left one 28-bit half of the key, held in the low bits of a word */
u_int des_rotate(u_int c, int n)
{
	if (n == 1) {
		return (c >> 27) | (c << 1);
	} else {
		return (c >> 26) | (c << 2);
	}
}

void des_set_key(des_word key, des_word *ks)
{
	u_int c, d, s, t;
	int i;

	c = key & 0xffffffff;
	d = key >> 32;
	PERM_OP(c, d, t, 4, 0x0f0f0f0f);
	HPERM_OP(d, t, -2, 0xcccc0000);
	HPERM_OP(c, t, -2, 0xcccc0000);
	PERM_OP(c, d, t, 1, 0x55555555);
	PERM_OP(d, c, t, 8, 0x00ff00ff);
	PERM_OP(c, d, t, 1, 0x55555555);
	HPERM_OP(d, t, 12, 0xf0f0f0f0);
	HPERM_OP(c, t, 12, 0xf0f0f0f0);
	c = ((c & 0x00ffffff) << 4) | ((d >> 24) & 0x0f);
	d = ((d & 0xff) << 20) | ((d & 0xff00) << 4) | ((d >> 12) & 0xff0) | (d >> 28);

	for (i = 0; i < DES_ROUNDS; i++) {
		t = des_shifts[i];
		d = des_rotate(d, t);
		c = des_rotate(c, t);
		t = des_skb[0][(d >> 22) & 0x3f] | des_skb[1][((d >> 16) & 0x30) | ((d >> 15) & 0x0f)]
		    | des_skb[2][((d >> 9) & 0x3c) | ((d >> 8) & 0x03)]
		    | des_skb[3][((d >> 2) & 0x20) | ((d >> 1) & 0x18) | (d & 0x07)];
		s = des_skb[4][(c >> 22) & 0x3f] | des_skb[5][((c >> 15) & 0x30) | ((c >> 14) & 0x0f)]
		    | des_skb[6][(c >> 7) & 0x3f] | des_skb[7][((c >> 1) & 0x3c) | (c & 0x03)];
		*ks++ = (((des_word)t << 32) & 0xffff000000000000) | (((des_word)s << 16) & 0x0000ffff00000000)
		    | (((des_word)t << 16) & 0x00000000ffff0000) | (s & 0xffff);
	}
}

void des_key(u_char *key, des_word *ks)
{
	int i;
	des_word k;

	k = 0;
	for (i = 0; i < DES_KEY_SIZE; i++) {
		k <<= 8;
		k |= key[i];
	}
	des_set_key(k, ks);
}

void des_block_encrypt(u_char *in, des_word *ks, u_char *out)
{
	int i;
	des_word block, result;

	block = 0;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		block <<= 8;
		block |= in[i];
	}
	des_encrypt(block, &result, ks);
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		out[DES_BLOCK_SIZE - 1 - i] = result;
		result >>= 8;
	}
}

void des_block_decrypt(u_char *in, des_word *ks, u_char *out)
{
	int i;
	des_word block, result;

	block = 0;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		block <<= 8;
		block |= in[i];
	}
	des_decrypt(block, &result, ks);
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		out[DES_BLOCK_SIZE - 1 - i] = result;
		result >>= 8;
	}
}

int des_ecb_enc(u_char *in, u_char *key, u_char *out, u_int n)
{
	u_int i;
	des_ks ks;

	des_key(key, ks);
	for (i = 0; i < n; i++) {
		des_block_encrypt(in + i * DES_BLOCK_SIZE, ks, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des_ecb_dec(u_char *in, u_char *key, u_char *out, u_int n)
{
	u_int i;
	des_ks ks;

	des_key(key, ks);
	for (i = 0; i < n; i++) {
		des_block_decrypt(in + i * DES_BLOCK_SIZE, ks, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des_cbc_enc(u_char *in, u_char *key, u_char *out, u_char *iv, u_int n)
{
	u_int i, j;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks;

	des_key(key, ks);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		buf[j] = in[j] ^ iv[j];
	}
	des_block_encrypt(buf, ks, out);
	for (i = 1; i < n; i++) {
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			buf[j] = in[i * DES_BLOCK_SIZE + j] ^ out[(i - 1) * DES_BLOCK_SIZE + j];
		}
		des_block_encrypt(buf, ks, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des_cbc_dec(u_char *in, u_char *key, u_char *out, u_char *iv, u_int n)
{
	u_int i;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks;
	u_int j;

	des_key(key, ks);
	des_block_decrypt(in, ks, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ iv[j];
	}
	for (i = 1; i < n; i++) {
		des_block_decrypt(in + i * DES_BLOCK_SIZE, ks, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ in[(i - 1) * DES_BLOCK_SIZE + j];
		}
	}
	return 0;
}

void des3_block_encrypt(u_char *in, des_word *ks1, des_word *ks2, des_word *ks3, u_char *out)
{
	int i;
	des_word block, result;

	block = 0;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		block <<= 8;
		block |= in[i];
	}
	des_encrypt(block, &result, ks1);
	des_decrypt(result, &result, ks2);
	des_encrypt(result, &result, ks3);
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		out[DES_BLOCK_SIZE - 1 - i] = result;
		result >>= 8;
	}
}

void des3_block_decrypt(u_char *in, des_word *ks1, des_word *ks2, des_word *ks3, u_char *out)
{
	int i;
	des_word block, result;

	block = 0;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		block <<= 8;
		block |= in[i];
	}
	des_decrypt(block, &result, ks3);
	des_encrypt(result, &result, ks2);
	des_decrypt(result, &result, ks1);
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		out[DES_BLOCK_SIZE - 1 - i] = result;
		result >>= 8;
	}
}

/* Encrypts with two-key triple DES: the first key again as the third. */
void des2_block_encrypt(u_char *in, des_word *ks1, des_word *ks2, u_char *out)
{
	des3_block_encrypt(in, ks1, ks2, ks1, out);
}

void des2_block_decrypt(u_char *in, des_word *ks1, des_word *ks2, u_char *out)
{
	des3_block_decrypt(in, ks1, ks2, ks1, out);
}

int des3_ecb_enc(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_int n)
{
	u_int i;
	des_ks ks1, ks2, ks3;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	des_key(key3, ks3);
	for (i = 0; i < n; i++) {
		des3_block_encrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, ks3, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des3_ecb_dec(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_int n)
{
	u_int i;
	des_ks ks1, ks2, ks3;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	des_key(key3, ks3);
	for (i = 0; i < n; i++) {
		des3_block_decrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, ks3, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des2_ecb_enc(u_char *in, u_char *key1, u_char *key2, u_char *out, u_int n)
{
	u_int i;
	des_ks ks1, ks2;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	for (i = 0; i < n; i++) {
		des2_block_encrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des2_ecb_dec(u_char *in, u_char *key1, u_char *key2, u_char *out, u_int n)
{
	u_int i;
	des_ks ks1, ks2;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	for (i = 0; i < n; i++) {
		des2_block_decrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des3_cbc_enc(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_char *iv, u_int n)
{
	u_int i, j;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks1, ks2, ks3;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	des_key(key3, ks3);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		buf[j] = in[j] ^ iv[j];
	}
	des3_block_encrypt(buf, ks1, ks2, ks3, out);
	for (i = 1; i < n; i++) {
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			buf[j] = in[i * DES_BLOCK_SIZE + j] ^ out[(i - 1) * DES_BLOCK_SIZE + j];
		}
		des3_block_encrypt(buf, ks1, ks2, ks3, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des3_cbc_dec(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_char *iv, u_int n)
{
	u_int i;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks1, ks2, ks3;
	u_int j;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	des_key(key3, ks3);
	des3_block_decrypt(in, ks1, ks2, ks3, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ iv[j];
	}
	for (i = 1; i < n; i++) {
		des3_block_decrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, ks3, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ in[(i - 1) * DES_BLOCK_SIZE + j];
		}
	}
	return 0;
}

int des2_cbc_enc(u_char *in, u_char *key1, u_char *key2, u_char *out, u_char *iv, u_int n)
{
	u_int i, j;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks1, ks2;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		buf[j] = in[j] ^ iv[j];
	}
	des2_block_encrypt(buf, ks1, ks2, out);
	for (i = 1; i < n; i++) {
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			buf[j] = in[i * DES_BLOCK_SIZE + j] ^ out[(i - 1) * DES_BLOCK_SIZE + j];
		}
		des2_block_encrypt(buf, ks1, ks2, out + i * DES_BLOCK_SIZE);
	}
	return 0;
}

int des2_cbc_dec(u_char *in, u_char *key1, u_char *key2, u_char *out, u_char *iv, u_int n)
{
	u_int i;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks1, ks2;
	u_int j;

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	des2_block_decrypt(in, ks1, ks2, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ iv[j];
	}
	for (i = 1; i < n; i++) {
		des2_block_decrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ in[(i - 1) * DES_BLOCK_SIZE + j];
		}
	}
	return 0;
}

/* Saves each ciphertext block before the output can overwrite it. */
int des_cbc_dec_inplace(u_char *in, u_char *key, u_char *out, u_char *iv, u_int n)
{
	u_int i, j;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks;
	u_char save[2][DES_BLOCK_SIZE];

	des_key(key, ks);
	des_block_decrypt(in, ks, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		save[0][j] = in[j];
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ iv[j];
	}
	for (i = 1; i < n; i++) {
		des_block_decrypt(in + i * DES_BLOCK_SIZE, ks, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			save[i % 2][j] = in[i * DES_BLOCK_SIZE + j];
		}
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ save[(i + 1) % 2][j];
		}
	}
	return 0;
}

int des3_cbc_dec_inplace(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_char *iv, u_int n)
{
	u_int i, j;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks1, ks2, ks3;
	u_char save[2][DES_BLOCK_SIZE];

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	des_key(key3, ks3);
	des3_block_decrypt(in, ks1, ks2, ks3, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		save[0][j] = in[j];
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ iv[j];
	}
	for (i = 1; i < n; i++) {
		des3_block_decrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, ks3, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			save[i % 2][j] = in[i * DES_BLOCK_SIZE + j];
		}
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ save[(i + 1) % 2][j];
		}
	}
	return 0;
}

int des2_cbc_dec_inplace(u_char *in, u_char *key1, u_char *key2, u_char *out, u_char *iv, u_int n)
{
	u_int i, j;
	u_char buf[DES_BLOCK_SIZE];
	des_ks ks1, ks2;
	u_char save[2][DES_BLOCK_SIZE];

	if (n == 0) {
		return 0;
	}
	des_key(key1, ks1);
	des_key(key2, ks2);
	des2_block_decrypt(in, ks1, ks2, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		save[0][j] = in[j];
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ iv[j];
	}
	for (i = 1; i < n; i++) {
		des2_block_decrypt(in + i * DES_BLOCK_SIZE, ks1, ks2, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			save[i % 2][j] = in[i * DES_BLOCK_SIZE + j];
		}
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ save[(i + 1) % 2][j];
		}
	}
	return 0;
}

/* The contexts retain copies of the original keys and IV. Only the
   schedules and the current chaining value are used after opening. */
struct des_ctx {
	u_char unused_00[DES_KEY_SIZE];     /* unused, but part of the layout */
	u_char unused_08[DES_BLOCK_SIZE];   /* unused, but part of the layout */
	des_ks ks;
	u_char chain[DES_BLOCK_SIZE];
};

struct des3_ctx {
	u_char unused_00[DES_KEY_SIZE];     /* unused, but part of the layout */
	u_char unused_08[DES_KEY_SIZE];     /* unused, but part of the layout */
	u_char unused_10[DES_KEY_SIZE];     /* unused, but part of the layout */
	u_char unused_18[DES_BLOCK_SIZE];   /* unused, but part of the layout */
	des_ks ks1;
	des_ks ks2;
	des_ks ks3;
	u_char chain[DES_BLOCK_SIZE];
};

int des_enc_open(u_char *key, u_char *iv, struct des_ctx **ctxp)
{
	struct des_ctx *ctx;
	u_char *p;
	int i;

	ctx = malloc(sizeof(struct des_ctx));
	if (ctx == NULL) {
		return -1;
	}
	p = ctx->unused_00;
	for (i = 0; i < DES_KEY_SIZE; i++) {
		p[i] = key[i];
	}
	p = ctx->unused_08;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		p[i] = iv[i];
	}
	des_key(key, ctx->ks);
	p = ctx->chain;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		p[i] = iv[i];
	}
	*ctxp = ctx;
	return 0;
}

int des_enc(struct des_ctx *ctx, u_char *in, u_char *out, u_int n)
{
	u_char buf[DES_BLOCK_SIZE];
	u_char *chain, *last;
	u_int i, j;
	int k;

	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		buf[j] = in[j] ^ ctx->chain[j];
	}
	des_block_encrypt(buf, ctx->ks, out);
	for (i = 1; i < n; i++) {
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			buf[j] = in[i * DES_BLOCK_SIZE + j] ^ out[(i - 1) * DES_BLOCK_SIZE + j];
		}
		des_block_encrypt(buf, ctx->ks, out + i * DES_BLOCK_SIZE);
	}
	chain = ctx->chain;
	last = out + (n - 1) * DES_BLOCK_SIZE;
	for (k = 0; k < DES_BLOCK_SIZE; k++) {
		chain[k] = last[k];
	}
	return 0;
}

int des_enc_inplace(struct des_ctx *ctx, u_char *buf, u_int n)
{
	return des_enc(ctx, buf, buf, n);
}

int des_enc_close(struct des_ctx *ctx)
{
	free(ctx);
	return 0;
}

int des_dec_open(u_char *key, u_char *iv, struct des_ctx **ctxp)
{
	return des_enc_open(key, iv, ctxp);
}

int des_dec(struct des_ctx *ctx, u_char *in, u_char *out, u_int n)
{
	u_char buf[DES_BLOCK_SIZE];
	u_char save[2][DES_BLOCK_SIZE];
	u_int i, j;

	des_block_decrypt(in, ctx->ks, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		save[0][j] = in[j];
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ ctx->chain[j];
	}
	for (i = 1; i < n; i++) {
		des_block_decrypt(in + i * DES_BLOCK_SIZE, ctx->ks, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			save[i % 2][j] = in[i * DES_BLOCK_SIZE + j];
		}
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ save[(i + 1) % 2][j];
		}
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		ctx->chain[j] = save[(i + 1) % 2][j];
	}
	return 0;
}

int des_dec_inplace(struct des_ctx *ctx, u_char *buf, u_int n)
{
	return des_dec(ctx, buf, buf, n);
}

int des_dec_close(struct des_ctx *ctx)
{
	free(ctx);
	return 0;
}

int des3_enc_open(u_char *key1, u_char *key2, u_char *key3, u_char *iv, struct des3_ctx **ctxp)
{
	struct des3_ctx *ctx;
	u_char *p;
	int i;

	ctx = malloc(sizeof(struct des3_ctx));
	if (ctx == NULL) {
		return -1;
	}
	p = ctx->unused_00;
	for (i = 0; i < DES_KEY_SIZE; i++) {
		p[i] = key1[i];
	}
	p = ctx->unused_08;
	for (i = 0; i < DES_KEY_SIZE; i++) {
		p[i] = key2[i];
	}
	p = ctx->unused_10;
	for (i = 0; i < DES_KEY_SIZE; i++) {
		p[i] = key3[i];
	}
	p = ctx->unused_18;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		p[i] = iv[i];
	}
	des_key(key1, ctx->ks1);
	des_key(key2, ctx->ks2);
	des_key(key3, ctx->ks3);
	p = ctx->chain;
	for (i = 0; i < DES_BLOCK_SIZE; i++) {
		p[i] = iv[i];
	}
	*ctxp = ctx;
	return 0;
}

int des3_enc(struct des3_ctx *ctx, u_char *in, u_char *out, u_int n)
{
	u_char buf[DES_BLOCK_SIZE];
	u_char *chain, *last;
	u_int i, j;
	int k;

	if (n == 0) {
		return 0;
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		buf[j] = in[j] ^ ctx->chain[j];
	}
	des3_block_encrypt(buf, ctx->ks1, ctx->ks2, ctx->ks3, out);
	for (i = 1; i < n; i++) {
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			buf[j] = in[i * DES_BLOCK_SIZE + j] ^ out[(i - 1) * DES_BLOCK_SIZE + j];
		}
		des3_block_encrypt(buf, ctx->ks1, ctx->ks2, ctx->ks3, out + i * DES_BLOCK_SIZE);
	}
	chain = ctx->chain;
	last = out + (n - 1) * DES_BLOCK_SIZE;
	for (k = 0; k < DES_BLOCK_SIZE; k++) {
		chain[k] = last[k];
	}
	return 0;
}

int des3_enc_inplace(struct des3_ctx *ctx, u_char *buf, u_int n)
{
	return des3_enc(ctx, buf, buf, n);
}

int des3_enc_close(struct des3_ctx *ctx)
{
	free(ctx);
	return 0;
}

int des3_dec_open(u_char *key1, u_char *key2, u_char *key3, u_char *iv, struct des3_ctx **ctxp)
{
	return des3_enc_open(key1, key2, key3, iv, ctxp);
}

int des3_dec(struct des3_ctx *ctx, u_char *in, u_char *out, u_int n)
{
	u_char buf[DES_BLOCK_SIZE];
	u_char save[2][DES_BLOCK_SIZE];
	u_int i, j;

	if (n == 0) {
		return 0;
	}
	des3_block_decrypt(in, ctx->ks1, ctx->ks2, ctx->ks3, buf);
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		save[0][j] = in[j];
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		out[j] = buf[j] ^ ctx->chain[j];
	}
	for (i = 1; i < n; i++) {
		des3_block_decrypt(in + i * DES_BLOCK_SIZE, ctx->ks1, ctx->ks2, ctx->ks3, buf);
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			save[i % 2][j] = in[i * DES_BLOCK_SIZE + j];
		}
		for (j = 0; j < DES_BLOCK_SIZE; j++) {
			out[i * DES_BLOCK_SIZE + j] = buf[j] ^ save[(i + 1) % 2][j];
		}
	}
	for (j = 0; j < DES_BLOCK_SIZE; j++) {
		ctx->chain[j] = save[(i + 1) % 2][j];
	}
	return 0;
}

int des3_dec_inplace(struct des3_ctx *ctx, u_char *buf, u_int n)
{
	return des3_dec(ctx, buf, buf, n);
}

int des3_dec_close(struct des3_ctx *ctx)
{
	free(ctx);
	return 0;
}
