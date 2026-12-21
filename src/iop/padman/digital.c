/* The commands of the digital controller. */

#include <sio2man.h>
#include "sio2cmds.h"

static void DigitalReadData(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_READ_DATA;
	buf[2] = 0;
	buf[3] = 0;
	buf[4] = 0;
}

static u_int DigitalGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int DigitalGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int DigitalRegData(void)
{
	return padRegData(PAD_PACKET_SIZE(PAD_ID_DIGITAL));
}

static u_int DigitalSize1(void)
{
	return PAD_PACKET_SIZE(PAD_ID_DIGITAL);
}

static u_int DigitalSize2(void)
{
	return PAD_PACKET_SIZE(PAD_ID_DIGITAL);
}

static u_int DigitalEnterConfigMode(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_CONFIG_MODE;
	buf[2] = 0;
	buf[3] = PAD_CONFIG_ENTER;
	buf[4] = 0;
	return PAD_PACKET_SIZE(PAD_ID_DIGITAL);
}

void sio2cmdInitDigital(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_DIGITAL);
	s.readdata = DigitalReadData;
	s.getportctrl1 = DigitalGetPortCtrl1;
	s.getportctrl2 = DigitalGetPortCtrl2;
	s.reg_data = DigitalRegData;
	s.size1 = DigitalSize1;
	s.size2 = DigitalSize2;
	s.enterconfigmode = DigitalEnterConfigMode;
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
