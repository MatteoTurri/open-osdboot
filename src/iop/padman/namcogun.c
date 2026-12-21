/* The commands of the light gun of Namco (G-Con). */

#include <sio2man.h>
#include "sio2cmds.h"

static void NamcoGunReadData(u_char *buf)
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

static u_int NamcoGunGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int NamcoGunGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int NamcoGunRegData(void)
{
	return padRegData(PAD_PACKET_SIZE(PAD_ID_NAMCOGUN));
}

static u_int NamcoGunSize1(void)
{
	return PAD_PACKET_SIZE(PAD_ID_NAMCOGUN);
}

static u_int NamcoGunSize2(void)
{
	return PAD_PACKET_SIZE(PAD_ID_NAMCOGUN);
}

static u_int NamcoGunEnterConfigMode(u_char *buf)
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
	return PAD_PACKET_SIZE(PAD_ID_NAMCOGUN);
}

void sio2cmdInitNamcoGun(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_NAMCOGUN);
	s.readdata = NamcoGunReadData;
	s.getportctrl1 = NamcoGunGetPortCtrl1;
	s.getportctrl2 = NamcoGunGetPortCtrl2;
	s.reg_data = NamcoGunRegData;
	s.size1 = NamcoGunSize1;
	s.size2 = NamcoGunSize2;
	s.enterconfigmode = NamcoGunEnterConfigMode;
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
