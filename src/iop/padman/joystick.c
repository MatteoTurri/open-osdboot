/* The commands of the analog joystick. */

#include <sio2man.h>
#include "sio2cmds.h"

static void JoystickReadData(u_char *buf)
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

static u_int JoystickGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int JoystickGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int JoystickRegData(void)
{
	return padRegData(PAD_PACKET_SIZE(PAD_ID_JOYSTICK));
}

static u_int JoystickSize1(void)
{
	return PAD_PACKET_SIZE(PAD_ID_JOYSTICK);
}

static u_int JoystickSize2(void)
{
	return PAD_PACKET_SIZE(PAD_ID_JOYSTICK);
}

static u_int JoystickEnterConfigMode(u_char *buf)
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
	return PAD_PACKET_SIZE(PAD_ID_JOYSTICK);
}

void sio2cmdInitJoystick(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_JOYSTICK);
	s.readdata = JoystickReadData;
	s.getportctrl1 = JoystickGetPortCtrl1;
	s.getportctrl2 = JoystickGetPortCtrl2;
	s.reg_data = JoystickRegData;
	s.size1 = JoystickSize1;
	s.size2 = JoystickSize2;
	s.enterconfigmode = JoystickEnterConfigMode;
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
