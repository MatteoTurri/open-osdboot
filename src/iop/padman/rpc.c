/*
 * The SIF RPC servers through which the EE's pad library calls PADMAN: the
 * pad server, and the extended one, which has no service yet.
 */

#include <kernel.h>
#include <sif.h>
#include <sifrpc.h>
#include <stdio.h>
#include "padman.h"

#define PAD_RPC_ID          0x80000100
#define PAD_RPC_ID_EXT      0x80000101

/* the RPC functions: the code in the first word of the request */
#define PAD_RPC_OPEN        0x01
#define PAD_RPC_INFO_ACT    0x03
#define PAD_RPC_INFO_COMB   0x04
#define PAD_RPC_INFO_MODE   0x05
#define PAD_RPC_SET_MMODE   0x06
#define PAD_RPC_SET_ACTDIR  0x07
#define PAD_RPC_SET_ACTALIGN 0x08
#define PAD_RPC_GET_BTNMASK 0x09
#define PAD_RPC_SET_BTNINFO 0x0a
#define PAD_RPC_SET_VREF    0x0b
#define PAD_RPC_GET_PORTMAX 0x0c
#define PAD_RPC_GET_SLOTMAX 0x0d
#define PAD_RPC_CLOSE       0x0e
#define PAD_RPC_END         0x0f
#define PAD_RPC_INIT        0x10
#define PAD_RPC_GET_MODVER  0x12
#define PAD_RPC_13          0x13
#define PAD_RPC_SET_MODE    0x14

#define RPC_THREAD_PRIO     46
#define RPC_STACK_SIZE      0x800

static struct {
	int thid;
	sceSifQueueData qd;
	sceSifServeData sd;
	u_int buffer[32];
} rpc[2];

static void *RpcPadInit(u_int *data)
{
	data[3] = padInit((void *)data[4]);
	return data;
}

static void *RpcPadEnd(u_int *data)
{
	data[3] = padEnd();
	return data;
}

static void *RpcPadSetMode(u_int *data)
{
	data[2] = padSetMode(data[1]);
	return data;
}

static void *RpcGetModVersion(u_int *data)
{
	data[3] = padGetModVersion();
	return data;
}

static void *RpcPadOpen(u_int *data)
{
	data[3] = padPortOpen(data[1], data[2], data[4], &data[5]);
	return data;
}

static void *RpcPadClose(u_int *data)
{
	data[3] = padPortClose(data[1], data[2], data[4]);
	return data;
}

static void *RpcPadInfoAct(u_int *data)
{
	data[5] = padInfoAct(data[1], data[2], data[3], data[4]);
	return data;
}

static void *RpcPadInfoComb(u_int *data)
{
	data[5] = padInfoComb(data[1], data[2], data[3], data[4]);
	return data;
}

static void *RpcPadInfoMode(u_int *data)
{
	data[5] = padInfoMode(data[1], data[2], data[3], data[4]);
	return data;
}

static void *RpcPadSetMainMode(u_int *data)
{
	data[5] = padSetMainMode(data[1], data[2], data[3], data[4]);
	return data;
}

static void *RpcPadSetActDirect(u_int *data)
{
	data[5] = padSetActDirect(data[1], data[2], (u_char *)&data[3]);
	return data;
}

static void *RpcPadSetActAlign(u_int *data)
{
	data[5] = padSetActAlign(data[1], data[2], (u_char *)&data[3]);
	return data;
}

static void *RpcPadGetButtonMask(u_int *data)
{
	data[3] = padGetButtonMask(data[1], data[2]);
	return data;
}

static void *RpcPadSetButtonInfo(u_int *data)
{
	data[4] = padSetButtonInfo(data[1], data[2], data[3]);
	return data;
}

static void *RpcPadSetVrefParam(u_int *data)
{
	data[7] = padSetVrefParam(data[1], data[2], (u_char *)&data[3]);
	return data;
}

static void *RpcPadGetPortMax(u_int *data)
{
	data[3] = padGetPortMax();
	return data;
}

static void *RpcPadGetSlotMax(u_int *data)
{
	data[3] = padGetSlotMax(data[1]);
	return data;
}

static void *RpcServer(u_int fno, void *buffer, int length)
{
	u_int *data = buffer;

	switch (data[0]) {
	case PAD_RPC_INIT:
		RpcPadInit(data);
		break;
	case PAD_RPC_END:
		RpcPadEnd(data);
		break;
	case PAD_RPC_GET_MODVER:
		RpcGetModVersion(data);
		break;
	case PAD_RPC_OPEN:
		RpcPadOpen(data);
		break;
	case PAD_RPC_CLOSE:
		RpcPadClose(data);
		break;
	case PAD_RPC_INFO_ACT:
		RpcPadInfoAct(data);
		break;
	case PAD_RPC_INFO_COMB:
		RpcPadInfoComb(data);
		break;
	case PAD_RPC_INFO_MODE:
		RpcPadInfoMode(data);
		break;
	case PAD_RPC_SET_MMODE:
		RpcPadSetMainMode(data);
		break;
	case PAD_RPC_SET_ACTDIR:
		RpcPadSetActDirect(data);
		break;
	case PAD_RPC_SET_ACTALIGN:
		RpcPadSetActAlign(data);
		break;
	case PAD_RPC_GET_BTNMASK:
		RpcPadGetButtonMask(data);
		break;
	case PAD_RPC_SET_BTNINFO:
		RpcPadSetButtonInfo(data);
		break;
	case PAD_RPC_SET_VREF:
		RpcPadSetVrefParam(data);
		break;
	case PAD_RPC_GET_PORTMAX:
		RpcPadGetPortMax(data);
		break;
	case PAD_RPC_GET_SLOTMAX:
		RpcPadGetSlotMax(data);
		break;
	case PAD_RPC_SET_MODE:
		RpcPadSetMode(data);
		break;
	case PAD_RPC_13:
		break;
	default:
		printf("invalid function code (%03x)\n", *(u_int *)buffer);
		break;
	}
	return buffer;
}

static void RpcThread(void)
{
	if (!sceSifCheckInit()) {
		printf("yet sif hasn't been init\n");
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&rpc[0].qd, GetThreadId());
	sceSifRegisterRpc(&rpc[0].sd, PAD_RPC_ID, RpcServer, rpc[0].buffer, NULL, NULL, &rpc[0].qd);
	sceSifRpcLoop(&rpc[0].qd);
}

static void *RpcServerExt(u_int fno, void *buffer, int length)
{
	printf("Extend Service : this service is not support\n");
	return buffer;
}

static void RpcThreadExt(void)
{
	if (!sceSifCheckInit()) {
		printf("yet sif hasn't been init\n");
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&rpc[1].qd, GetThreadId());
	sceSifRegisterRpc(&rpc[1].sd, PAD_RPC_ID_EXT, RpcServerExt, rpc[1].buffer, NULL, NULL, &rpc[1].qd);
	sceSifRpcLoop(&rpc[1].qd);
}

int InitRpcServers(int prio)
{
	struct ThreadParam param;

	if (prio == 0)
		prio = RPC_THREAD_PRIO;
	param.attr = TH_C;
	param.entry = RpcThread;
	param.initPriority = prio;
	param.stackSize = RPC_STACK_SIZE;
	if ((rpc[0].thid = CreateThread(&param)) == 0) /* NOTE: bug: both tests accept negative thread IDs */
		return 0;
	StartThread(rpc[0].thid, 0);
	param.attr = TH_C;
	param.entry = RpcThreadExt;
	param.initPriority = prio;
	param.stackSize = RPC_STACK_SIZE;
	if ((rpc[1].thid = CreateThread(&param)) == 0)
		return 0;
	StartThread(rpc[1].thid, 0);
	return 1;
}
