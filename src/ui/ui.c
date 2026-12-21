/*
 * Rectangles, character screens, keyboard and pad input, and the root widget.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <libpad.h>
#include <libusbkb.h>
#include "boot/dbg.h"
#include "boot/util.h"
#include "ui.h"
#include "gfx/vbl.h"

#ifdef UI_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* USB keyboard modifier bits. */
#define KB_CTRL         (USBKB_MKEY_L_CTRL | USBKB_MKEY_R_CTRL)
#define KB_SHIFT        (USBKB_MKEY_L_SHIFT | USBKB_MKEY_R_SHIFT)

#define SCR_BUF_SIZE    0x400

static char scr_buf[SCR_BUF_SIZE];
static char scr_buf_at[SCR_BUF_SIZE];
static char key_buf[16];
static USBKBINFO_t kb_info;
static USBKBDATA_t kb_data;

struct rect rect_null = { 0, 0, 0, 0, 0, 0 };
struct rect rect_max = { -9999, -9999, 10000, 10000, 20000, 20000 }; /* unused, but part of the layout */

void rect_set(struct rect *r, int x, int y, int w, int h)
{
	DPRINTF(("rect_set\n"));
	r->x0 = x;
	r->y0 = y;
	r->x1 = x + w - 1;
	r->y1 = y + h - 1;
	r->w = w;
	r->h = h;
}

void rect_resize(struct rect *r, int w, int h)
{
	r->x1 = r->x0 + w - 1;
	r->w = w;
	r->y1 = r->y0 + h - 1;
	r->h = h;
}

void rect_move(struct rect *r, int x, int y)
{
	DPRINTF(("rect_move\n"));
	r->x0 = x;
	r->y0 = y;
	r->x1 = x + r->w - 1;
	r->y1 = y + r->h - 1;
}

void rect_offset(struct rect *r, int dx, int dy)
{
	r->x0 += dx;
	r->y0 += dy;
	r->x1 += dx;
	r->y1 += dy;
}

void rect_center(struct rect *r, struct rect *outer)
{
	DPRINTF(("rect_center\n"));
	rect_move(r, outer->x0 + (outer->w - r->w) / 2, outer->y0 + (outer->h - r->h) / 2);
}

/* Clips r to clip; r becomes empty when they do not overlap. */
void rect_intersect(struct rect *r, struct rect *clip)
{
	if (r->x1 < clip->x0 || r->x0 > clip->x1 || r->y1 < clip->y0 || r->y0 > clip->y1) {
		*r = rect_null;
		return;
	}
	if (r->x0 < clip->x0) {
		r->x0 = clip->x0;
	}
	if (r->x1 > clip->x1) {
		r->x1 = clip->x1;
	}
	if (r->y0 < clip->y0) {
		r->y0 = clip->y0;
	}
	if (r->y1 > clip->y1) {
		r->y1 = clip->y1;
	}
	r->w = r->x1 - r->x0 + 1;
	r->h = r->y1 - r->y0 + 1;
}

/* Ignores other if its width is zero. */
void rect_union(struct rect *r, struct rect *other)
{
	DPRINTF(("rect_union\n"));
	if (rect_is_empty(other)) {
		return;
	}
	if (r->x0 > other->x0) {
		r->x0 = other->x0;
	}
	if (r->y0 > other->y0) {
		r->y0 = other->y0;
	}
	if (r->x1 < other->x1) {
		r->x1 = other->x1;
	}
	if (r->y1 < other->y1) {
		r->y1 = other->y1;
	}
	r->w = r->x1 - r->x0 + 1;
	r->h = r->y1 - r->y0 + 1;
}

int rect_is_empty(struct rect *r)
{
	return r->w == 0;
}

/* Both line routines take the first, interior and last glyphs in parts. */
void scr_vline(struct screen *scr, int x, int y, int len, const int *parts, int attr)
{
	struct cell c;
	struct cell *p, *first, *last;

	DPRINTF(("scr_vline\n"));
	if (x < scr->r.x0 || x > scr->r.x1) {
		return;
	}
	first = &scr->cells[y * scr->r.w + x];
	last = &scr->cells[(y + len - 1) * scr->r.w + x];
	CELL_SET_ATTR(c, attr);
	for (p = first; p <= last; p += scr->r.w, y++) {
		if (y < scr->r.y0 || y > scr->r.y1) {
			continue;
		}
		if (p == first) {
			c.ch = parts[0];
		} else if (p == last) {
			c.ch = parts[2];
		} else {
			c.ch = parts[1];
		}
		*p = c;
	}
}

void scr_hline(struct screen *scr, int x, int y, int len, const int *parts, int attr)
{
	struct cell c;
	struct cell *p, *first, *last;

	DPRINTF(("scr_hline\n"));
	if (y < scr->r.y0 || y > scr->r.y1) {
		return;
	}
	first = &scr->cells[y * scr->r.w + x];
	last = &scr->cells[y * scr->r.w + x + len - 1];
	CELL_SET_ATTR(c, attr);
	for (p = first; p <= last; p++, x++) {
		if (x < scr->r.x0 || x > scr->r.x1) {
			continue;
		}
		if (p == first) {
			c.ch = parts[0];
		} else if (p == last) {
			c.ch = parts[2];
		} else {
			c.ch = parts[1];
		}
		*p = c;
	}
}

/* the frame characters of the font: corners and lines */
#define BOX_TL          0x98
#define BOX_TR          0x99
#define BOX_BL          0x9b
#define BOX_BR          0x9a
#define BOX_H           0x95
#define BOX_V           0x96

/* Clears the interior and draws the optional frame outside it. */
void scr_box(struct screen *scr, int x, int y, int w, int h, int attr)
{
	struct cell c;
	struct rect r;
	int top[3] = { BOX_TL, BOX_H, BOX_TR };
	int side[3] = { BOX_V, BOX_V, BOX_V };
	int bottom[3] = { BOX_BL, BOX_H, BOX_BR };
	int i, j, k, skip;

	DPRINTF(("scr_box\n"));
	CELL_SET_ATTR(c, attr);
	c.ch = ' ';
	rect_set(&r, x, y, w, h);
	rect_intersect(&r, &scr->r);
	k = r.y0 * scr->r.w + r.x0;
	skip = scr->r.w - r.w;
	for (i = 0; i < r.h; i++) {
		for (j = 0; j < r.w; j++) {
			scr->cells[k++] = c;
		}
		k += skip;
	}
	if (attr & ATTR_FRAME) {
		if (attr & ATTR_FRAME_HI) {
			attr |= ATTR_ON;
		}
		scr_hline(scr, x - 1, y - 1, w + 2, top, attr);
		scr_hline(scr, x - 1, y + h, w + 2, bottom, attr);
		scr_vline(scr, x - 1, y, h, side, attr);
		scr_vline(scr, x + w, y, h, side, attr);
	}
}

void scr_box_rect(struct screen *scr, struct rect *r, int attr)
{
	DPRINTF(("scr_box_rect\n"));
	scr_box(scr, r->x0, r->y0, r->w, r->h, attr);
}

/* Both bytes of an EUC-JP kanji lie in the range 0xa1 to 0xfe. */
#define IS_KANJI(c) ((unsigned char)((c) - 0xa1) <= 0xfe - 0xa1)

/* Writes s into r, wrapping at the right edge; EUC-JP pairs take two cells. */
void scr_puts(struct screen *scr, struct rect *r, int attr, const unsigned char *s)
{
	const unsigned char *p;
	struct cell c;
	struct rect clip;
	int x, y, i;

	DPRINTF(("scr_puts\n"));
	if (!(attr & ATTR_NOCLEAR)) {
		scr_box_rect(scr, r, attr);
	}
	CELL_SET_ATTR(c, attr);
	clip = *r;
	x = r->x0;
	y = r->y0;
	rect_intersect(&clip, &scr->r);
	if (y > clip.y1) {
		return;
	}
	i = y * scr->r.w + x;
	p = s;
	while (*p != '\0' && y <= clip.y1) {
		if (*p == '\n') {
			p++;
		} else if (IS_KANJI(*p)) {
			if (x + 1 <= clip.x1) {
				if (x >= clip.x0 && IS_KANJI(p[1])) {
					c.ch = p[0] << 8 | p[1];
					scr->cells[i] = c;
				}
				p++;
				i += 2;
				x += 2;
				if (*p == '\0') {
					break;
				}
				p++;
				continue;
			}
		} else {
			if (x <= clip.x1) {
				if (x >= clip.x0) {
					c.ch = *p;
					scr->cells[i] = c;
				}
				p++;
				i++;
				x++;
				continue;
			}
		}
		x = r->x0;
		y++;
		i = y * scr->r.w + x;
	}
}

void scr_printf(struct screen *scr, struct rect *r, int attr, const char *fmt, ...)
{
	va_list ap;

	DPRINTF(("scr_printf\n"));
	va_start(ap, fmt);
	vsprintf(scr_buf, fmt, ap);
	va_end(ap);
	scr_puts(scr, r, attr, scr_buf);
}

/* a size past any screen: the text is clipped only by the screen */
#define SCR_UNBOUNDED   1000

void scr_printf_at(struct screen *scr, int x, int y, int attr, const char *fmt, ...)
{
	struct rect r;
	va_list ap;

	DPRINTF(("scr_printf_at\n"));
	va_start(ap, fmt);
	vsprintf(scr_buf_at, fmt, ap);
	va_end(ap);
	rect_set(&r, x, y, SCR_UNBOUNDED, SCR_UNBOUNDED);
	scr_puts(scr, &r, attr | ATTR_NOCLEAR, scr_buf_at);
}

/* the columns of kb_keymap, by modifier; KB_COL_NONE for the others */
#define KB_COL_NONE     -1
#define KB_COL_PLAIN    0
#define KB_COL_SHIFT    1
#define KB_COL_CTRL     2
#define KB_NCOLS        3

/* USB keyboard keys by usage ID: the key alone, with Shift, with Ctrl. */
int kb_keymap[][KB_NCOLS] = {
	{ 0, 0, 0 },   /* 0x00 */
	{ 0, 0, 0 },   /* 0x01 */
	{ 0, 0, 0 },   /* 0x02 */
	{ 0, 0, 0 },   /* 0x03 */
	{ 'a', 'A', 0x01 },   /* 0x04 */
	{ 'b', 'B', 0x02 },   /* 0x05 */
	{ 'c', 'C', 0x03 },   /* 0x06 */
	{ 'd', 'D', 0x04 },   /* 0x07 */
	{ 'e', 'E', 0x05 },   /* 0x08 */
	{ 'f', 'F', 0x06 },   /* 0x09 */
	{ 'g', 'G', 0x07 },   /* 0x0a */
	{ 'h', 'H', 0x08 },   /* 0x0b */
	{ 'i', 'I', 0x09 },   /* 0x0c */
	{ 'j', 'J', 0x0a },   /* 0x0d */
	{ 'k', 'K', 0x0b },   /* 0x0e */
	{ 'l', 'L', 0x0c },   /* 0x0f */
	{ 'm', 'M', 0x0d },   /* 0x10 */
	{ 'n', 'N', 0x0e },   /* 0x11 */
	{ 'o', 'O', 0x0f },   /* 0x12 */
	{ 'p', 'P', 0x10 },   /* 0x13 */
	{ 'q', 'Q', 0x11 },   /* 0x14 */
	{ 'r', 'R', 0x12 },   /* 0x15 */
	{ 's', 'S', 0x13 },   /* 0x16 */
	{ 't', 'T', 0x14 },   /* 0x17 */
	{ 'u', 'U', 0x15 },   /* 0x18 */
	{ 'v', 'V', 0x16 },   /* 0x19 */
	{ 'w', 'W', 0x17 },   /* 0x1a */
	{ 'x', 'X', 0x18 },   /* 0x1b */
	{ 'y', 'Y', 0x19 },   /* 0x1c */
	{ 'z', 'Z', 0x1a },   /* 0x1d */
	{ '1', '!', 0 },   /* 0x1e */
	{ '2', '@', 0 },   /* 0x1f */
	{ '3', '#', 0 },   /* 0x20 */
	{ '4', '$', 0 },   /* 0x21 */
	{ '5', '%', 0 },   /* 0x22 */
	{ '6', '^', 0 },   /* 0x23 */
	{ '7', '&', 0 },   /* 0x24 */
	{ '8', '*', 0 },   /* 0x25 */
	{ '9', '(', 0 },   /* 0x26 */
	{ '0', ')', 0 },   /* 0x27 */
	{ KEY_RETURN, KEY_RETURN, 0 },   /* 0x28 */
	{ KEY_ESC, KEY_ESC, 0 },   /* 0x29 */
	{ KEY_BS, KEY_BS, 0 },   /* 0x2a */
	{ KEY_TAB, KEY_TAB, 0 },   /* 0x2b */
	{ ' ', ' ', 0 },   /* 0x2c */
	{ '-', '_', 0 },   /* 0x2d */
	{ '+', '=', 0 },   /* 0x2e */
	{ '[', '{', 0 },   /* 0x2f */
	{ ']', '}', 0 },   /* 0x30 */
	{ '\\', '|', 0 },   /* 0x31 */
	{ 0, 0, 0 },   /* 0x32 */
	{ ':', ':', 0 },   /* 0x33 */
	{ '\'', '"', 0 },   /* 0x34 */
	{ '`', '~', 0 },   /* 0x35 */
	{ ',', '<', 0 },   /* 0x36 */
	{ '.', '>', 0 },   /* 0x37 */
	{ '/', '?', 0 },   /* 0x38 */
	{ 0, 0, 0 },   /* 0x39 */
	{ 0, 0, 0 },   /* 0x3a */
	{ 0, 0, 0 },   /* 0x3b */
	{ 0, 0, 0 },   /* 0x3c */
	{ 0, 0, 0 },   /* 0x3d */
	{ 0, 0, 0 },   /* 0x3e */
	{ 0, 0, 0 },   /* 0x3f */
	{ 0, 0, 0 },   /* 0x40 */
	{ 0, 0, 0 },   /* 0x41 */
	{ 0, 0, 0 },   /* 0x42 */
	{ 0, 0, 0 },   /* 0x43 */
	{ 0, 0, 0 },   /* 0x44 */
	{ 0, 0, 0 },   /* 0x45 */
	{ 0, 0, 0 },   /* 0x46 */
	{ 0, 0, 0 },   /* 0x47 */
	{ 0, 0, 0 },   /* 0x48 */
	{ 0, 0, 0 },   /* 0x49 */
	{ 0, 0, 0 },   /* 0x4a */
	{ 0, 0, 0 },   /* 0x4b */
	{ KEY_DEL, KEY_DEL, 0 },   /* 0x4c */
	{ 0, 0, 0 },   /* 0x4d */
	{ 0, 0, 0 },   /* 0x4e */
	{ KEY_RIGHT, KEY_RIGHT, 0 },   /* 0x4f */
	{ KEY_LEFT, KEY_LEFT, 0 },   /* 0x50 */
	{ KEY_DOWN, KEY_DOWN, 0 },   /* 0x51 */
	{ KEY_UP, KEY_UP, 0 },   /* 0x52 */
	{ 0, 0, 0 },   /* 0x53 */
	{ '/', '/', 0 },   /* 0x54 */
	{ '*', '*', 0 },   /* 0x55 */
	{ '-', '-', 0 },   /* 0x56 */
	{ '+', '+', 0 },   /* 0x57 */
	{ KEY_RETURN, KEY_RETURN, 0 },   /* 0x58 */
	{ '1', '1', 0 },   /* 0x59 */
	{ '2', '2', 0 },   /* 0x5a */
	{ '3', '3', 0 },   /* 0x5b */
	{ '4', '4', 0 },   /* 0x5c */
	{ '5', '5', 0 },   /* 0x5d */
	{ '6', '6', 0 },   /* 0x5e */
	{ '7', '7', 0 },   /* 0x5f */
	{ '8', '8', 0 },   /* 0x60 */
	{ '9', '9', 0 },   /* 0x61 */
	{ '0', '0', 0 },   /* 0x62 */
	{ '.', '.', 0 },   /* 0x63 */
	{ 0, 0, 0 },   /* 0x64 */
	{ 0, 0, 0 },   /* 0x65 */
	{ 0, 0, 0 },   /* 0x66 */
	{ '=', '=', 0 },   /* 0x67 */
};
int kb_nkeys = ARRAY_COUNT(kb_keymap);

const char *key_names[] = {
	[0] = "NULL",
	[KEY_TIMEOUT] = "TIMEOUT",
	[KEY_SELECTED] = "SELECTED",
	[KEY_BS] = "BS",
	[KEY_RETURN] = "RETURN",
	[KEY_DEL] = "DEL",
	[KEY_ESC] = "ESC",
	[KEY_TAB] = "TAB",
	[KEY_PAD + 0] = "L2",
	[KEY_PAD + 1] = "R2",
	[KEY_PAD + 2] = "L1",
	[KEY_PAD + 3] = "R1",
	[KEY_PAD + 4] = "TRIANGLE",
	[KEY_PAD + 5] = "CIRCLE",
	[KEY_PAD + 6] = "CROSS",
	[KEY_PAD + 7] = "SQUARE",
	[KEY_PAD + 8] = "SELECT",
	[KEY_PAD + 9] = "L3",
	[KEY_PAD + 10] = "R3",
	[KEY_PAD + 11] = "START",
	[KEY_UP] = "UP",
	[KEY_RIGHT] = "RIGHT",
	[KEY_DOWN] = "DOWN",
	[KEY_LEFT] = "LEFT",
	[KEY_OK] = "OK",
	[KEY_CANCEL] = "CANCEL",
	[KEY_HELP] = "HELP",
	[KEY_YES] = "YES",
	[KEY_NO] = "NO",
};

int ui_nowait_frames = 0;
int *ui_nowait = &ui_nowait_frames;

const char *key_name(unsigned int key)
{
	if (key >= 1 && key < KEY_TIMEOUT) {
		if (key >= 0x20) {
			sprintf(key_buf, "CHAR(%c)", key);
		} else {
			sprintf(key_buf, "CHAR(0x%02x)", key);
		}
		return key_buf;
	}
	if (key < KEY_USER) {
		return key_names[key]; /* KEY_NONE would index past the table */
	}
	return "USER?";
}

struct widget ui_root = { WIDGET_ROOT };
struct widget_ops root_ops = { "Root", root_init, NULL, root_input, NULL, NULL };
int ui_palette[4] = { 0x00a23626, 0x00ffffff, 0x00000000, 0x00ffffff };
int ui_keys[] = { KEY_RETURN };

/* the auto-repeat, in frames: before the first repeat, and between them */
#define UI_REPEAT_DELAY 30
#define UI_REPEAT_RATE  6

#define PAD_RDATA_SIZE  32      /* capacity of the pad data buffer */
#define PAD_NBUTTONS    16

int ui_input_init(struct ui *ui)
{
	ui->delay = UI_REPEAT_DELAY;
	ui->rate = UI_REPEAT_RATE;
	ui->pad_on = 0;
	ui->pad_held = 0;
	ui->kb_on = 0;
	ui->kb_last_key = 0;
	return 0;
}

void ui_set_input(struct ui *ui, int pad_on, int kb_on)
{
	ui->pad_on = pad_on;
	ui->kb_on = kb_on;
}

/* Draws the screen and polls input once per frame. A NULL timeout waits
   indefinitely. Zero still allows one poll before KEY_TIMEOUT. */
int ui_getkey(struct ui *ui, int *timeout)
{
	u_char rdata[PAD_RDATA_SIZE];
	int result;
	u_short buttons;
	int i, bit, mod, key;

	for (;;) {
		vbl_wait();
		gs_draw_screen(ui->scr.cells);
		/* Scan new presses cyclically before repeating the last button. */
		if (ui->pad_on != 0
		    && (scePadGetState(0, 0) == scePadStateStable || scePadGetState(0, 0) == scePadStateFindCTP1)
		    && scePadRead(0, 0, rdata) != 0 && rdata[0] == 0) {
			buttons = ~(rdata[2] << 8 | rdata[3]); /* active low, L2 in bit 0 */
			for (i = 0; i < PAD_NBUTTONS; i++) {
				bit = (i + ui->pad_last_bit + 1) % PAD_NBUTTONS;
				if (!(ui->pad_held >> bit & 1) && (buttons >> bit & 1)) {
					ui->pad_last_bit = bit;
					ui->pad_held = (ui->pad_held & buttons) | 1 << bit;
					ui->pad_repeat = ui->delay;
					return KEY_PAD + bit;
				}
			}
			if (buttons >> ui->pad_last_bit & 1) {
				if (--ui->pad_repeat < 0) {
					ui->pad_repeat = ui->rate;
					ui->pad_held = buttons & ui->pad_held;
					return KEY_PAD + ui->pad_last_bit;
				}
			}
			ui->pad_held = buttons & ui->pad_held;
		}
		/* Only the first reported key of each keyboard is considered. */
		if (ui->kb_on != 0 && sceUsbKbGetInfo(&kb_info) == USBKB_OK) {
			sceUsbKbSync(USBKB_WAIT, &result);
			DPRINTF(("ui_getkey: keyboard info %d, %d connected\n", result, kb_info.now_connect));
			if (result == USBKB_OK) {
				key = 0;
				for (i = 0; i < kb_info.max_connect; i++) {
					if (kb_info.status[i] == 0) {
						continue;
					}
					sceUsbKbSetCodeType(i, USBKB_CODETYPE_RAW);
					DPRINTF(("ui_getkey: read keyboard %d\n", i));
					if (sceUsbKbRead(i, &kb_data) != USBKB_OK) {
						DPRINTF(("ui_getkey: sceUsbKbRead(%d) failed\n", i));
						continue;
					}
					sceUsbKbSync(USBKB_WAIT, &result);
					if (result != USBKB_OK || kb_data.len == 0) {
						continue;
					}
					mod = KB_COL_NONE;
					if (kb_data.mkey == 0) {
						mod = KB_COL_PLAIN;
					}
					if ((kb_data.mkey & KB_SHIFT) && !(kb_data.mkey & ~KB_SHIFT)) {
						mod = KB_COL_SHIFT;
					} else if ((kb_data.mkey & KB_CTRL) && !(kb_data.mkey & ~KB_CTRL)) {
						mod = KB_COL_CTRL;
					}
					if (mod != KB_COL_NONE && kb_data.keycode[0] < kb_nkeys) {
						key = kb_keymap[kb_data.keycode[0]][mod];
						break;
					}
				}
				if (key == 0) {
					ui->kb_last_key = 0;
				} else if (ui->kb_last_key != key) {
					ui->kb_last_key = key;
					ui->kb_repeat = ui->delay;
					return key;
				} else if (--ui->kb_repeat <= 0) {
					ui->kb_repeat = ui->rate;
					return key;
				}
			}
		}
		if (timeout != NULL && (*timeout == 0 || --*timeout <= 0)) {
			return KEY_TIMEOUT;
		}
	}
}

int ui_show(struct ui *ui, int display)
{
	vbl_wait();
	gs_init(display, ui_palette[ATTR_BG(ui->root->attr)]);
	gs_set_screen(ui->font, ui->root->w, ui->root->h, ui->x, ui->y);
	gs_set_palette(ui_palette);
	return 0;
}

int ui_init(struct ui *ui, struct cell *cells, int display, struct font *font, int w, int h, int x, int y, int fg,
    int bg)
{
	DPRINTF(("ui_init\n"));
	ui_root.w = w;
	ui_root.attr = ATTR(fg, bg);
	ui_root.h = h;
	widget_init(ui, &ui_root);
	rect_set(&ui_root.r, 0, 0, w, h);
	memset(ui, 0, sizeof(*ui));
	rect_set(&ui->scr.r, 0, 0, w, h);
	ui->scr.cells = cells;
	ui->font = font;
	ui->root = &ui_root;
	ui->x = x;
	ui->y = y;
	ui->keys = ui_keys;
	ui->nkeys = ARRAY_COUNT(ui_keys);
	return ui_show(ui, display);
}

int root_init(struct ui *ui, struct widget *w)
{}

/* The root passes input to its first child. */
int root_input(struct ui *ui, struct widget *w, int *timeout)
{
	DPRINTF(("root_input\n"));
	if (w->children.next == &w->children) {
		return ui_getkey(ui, timeout);
	}
	return widget_input(ui, node_widget(w->children.next), timeout);
}

void ui_draw(struct ui *ui)
{
	widget_draw(ui, ui->root);
}
