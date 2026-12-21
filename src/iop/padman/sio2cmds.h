/* The commands of each type of controller, by the high nibble of its id. */

#ifndef PADMAN_SIO2CMDS_H
#define PADMAN_SIO2CMDS_H

#include <sio2man.h>

#define SIO2_CMD_MAX        16

/* the ids the controllers answer with: the type in the high nibble, the 16-bit words of data in the low one */
#define PAD_ID_NONE         0xff
#define PAD_ID_FINDPADS     0x01
#define PAD_ID_MOUSE        0x12
#define PAD_ID_NEGICON      0x23
#define PAD_ID_KONAMIGUN    0x31
#define PAD_ID_DIGITAL      0x41
#define PAD_ID_JOYSTICK     0x53
#define PAD_ID_NAMCOGUN     0x63
#define PAD_ID_ANALOG       0x73
#define PAD_ID_DUALSHOCK2   0x79    /* the analog controller with its pressure-sensitive buttons on */
#define PAD_ID_JOGCON       0xe3
#define PAD_ID_CONFIG       0xf3

#define PAD_ID_HI(id)       ((id) >> 4)
#define PAD_ID_LO(id)       ((id) & 0xf)

/* the first two bytes sent to a controller: its address, then the command */
#define PAD_ADDRESS                 0x01
#define PAD_CMD_SET_VREF_PARAM      0x40
#define PAD_CMD_QUERY_BUTTON_MASK   0x41
#define PAD_CMD_READ_DATA           0x42
#define PAD_CMD_CONFIG_MODE         0x43    /* 1 in the fourth byte enters the mode, 0 leaves it */
#define PAD_CMD_SET_MAIN_MODE       0x44
#define PAD_CMD_QUERY_MODEL         0x45
#define PAD_CMD_QUERY_ACT           0x46
#define PAD_CMD_QUERY_COMB          0x47
#define PAD_CMD_QUERY_MODE          0x4c
#define PAD_CMD_SET_ACT_ALIGN       0x4d
#define PAD_CMD_SET_BUTTON_INFO     0x4f

/* the third byte of an answer, after the id */
#define PAD_DATA_START              0x5a

#define PAD_PACKET_SIZE(id) (PAD_ID_LO(id) * 2 + 3)
#define PAD_CONFIG_SIZE PAD_PACKET_SIZE(PAD_ID_CONFIG)
#define PAD_CONFIG_FILL 0x5a
#define PAD_CONFIG_ENTER 1
#define PAD_MODEL_DUALSHOCK2 2
#define PAD_ALT_DIV 0x06
#define PAD_ALT_TIMEOUT 0x012c
#define PAD_PROBE_TIMEOUT 0x000a

/* A set stat70 bit selects the alternate clock and timeout. */
static inline u_int padPortCtrl1(u_int stat70bit)
{
	union sio2_port_ctrl1 ctrl;

	ctrl.word = 0;
	if (stat70bit == 0) {
		ctrl.f.att_low_per = SIO2_ATT_PERIOD;
		ctrl.f.att_min_high_per = SIO2_ATT_PERIOD;
		ctrl.f.baud0_div = SIO2_BAUD0_DIV;
		ctrl.f.baud1_div = SIO2_BAUD1_DIV;
	} else {
		ctrl.f.att_low_per = SIO2_ATT_PERIOD;
		ctrl.f.att_min_high_per = SIO2_ATT_PERIOD;
		ctrl.f.baud0_div = PAD_ALT_DIV;
		ctrl.f.baud1_div = SIO2_BAUD1_DIV;
	}
	return ctrl.word;
}

static inline u_int padPortCtrl2(u_int stat70bit, u_int timeout)
{
	union sio2_port_ctrl2 ctrl;

	ctrl.word = 0;
	if (stat70bit == 0) {
		ctrl.f.ack_timeout_per = timeout;
		ctrl.f.inter_byte_per = 2;
	} else {
		ctrl.f.ack_timeout_per = PAD_ALT_TIMEOUT;
		ctrl.f.inter_byte_per = 2;
	}
	return ctrl.word;
}

static inline u_int padRegData(u_int size)
{
	union sio2_regdata reg;

	reg.word = 0;
	reg.f.type = SIO2_TR_NORMAL;
	reg.f.tx_size = size;
	reg.f.rx_size = size;
	return reg.word;
}

/*
 * What a controller type registers: how to talk to it and the commands it
 * knows, each filling the buffer to send. The timing depends on the bit of
 * the port in SIO2's stat70 and on the model.
 */
typedef struct {
	u_char id;                  /* PAD_ID_HI of the ids of the type */
	void (*readdata)(u_char *buf);
	u_int (*getportctrl1)(u_int stat70bit, u_int model);
	u_int (*getportctrl2)(u_int stat70bit);
	u_int (*reg_data)(void);
	u_int (*size1)(void);       /* the bytes sent */
	u_int (*size2)(void);       /* the bytes received */
	u_int (*enterconfigmode)(u_char *buf);
	u_int (*exitconfigmode)(u_char *buf);
	u_int (*querymodel)(u_char *buf);
	u_int (*queryact)(u_char *buf);
	u_int (*querycomb)(u_char *buf);
	u_int (*querymode)(u_char *buf);
	u_int (*querybuttonmask)(u_char *buf);
	u_int (*setbuttoninfo)(u_char *buf);
	u_int (*setvrefparam)(u_char *buf);
	u_int (*setmainmode)(u_char *buf);
	u_int (*setactalign)(u_char *buf);
} sio2Cmds_t;

int SetupCmds(sio2Cmds_t *s);
u_int sio2cmdCheckId(u_char id);
void sio2CmdSetReadData(u_char id, u_char *buf);
u_int sio2CmdGetPortCtrl1(u_char id, u_int stat70bit, u_int model);
u_int sio2CmdGetPortCtrl2(u_char id, u_int stat70bit);
u_int pdGetInSize(u_char id);
u_int pdGetOutSize(u_char id);
u_int pdGetRegData(u_char id);
u_int sio2CmdSetEnterConfigMode(u_char id, u_char *buf);
u_int sio2CmdSetExitConfigMode(u_char id, u_char *buf);
u_int sio2CmdSetQueryModel(u_char id, u_char *buf);
u_int sio2CmdSetQueryAct(u_char id, u_char *buf);
u_int sio2CmdSetQueryComb(u_char id, u_char *buf);
u_int sio2CmdSetQueryMode(u_char id, u_char *buf);
u_int sio2CmdSetQueryButtonMask(u_char id, u_char *buf);
u_int sio2CmdSetSetButtonInfo(u_char id, u_char *buf);
u_int sio2CmdSetSetVrefParam(u_char id, u_char *buf);
u_int sio2CmdSetSetMainMode(u_char id, u_char *buf);
u_int sio2CmdSetSetActAlign(u_char id, u_char *buf);
void sio2cmdReset(void);
void sio2cmdInitFindPads(void);
void sio2cmdInitMouse(void);
void sio2cmdInitNegicon(void);
void sio2cmdInitKonamiGun(void);
void sio2cmdInitDigital(void);
void sio2cmdInitJoystick(void);
void sio2cmdInitNamcoGun(void);
void sio2cmdInitAnalog(void);
void sio2cmdInitJogcon(void);
void sio2cmdInitConfig(void);

#endif /* PADMAN_SIO2CMDS_H */
