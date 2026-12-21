/* The commands of the Jogcon. */

#include <sio2man.h>
#include "sio2cmds.h"

#define PAD_JOGCON_SIZE 13

static void JogconReadData(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_READ_DATA;
	buf[2] = 0;
	buf[3] = 0;
	buf[4] = 0;
	buf[5] = 0;
	buf[6] = 0;
	buf[7] = 0;
	buf[8] = 0;
	buf[9] = 0;
	buf[10] = 0;
	buf[11] = 0;
	buf[12] = 0;
}

static u_int JogconGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int JogconGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int JogconRegData(void)
{
	return padRegData(PAD_JOGCON_SIZE);
}

static u_int JogconSize1(void)
{
	return PAD_JOGCON_SIZE;
}

static u_int JogconSize2(void)
{
	return PAD_JOGCON_SIZE;
}

static u_int JogconEnterConfigMode(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_CONFIG_MODE;
	buf[2] = 0;
	buf[3] = PAD_CONFIG_ENTER;
	buf[4] = 0;
	buf[5] = 0;
	buf[6] = 0;
	buf[7] = 0;
	buf[8] = 0;
	buf[9] = 0;
	buf[10] = 0;
	buf[11] = 0;
	buf[12] = 0;
	return PAD_JOGCON_SIZE;
}

void sio2cmdInitJogcon(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_JOGCON);
	s.readdata = JogconReadData;
	s.getportctrl1 = JogconGetPortCtrl1;
	s.getportctrl2 = JogconGetPortCtrl2;
	s.reg_data = JogconRegData;
	s.size1 = JogconSize1;
	s.size2 = JogconSize2;
	s.enterconfigmode = JogconEnterConfigMode;
	s.exitconfigmode = NULL;
	s.querymodel = NULL;
	s.queryact = NULL;
	s.querycomb = NULL;
	s.querymode = NULL;
	s.querybuttonmask = NULL;
	s.setbuttoninfo = NULL;
	s.setvrefparam = NULL;
	s.setmainmode = NULL;
	s.setactalign = NULL;
	SetupCmds(&s);
}
