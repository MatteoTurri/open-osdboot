/* The commands of the neGcon. */

#include <sio2man.h>
#include "sio2cmds.h"

static void NegiconReadData(u_char *buf)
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
}

static u_int NegiconGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int NegiconGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int NegiconRegData(void)
{
	return padRegData(PAD_PACKET_SIZE(PAD_ID_NEGICON));
}

static u_int NegiconSize1(void)
{
	return PAD_PACKET_SIZE(PAD_ID_NEGICON);
}

static u_int NegiconSize2(void)
{
	return PAD_PACKET_SIZE(PAD_ID_NEGICON);
}

static u_int NegiconEnterConfigMode(u_char *buf)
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
	return PAD_PACKET_SIZE(PAD_ID_NEGICON);
}

void sio2cmdInitNegicon(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_NEGICON);
	s.readdata = NegiconReadData;
	s.getportctrl1 = NegiconGetPortCtrl1;
	s.getportctrl2 = NegiconGetPortCtrl2;
	s.reg_data = NegiconRegData;
	s.size1 = NegiconSize1;
	s.size2 = NegiconSize2;
	s.enterconfigmode = NegiconEnterConfigMode;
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
