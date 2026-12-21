/* libusbkb: USB keyboards, driven by the usbkeybd IOP module. */

#ifndef SCE_LIBUSBKB_H
#define SCE_LIBUSBKB_H

#include <eetypes.h>

#define USBKB_MAX_STATUS        127
#define USBKB_MAX_KEYCODES      62

/* error codes */
#define USBKB_OK                0
#define USBKB_NG                (-1)
#define USBKB_E_SIF             (-2)
#define USBKB_E_PAR1            (-11)
#define USBKB_E_PAR2            (-12)

/* sceUsbKbSync() */
#define USBKB_WAIT              0
#define USBKB_NO_WAIT           1
#define USBKB_DONE              0
#define USBKB_EXEC              1

/* sceUsbKbSetLEDMode() */
#define USBKB_LED_MODE_MANUAL   0
#define USBKB_LED_MODE_AUTO1    1
#define USBKB_LED_MODE_AUTO2    2

/* sceUsbKbSetReadMode() */
#define USBKB_RMODE_INPUTCHAR   0
#define USBKB_RMODE_PACKET      1

/* sceUsbKbSetCodeType() */
#define USBKB_CODETYPE_RAW      0
#define USBKB_CODETYPE_ASCII    1

/* sceUsbKbSetArrangement() */
#define USBKB_ARRANGEMENT_101   0
#define USBKB_ARRANGEMENT_106   1
#define USBKB_ARRANGEMENT_106_KANA  2

/* LED bits */
#define USBKB_LED_NUM_LOCK      0x01
#define USBKB_LED_CAPS_LOCK     0x02
#define USBKB_LED_SCROLL_LOCK   0x04
#define USBKB_LED_COMPOSE       0x08
#define USBKB_LED_KANA          0x10

/* modifier key bits */
#define USBKB_MKEY_L_CTRL       0x01
#define USBKB_MKEY_L_SHIFT      0x02
#define USBKB_MKEY_L_ALT        0x04
#define USBKB_MKEY_L_WIN        0x08
#define USBKB_MKEY_R_CTRL       0x10
#define USBKB_MKEY_R_SHIFT      0x20
#define USBKB_MKEY_R_ALT        0x40
#define USBKB_MKEY_R_WIN        0x80

/* converted key codes */
#define USBKB_KEYPAD            0x4000
#define USBKB_RAWDAT            0x8000

/* raw key codes */
#define USBKEYC_NO_EVENT        0x00
#define USBKEYC_E_ROLLOVER      0x01    /* more keys down than the report holds */

typedef struct {
	int max_connect;
	int now_connect;
	u_char status[USBKB_MAX_STATUS];
} USBKBINFO_t;

typedef struct {
	int led;
	int mkey;
	int len;
	u_short keycode[USBKB_MAX_KEYCODES];
} USBKBDATA_t;

int sceUsbKbInit(int *max_connect);
int sceUsbKbEnd(void);
int sceUsbKbGetInfo(USBKBINFO_t *info);
int sceUsbKbRead(u_int no, USBKBDATA_t *data);
int sceUsbKbGetLocation(int no, u_char *location);
int sceUsbKbSetLEDStatus(int no, u_char led);
int sceUsbKbSetLEDMode(int no, int mode);
int sceUsbKbSetRepeat(int no, int sta_time, int interval);
int sceUsbKbSetCodeType(int no, int type);
int sceUsbKbSetArrangement(int no, int arrange);
int sceUsbKbSync(int mode, int *result);
u_short sceUsbKbCnvRawCode(int arrange, int mkey, int led, u_short rawcode);
int sceUsbKbSetReadMode(int no, int rmode);
int sceUsbKbClearRbuf(u_int no);

#endif /* SCE_LIBUSBKB_H */
