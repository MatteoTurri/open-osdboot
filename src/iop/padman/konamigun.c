/* The commands of the light gun of Konami. */

#include <sio2man.h>
#include "sio2cmds.h"

static void KonamiGunReadData(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_READ_DATA;
	buf[2] = 0;
	buf[3] = 0;
	buf[4] = 0;
}

static u_int KonamiGunGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int KonamiGunGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int KonamiGunRegData(void)
{
	return padRegData(PAD_PACKET_SIZE(PAD_ID_KONAMIGUN));
}

static u_int KonamiGunSize1(void)
{
	return PAD_PACKET_SIZE(PAD_ID_KONAMIGUN);
}

static u_int KonamiGunSize2(void)
{
	return PAD_PACKET_SIZE(PAD_ID_KONAMIGUN);
}

static u_int KonamiGunEnterConfigMode(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_CONFIG_MODE;
	buf[2] = 0;
	buf[3] = PAD_CONFIG_ENTER;
	buf[4] = 0;
	return PAD_PACKET_SIZE(PAD_ID_KONAMIGUN);
}

void sio2cmdInitKonamiGun(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_KONAMIGUN);
	s.readdata = KonamiGunReadData;
	s.getportctrl1 = KonamiGunGetPortCtrl1;
	s.getportctrl2 = KonamiGunGetPortCtrl2;
	s.reg_data = KonamiGunRegData;
	s.size1 = KonamiGunSize1;
	s.size2 = KonamiGunSize2;
	s.enterconfigmode = KonamiGunEnterConfigMode;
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
