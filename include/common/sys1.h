#ifndef SYS1_H
#define SYS1_H

/* SIF RPC between the boot program and BBSYS101. */
#define SYS1_SERVER 0x80000f02

/* the functions of the Sys1 driver: the read of the key record, and the
   call that follows it, whatever the read gave */
#define SYS1_FN_GET     0x39b
#define SYS1_FN_END     0x18e
#define SYS1_SEND_SIZE  0x10
#define SYS1_RECV_SIZE  0x30
#define SYS1_BUF_WORDS  16

struct sys1_key {
	u_char data[32];
};

#define SYS1_RECORD_KEY { \
    0xc1, 0xbe, 0x65, 0x26, 0x77, 0xe1, 0x2e, 0x06, \
}

#endif /* SYS1_H */
