/* The commands of the mouse. */

#include <sio2man.h>
#include "sio2cmds.h"

static void MouseReadData(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_READ_DATA;
	buf[2] = 0;
	buf[3] = 0;
	buf[4] = 0;
	buf[5] = 0;
	buf[6] = 0;
}

static u_int MouseGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int MouseGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int MouseRegData(void)
{
	return padRegData(PAD_PACKET_SIZE(PAD_ID_MOUSE));
}

static u_int MouseSize1(void)
{
	return PAD_PACKET_SIZE(PAD_ID_MOUSE);
}

static u_int MouseSize2(void)
{
	return PAD_PACKET_SIZE(PAD_ID_MOUSE);
}

static u_int MouseEnterConfigMode(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_CONFIG_MODE;
	buf[2] = 0;
	buf[3] = PAD_CONFIG_ENTER;
	buf[4] = 0;
	buf[5] = 0;
	buf[6] = 0;
	return PAD_PACKET_SIZE(PAD_ID_MOUSE);
}

void sio2cmdInitMouse(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_MOUSE);
	s.readdata = MouseReadData;
	s.getportctrl1 = MouseGetPortCtrl1;
	s.getportctrl2 = MouseGetPortCtrl2;
	s.reg_data = MouseRegData;
	s.size1 = MouseSize1;
	s.size2 = MouseSize2;
	s.enterconfigmode = MouseEnterConfigMode;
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
