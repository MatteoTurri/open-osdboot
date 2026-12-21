/*
 * The table of the controller types: each registers the commands it knows,
 * which the driver then finds by the id the controller answers with.
 */

#include <sio2man.h>
#include "sio2cmds.h"

static sio2Cmds_t sio2Cmds[SIO2_CMD_MAX];
static int numControllers;

void sio2cmdReset(void)
{
	int i;

	for (i = SIO2_CMD_MAX - 1; i >= 0; i--)
		sio2Cmds[i].id = 0;
	numControllers = 0;
}

int SetupCmds(sio2Cmds_t *s)
{
	int i;

	if (numControllers + 1 >= SIO2_CMD_MAX || s == NULL)
		return 0;
	for (i = 0; i < numControllers; i++) {
		if (s->id == sio2Cmds[i].id)
			return 0;
	}
	sio2Cmds[numControllers].id = s->id;
	sio2Cmds[numControllers].readdata = s->readdata;
	sio2Cmds[numControllers].getportctrl1 = s->getportctrl1;
	sio2Cmds[numControllers].getportctrl2 = s->getportctrl2;
	sio2Cmds[numControllers].reg_data = s->reg_data;
	sio2Cmds[numControllers].size1 = s->size1;
	sio2Cmds[numControllers].size2 = s->size2;
	sio2Cmds[numControllers].enterconfigmode = s->enterconfigmode;
	sio2Cmds[numControllers].exitconfigmode = s->exitconfigmode;
	sio2Cmds[numControllers].querymodel = s->querymodel;
	sio2Cmds[numControllers].queryact = s->queryact;
	sio2Cmds[numControllers].querycomb = s->querycomb;
	sio2Cmds[numControllers].querymode = s->querymode;
	sio2Cmds[numControllers].querybuttonmask = s->querybuttonmask;
	sio2Cmds[numControllers].setbuttoninfo = s->setbuttoninfo;
	sio2Cmds[numControllers].setvrefparam = s->setvrefparam;
	sio2Cmds[numControllers].setmainmode = s->setmainmode;
	sio2Cmds[numControllers].setactalign = s->setactalign;
	numControllers++;
	return 1;
}

u_int sio2cmdCheckId(u_char id)
{
	int i;

	id = PAD_ID_HI(id);
	for (i = 0; i < numControllers; i++) {
		if (id == sio2Cmds[i].id)
			return 1;
	}
	return 0;
}

void sio2CmdSetReadData(u_char id, u_char *buf)
{
	int i;

	id = PAD_ID_HI(id);
	for (i = 0; i < numControllers; i++) {
		if (id == sio2Cmds[i].id && sio2Cmds[i].readdata != NULL) {
			sio2Cmds[i].readdata(buf);
			return;
		}
	}
}

u_int sio2CmdGetPortCtrl1(u_char id, u_int stat70bit, u_int model)
{
	int i;

	id = PAD_ID_HI(id);
	for (i = 0; i < numControllers; i++) {
		if (id == sio2Cmds[i].id && sio2Cmds[i].getportctrl1 != NULL)
			return sio2Cmds[i].getportctrl1(stat70bit, model);
	}
	return 0;
}

u_int sio2CmdGetPortCtrl2(u_char id, u_int stat70bit)
{
	int i;

	id = PAD_ID_HI(id);
	for (i = 0; i < numControllers; i++) {
		if (id == sio2Cmds[i].id && sio2Cmds[i].getportctrl2 != NULL)
			return sio2Cmds[i].getportctrl2(stat70bit);
	}
	return 0;
}

/* The sizes of a command and of its answer, from the id; the search for a controller has the digital one's. */
u_int pdGetInSize(u_char id)
{
	if (id == 0)
		id = PAD_ID_DIGITAL;
	return PAD_PACKET_SIZE(id);
}

u_int pdGetOutSize(u_char id)
{
	if (id == 0)
		id = PAD_ID_DIGITAL;
	return PAD_PACKET_SIZE(id);
}

u_int pdGetRegData(u_char id)
{
	union sio2_regdata reg;

	reg.word = 0;
	reg.f.type = SIO2_TR_NORMAL;
	reg.f.tx_size = pdGetInSize(id);
	reg.f.rx_size = pdGetOutSize(id);
	return reg.word;
}

#define SIO2CMD_SET(name, field) \
u_int name(u_char id, u_char *buf) \
{ \
    int i; \
 \
    id = PAD_ID_HI(id); \
    for (i = 0; i < numControllers; i++) { \
        if (id == sio2Cmds[i].id && sio2Cmds[i].field != NULL) \
            return sio2Cmds[i].field(buf); \
    } \
    return 0; \
}

SIO2CMD_SET(sio2CmdSetEnterConfigMode, enterconfigmode)
SIO2CMD_SET(sio2CmdSetExitConfigMode, exitconfigmode)
SIO2CMD_SET(sio2CmdSetQueryModel, querymodel)
SIO2CMD_SET(sio2CmdSetQueryAct, queryact)
SIO2CMD_SET(sio2CmdSetQueryComb, querycomb)
SIO2CMD_SET(sio2CmdSetQueryMode, querymode)
SIO2CMD_SET(sio2CmdSetQueryButtonMask, querybuttonmask)
SIO2CMD_SET(sio2CmdSetSetButtonInfo, setbuttoninfo)
SIO2CMD_SET(sio2CmdSetSetVrefParam, setvrefparam)
SIO2CMD_SET(sio2CmdSetSetMainMode, setmainmode)
SIO2CMD_SET(sio2CmdSetSetActAlign, setactalign)

/* the command that finds what is on a port, whatever the controller */

static void FindPadsReadData(u_char *buf)
{
	buf[0] = PAD_ADDRESS;
	buf[1] = PAD_CMD_READ_DATA;
	buf[2] = 0;
	buf[3] = 0;
	buf[4] = 0;
}

static u_int FindPadsGetPortCtrl1(u_int stat70bit, u_int model)
{
	return padPortCtrl1(stat70bit);
}

static u_int FindPadsGetPortCtrl2(u_int stat70bit)
{
	return padPortCtrl2(stat70bit, PAD_PROBE_TIMEOUT);
}

static u_int FindPadsGetSize1(void)
{
	return PAD_PACKET_SIZE(PAD_ID_DIGITAL);
}

static u_int FindPadsGetSize2(void)
{
	return PAD_PACKET_SIZE(PAD_ID_DIGITAL);
}

static u_int FindPadsRegData(void)
{
	union sio2_regdata reg;

	reg.word = 0;
	reg.f.type = SIO2_TR_NORMAL;
	reg.f.tx_size = FindPadsGetSize1();
	reg.f.rx_size = FindPadsGetSize2();
	return reg.word;
}

static u_int FindPadsEnterConfigMode(u_char *buf)
{
	return 0;
}

void sio2cmdInitFindPads(void)
{
	sio2Cmds_t s;

	s.id = PAD_ID_HI(PAD_ID_FINDPADS);
	s.readdata = FindPadsReadData;
	s.getportctrl1 = FindPadsGetPortCtrl1;
	s.getportctrl2 = FindPadsGetPortCtrl2;
	s.reg_data = FindPadsRegData;
	s.size1 = FindPadsGetSize1;
	s.size2 = FindPadsGetSize2;
	s.enterconfigmode = FindPadsEnterConfigMode;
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
