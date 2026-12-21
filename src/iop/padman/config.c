/* The commands of a controller in its configuration mode. */

#include <sio2man.h>
#include "sio2cmds.h"

static inline void ConfigCommand(u_char *buf, u_char command, u_char arg, u_char fill)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = command;
	buf[2] = 0;
	buf[3] = arg;
	buf[4] = fill;
	buf[5] = fill;
	buf[6] = fill;
	buf[7] = fill;
	buf[8] = fill;
}

static void ConfigReadData(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_READ_DATA, PAD_CONFIG_FILL, PAD_CONFIG_FILL);
}

static u_int ConfigGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int ConfigGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int ConfigRegData(void)
{
	return padRegData(PAD_CONFIG_SIZE);
}

static u_int ConfigSize1(void)
{
	return PAD_CONFIG_SIZE;
}

static u_int ConfigSize2(void)
{
	return PAD_CONFIG_SIZE;
}

static u_int ConfigExitConfigMode(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_CONFIG_MODE, 0, PAD_CONFIG_FILL);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigQueryModel(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_QUERY_MODEL, PAD_CONFIG_FILL, PAD_CONFIG_FILL);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigQueryAct(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_QUERY_ACT, 0, PAD_CONFIG_FILL);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigQueryComb(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_QUERY_COMB, 0, PAD_CONFIG_FILL);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigQueryMode(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_QUERY_MODE, 0, PAD_CONFIG_FILL);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigQueryButtonMask(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_QUERY_BUTTON_MASK, PAD_CONFIG_FILL, PAD_CONFIG_FILL);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigSetButtonInfo(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_SET_BUTTON_INFO, 0, 0);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigSetVrefParam(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_SET_VREF_PARAM, 0, 0);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigSetMainMode(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_SET_MAIN_MODE, 0, 0);
	return PAD_CONFIG_SIZE;
}

static u_int ConfigSetActAlign(u_char *buf)
{
	ConfigCommand(buf, PAD_CMD_SET_ACT_ALIGN, 0, 0);
	return PAD_CONFIG_SIZE;
}

void sio2cmdInitConfig(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_CONFIG);
	s.readdata = ConfigReadData;
	s.getportctrl1 = ConfigGetPortCtrl1;
	s.getportctrl2 = ConfigGetPortCtrl2;
	s.reg_data = ConfigRegData;
	s.size1 = ConfigSize1;
	s.size2 = ConfigSize2;
	s.enterconfigmode = NULL;
	s.exitconfigmode = ConfigExitConfigMode;
	s.querymodel = ConfigQueryModel;
	s.queryact = ConfigQueryAct;
	s.querycomb = ConfigQueryComb;
	s.querymode = ConfigQueryMode;
	s.querybuttonmask = ConfigQueryButtonMask;
	s.setbuttoninfo = ConfigSetButtonInfo;
	s.setvrefparam = ConfigSetVrefParam;
	s.setmainmode = ConfigSetMainMode;
	s.setactalign = ConfigSetActAlign;
	SetupCmds(&s);
}
