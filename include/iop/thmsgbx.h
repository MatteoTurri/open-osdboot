/* thmsgbx: message boxes. */

#ifndef IOP_THMSGBX_H
#define IOP_THMSGBX_H

#include <types.h>

struct MbxParam {
	u_int attr;
	u_int option;
};

/* attr */
#define MBA_THFIFO          0x000   /* the waiting threads in the order they came */
#define MBA_THPRI           0x001   /* in the order of their priorities */
#define MBA_MSFIFO          0x000   /* the messages in the order they came */
#define MBA_MSPRI           0x004   /* in the order of their priorities */

/* the head of a message, which the message box links its messages through */
typedef struct _MsgPacket {
	struct _MsgPacket *next;
	u_char msgPriority;
	u_char dummy[3];
} MsgPacket;

int CreateMbx(struct MbxParam *param);
int DeleteMbx(int mbxid);
int SendMbx(int mbxid, MsgPacket *msg);
int ReceiveMbx(MsgPacket **recvmsg, int mbxid);

/* the state of a message box */
struct MbxInfo {
	u_int attr;
	u_int option;
	int numWaitThreads;
	int numMessage;
	MsgPacket *topPacket;
	int reserved[2];
};

int iSendMbx(int mbxid, MsgPacket *msg);
int PollMbx(MsgPacket **recvmsg, int mbxid);
int ReferMbxStatus(int mbxid, struct MbxInfo *info);
int iReferMbxStatus(int mbxid, struct MbxInfo *info);

#endif /* IOP_THMSGBX_H */
