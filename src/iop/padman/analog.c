/* The commands of the analog controller (DUALSHOCK). */

#include <sio2man.h>
#include "sio2cmds.h"

static void AnalogReadData(u_char *buf)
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
	buf[13] = 0;
	buf[14] = 0;
}

static u_int AnalogGetPortCtrl1(u_int stat70bit, u_int model)
{
	union sio2_port_ctrl1 ctrl;

	ctrl.word = 0;
	if (stat70bit == 0) {
		/* the DUALSHOCK 2 (bit 1 of the model) at twice the clock */
		ctrl.f.att_low_per = (model & PAD_MODEL_DUALSHOCK2) ? 2 * SIO2_ATT_PERIOD : SIO2_ATT_PERIOD;
		ctrl.f.att_min_high_per = (model & PAD_MODEL_DUALSHOCK2) ? 2 * SIO2_ATT_PERIOD : SIO2_ATT_PERIOD;
		ctrl.f.baud0_div = (model & PAD_MODEL_DUALSHOCK2) ? SIO2_BAUD0_DIV / 2 : SIO2_BAUD0_DIV;
		ctrl.f.baud1_div = SIO2_BAUD1_DIV;
	} else {
		ctrl.f.att_low_per = SIO2_ATT_PERIOD;
		ctrl.f.att_min_high_per = SIO2_ATT_PERIOD;
		ctrl.f.baud0_div = PAD_ALT_DIV;
		ctrl.f.baud1_div = SIO2_BAUD1_DIV;
	}
	return ctrl.word;
}

static u_int AnalogGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, SIO2_ACK_TIMEOUT);
}

static u_int AnalogEnterConfigMode(u_char *buf)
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
	buf[13] = 0;
	buf[14] = 0;
	return PAD_PACKET_SIZE(PAD_ID_DUALSHOCK2);
}

void sio2cmdInitAnalog(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_ANALOG);
	s.readdata = AnalogReadData;
	s.getportctrl1 = AnalogGetPortCtrl1;
	s.getportctrl2 = AnalogGetPortCtrl2;
	s.reg_data = NULL;
	s.size1 = NULL;
	s.size2 = NULL;
	s.enterconfigmode = AnalogEnterConfigMode;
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
