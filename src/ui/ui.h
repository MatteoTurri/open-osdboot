#ifndef UI_H
#define UI_H

/*
 * Rectangles, character screens, keys and the widgets of the boot menu.
 */

#include <stddef.h>
#include "gfx/gs.h"

struct font;

/* A rectangle: inclusive corners and size. */
struct rect {
	int x0, y0;
	int x1, y1;
	int w, h;
};

/* Attributes: colors in bits 0-7 (background, foreground), cell attribute
   in bits 8-15, drawing flags above. */
#define ATTR_FG_SHIFT   4
#define ATTR_CELL_SHIFT 8
#define ATTR_COLOR_MASK 0xff
#define ATTR(fg, bg)    ((fg) << ATTR_FG_SHIFT | (bg))
#define ATTR_FG(a)      ((a) >> ATTR_FG_SHIFT & 0xf)
#define ATTR_BG(a)      ((a) & 0xf)
#define ATTR_FOCUS      (CELL_FOCUS << ATTR_CELL_SHIFT)
#define ATTR_ON         (CELL_REVERSE << ATTR_CELL_SHIFT)
#define ATTR_FRAME      0x10000
#define ATTR_FRAME_HI   0x20000
#define ATTR_TITLE      0x40000
#define ATTR_NOCLEAR    0x80000

#define CELL_SET_ATTR(c, a) {                   \
        (c).attr = (a) >> ATTR_CELL_SHIFT;      \
        (c).fg = (a) >> ATTR_FG_SHIFT;          \
        (c).bg = (a);                           \
    }

/* colors: indices into ui_palette */
#define UI_BLUE         0
#define UI_WHITE        1
#define UI_BLACK        2

/* A character screen: its bounds and its cells, row after row. */
struct screen {
	struct rect r;
	struct cell *cells;
};

/* Key codes: 0x01-0x7f are characters. */
#define KEY_TIMEOUT     0x80
#define KEY_SELECTED    0x81
#define KEY_BS          0x82
#define KEY_RETURN      0x83
#define KEY_DEL         0x84
#define KEY_ESC         0x85
#define KEY_TAB         0x86
#define KEY_PAD         0x87    /* + pad button bit, L2 to LEFT */
#define KEY_UP          0x93
#define KEY_RIGHT       0x94
#define KEY_DOWN        0x95
#define KEY_LEFT        0x96
#define KEY_OK          0x97
#define KEY_CANCEL      0x98
#define KEY_HELP        0x99
#define KEY_YES         0x9a
#define KEY_NO          0x9b
#define KEY_NONE        0x9c
#define KEY_USER        0x9d

/* A node of a doubly linked list; a list head is a node too. */
struct list {
	void *next;
	void *prev;
};

struct ui;
struct widget;

struct widget_ops {
	const char *name;
	int (*init)(struct ui *ui, struct widget *w);
	void (*draw)(struct ui *ui, struct widget *w);
	int (*input)(struct ui *ui, struct widget *w, int *timeout);
	void (*set_value)(struct ui *ui, struct widget *w, int value);
	void (*set_text)(struct ui *ui, struct widget *w, char *text);
};

#define WIDGET_ROOT     1
#define WIDGET_TEXT     2
#define WIDGET_GROUP    3
#define WIDGET_BUTTON   4
#define WIDGET_PAD      5

/* Flags, by widget type. */
#define TEXT_CENTER     0x1
#define GROUP_VERTICAL  0x1
#define BUTTON_VALUE    0x400
#define BUTTON_TOGGLE   0x800
#define BUTTON_RADIO    0x1000
#define BUTTON_PRESSED  0x2000

/* group_focus() direction and wrap flag */
#define FOCUS_NEXT      0
#define FOCUS_PREV      1
#define FOCUS_WRAP      2

/* The top byte selects the positioning mode. */
#define POS_MASK        0xff000000
#define POS_CENTER      0x03000000
#define POS_NEXT        0x04000000

struct widget {
	int type;                   /* WIDGET_* */
	int flags;                  /* by type */
	int id;                     /* for widget_find_id() */
	int x, y;                   /* in the parent, or POS_* */
	int w, h;
	int attr;                   /* ATTR_* and colors */
	int value;                  /* of a button: on, or the key it returns */
	unsigned char *text;
	int unused_28;              /* unused, but part of the layout */
	struct widget *focus;       /* the child with the focus */
	struct widget *parent;
	int nchildren;
	struct list children;
	struct list node;
	struct rect r;
	void *ops;          /* struct widget_ops */
};

/* The operations of widget w. */
#define OPS(w)          ((struct widget_ops *)(w)->ops)
#define node_widget(p) ((struct widget *)((char *)(p) - offsetof(struct widget, node)))

struct group {
	struct widget w;
	struct widget **items;
	int nitems;
};

struct ui {
	struct screen scr;
	struct font *font;
	struct widget *root;
	int unused_24;              /* unused, but part of the layout */
	int x, y;           /* of the screen on the display */
	int *keys;          /* keys that select a button */
	int nkeys;
	int delay;          /* auto-repeat, in frames */
	int rate;
	int pad_on;         /* read the pad */
	unsigned short pad_held;    /* the buttons held, by bit */
	int pad_repeat;     /* repeats when decremented below zero */
	int pad_last_bit;   /* of the button returned last */
	int kb_on;          /* read the USB keyboards */
	int kb_repeat;      /* repeats when decremented to zero */
	int kb_last_key;
};

extern struct widget_ops root_ops;
extern struct widget_ops text_ops;
extern struct widget_ops button_ops;
extern struct widget_ops group_ops;
extern struct widget_ops pad_ops;

extern struct widget ui_pad;
extern struct widget ui_hpad1, ui_hpad2, ui_hpad3, ui_hpad4;
extern struct widget ui_vpad1, ui_vpad2, ui_vpad3, ui_vpad4;

extern int *ui_nowait;          /* poll for one frame */

/* ui.c */
void rect_set(struct rect *r, int x, int y, int w, int h);
void rect_resize(struct rect *r, int w, int h);
void rect_move(struct rect *r, int x, int y);
void rect_offset(struct rect *r, int dx, int dy);
void rect_center(struct rect *r, struct rect *outer);
void rect_intersect(struct rect *r, struct rect *clip);
void rect_union(struct rect *r, struct rect *other);
int rect_is_empty(struct rect *r);
void scr_vline(struct screen *scr, int x, int y, int len, const int *parts, int attr);
void scr_hline(struct screen *scr, int x, int y, int len, const int *parts, int attr);
void scr_box(struct screen *scr, int x, int y, int w, int h, int attr);
void scr_box_rect(struct screen *scr, struct rect *r, int attr);
void scr_puts(struct screen *scr, struct rect *r, int attr, const unsigned char *s);
void scr_printf(struct screen *scr, struct rect *r, int attr, const char *fmt, ...);
void scr_printf_at(struct screen *scr, int x, int y, int attr, const char *fmt, ...);
const char *key_name(unsigned int key);
int ui_input_init(struct ui *ui);
void ui_set_input(struct ui *ui, int pad_on, int kb_on);
int ui_getkey(struct ui *ui, int *timeout);
int ui_show(struct ui *ui, int display);
int ui_init(struct ui *ui, struct cell *cells, int display, struct font *font, int w, int h, int x, int y, int fg,
    int bg);
int root_init(struct ui *ui, struct widget *w);
int root_input(struct ui *ui, struct widget *w, int *timeout);
void ui_draw(struct ui *ui);

/* widget.c */
void widget_init(struct ui *ui, struct widget *w);
void widget_draw(struct ui *ui, struct widget *w);
int widget_input(struct ui *ui, struct widget *w, int *timeout);
void widget_move(struct ui *ui, struct widget *w, int x, int y);
void widget_layout(struct ui *ui, struct widget *w);
void widget_add(struct ui *ui, struct widget *parent, struct widget *w);
void widget_remove(struct ui *ui, struct widget *parent, struct widget *w);
void ui_add(struct ui *ui, struct widget *w);
void ui_remove(struct ui *ui, struct widget *w);
struct widget *widget_find_id(struct ui *ui, struct widget *w, int id);
struct widget *widget_find_value(struct ui *ui, struct widget *w, int value);
void widget_set_value(struct ui *ui, struct widget *w, int value);
void widget_set_text(struct ui *ui, struct widget *w, char *text);
struct widget *group_focus(struct ui *ui, struct widget *g, struct widget *w, int dir);
void text_size(struct ui *ui, const unsigned char *s, int *w, int *h);
int text_init(struct ui *ui, struct widget *w);
void text_draw(struct ui *ui, struct widget *w);
int button_input(struct ui *ui, struct widget *w, int *timeout);
void button_set_value(struct ui *ui, struct widget *w, int value);
void group_draw(struct ui *ui, struct widget *w);
int group_init(struct ui *ui, struct widget *w);
int group_input(struct ui *ui, struct widget *w, int *timeout);

#endif /* UI_H */
