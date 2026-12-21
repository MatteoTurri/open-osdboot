/*
 * The widgets of the boot menu: text, buttons, groups and pads.
 */

#include <string.h>
#include "boot/dbg.h"
#include "ui.h"

#ifdef UI_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* Circular lists with a sentinel at the head. */
#define LIST_INIT(l)            \
    do {                        \
        (l)->next = (l);        \
        (l)->prev = (l);        \
    } while (0)

#define FOR_EACH_CHILD_NODE(p, w) \
    for ((p) = (w)->children.next; (p) != &(w)->children; (p) = (p)->next)

void widget_init(struct ui *ui, struct widget *w)
{
	if (w->ops == NULL) {
		switch (w->type) {
		case WIDGET_ROOT:
			w->ops = &root_ops;
			break;
		case WIDGET_TEXT:
			w->ops = &text_ops;
			break;
		case WIDGET_GROUP:
			w->ops = &group_ops;
			break;
		case WIDGET_BUTTON:
			w->ops = &button_ops;
			break;
		case WIDGET_PAD:
			w->ops = &pad_ops;
			break;
		}
	}
	w->parent = NULL;
	w->focus = NULL;
	w->nchildren = 0;
	LIST_INIT(&w->children);
	if (OPS(w)->init != NULL) {
		OPS(w)->init(ui, w);
	}
}

/* The last window on the root has its frame and title in reverse video. */
void widget_draw(struct ui *ui, struct widget *w)
{
	struct rect r;
	struct list *p;
	int top;
	int attr;
	int len;

	DPRINTF(("widget_draw\n"));
	top = ui->root->children.prev == &w->node;
	if (top) {
		scr_box_rect(&ui->scr, &w->r, w->attr | ATTR_FRAME_HI);
	} else {
		scr_box_rect(&ui->scr, &w->r, w->attr);
	}
	if (w->attr & ATTR_TITLE) {
		attr = w->attr & ATTR_COLOR_MASK;
		if (top) {
			attr |= ATTR_ON;
		}
		len = strlen(w->text);
		if (len >= w->r.w) {
			rect_set(&r, w->r.x0, w->r.y0 - 1, w->r.w, 1);
			scr_printf(&ui->scr, &r, attr, w->text);
		} else {
			scr_printf_at(&ui->scr, w->r.x0 + (w->r.w - len) / 2, w->r.y0 - 1, attr, w->text);
		}
	}
	if (OPS(w)->draw != NULL) {
		OPS(w)->draw(ui, w);
	}
	FOR_EACH_CHILD_NODE(p, w)
	{
		widget_draw(ui, node_widget(p));
	}
}

int widget_input(struct ui *ui, struct widget *w, int *timeout)
{
	DPRINTF(("widget_input\n"));
	if (w != NULL && OPS(w)->input != NULL) {
		return OPS(w)->input(ui, w, timeout);
	}
	return ui_getkey(ui, timeout);
}

void widget_move(struct ui *ui, struct widget *w, int x, int y)
{
	rect_move(&w->r, x, y);
}

/* Converts parent-relative coordinates to screen coordinates. Equal foreground
   and background colors select the parent's colors. */
void widget_layout(struct ui *ui, struct widget *w)
{
	struct list *p;

	if (ATTR_FG(w->attr) == ATTR_BG(w->attr)) {
		w->attr = (w->attr & ~ATTR_COLOR_MASK) | (unsigned char)w->parent->attr;
	}
	rect_set(&w->r, w->x + w->parent->r.x0, w->y + w->parent->r.y0, w->w, w->h);
	DPRINTF(("widget_layout: %d,%d-%d,%d\n", w->r.x0, w->r.y0, w->r.x1, w->r.y1));
	FOR_EACH_CHILD_NODE(p, w)
	{
		widget_layout(ui, node_widget(p));
	}
}

void widget_add(struct ui *ui, struct widget *parent, struct widget *w)
{
	struct list *head, *node;

	DPRINTF(("widget_add\n"));
	head = &parent->children;
	node = &w->node;
	w->parent = parent;
	((struct list *)head->prev)->next = node;
	node->next = head;
	node->prev = head->prev;
	head->prev = node;
	parent->nchildren++;
	if (parent->focus == NULL && OPS(w)->input != NULL) {
		parent->focus = w;
	}
}

void widget_remove(struct ui *ui, struct widget *parent, struct widget *w)
{
	struct list *node = &w->node;

	DPRINTF(("widget_remove\n"));
	((struct list *)node->next)->prev = node->prev;
	((struct list *)node->prev)->next = node->next;
	w->parent = NULL;
	parent->nchildren--;
	if (parent->focus == w) {
		parent->focus = NULL;
	}
}

/* Resolves centered coordinates before laying out the window. */
void ui_add(struct ui *ui, struct widget *w)
{
	DPRINTF(("ui_add\n"));
	widget_add(ui, ui->root, w);
	if ((w->x & POS_MASK) == POS_CENTER) {
		w->x = (ui->root->w - w->w) / 2;
	}
	if ((w->y & POS_MASK) == POS_CENTER) {
		w->y = (ui->root->h - w->h) / 2;
	}
	widget_layout(ui, w);
	widget_draw(ui, ui->root);
}

void ui_remove(struct ui *ui, struct widget *w)
{
	widget_remove(ui, ui->root, w);
	widget_draw(ui, ui->root);
}

struct widget *widget_find_id(struct ui *ui, struct widget *w, int id)
{
	struct list *p;
	struct widget *found;

	if (w == NULL) {
		w = ui->root;
	}
	if (w->id == id) {
		return w;
	}
	FOR_EACH_CHILD_NODE(p, w)
	{
		found = widget_find_id(ui, node_widget(p), id);
		if (found != NULL) {
			return found;
		}
	}
	return NULL;
}

struct widget *widget_find_value(struct ui *ui, struct widget *w, int value)
{
	struct list *p;
	struct widget *found;

	if (w == NULL) {
		w = ui->root;
	}
	if (w->value == value) {
		return w;
	}
	FOR_EACH_CHILD_NODE(p, w)
	{
		found = widget_find_value(ui, node_widget(p), value);
		if (found != NULL) {
			return found;
		}
	}
	return NULL;
}

void widget_set_value(struct ui *ui, struct widget *w, int value)
{
	if (OPS(w)->set_value != NULL) {
		OPS(w)->set_value(ui, w, value);
	} else {
		w->value = value;
	}
}

void widget_set_text(struct ui *ui, struct widget *w, char *text)
{
	if (OPS(w)->set_text != NULL) {
		OPS(w)->set_text(ui, w, text);
	} else {
		w->text = text;
	}
}

/* Focuses w, or searches in the given direction for a child that accepts input. */
struct widget *group_focus(struct ui *ui, struct widget *g, struct widget *w, int dir)
{
	struct list *start;
	struct list *p;

	if (w != NULL) {
		g->focus = w;
		return w;
	}
	if (g->children.next == &g->children) {
		g->focus = NULL;
		return NULL;
	}
	start = g->focus != NULL ? &g->focus->node : &g->children;
	p = dir & FOCUS_PREV ? start->prev : start->next;
	while (p != start) {
		if (p == &g->children) {
			if (!(dir & FOCUS_WRAP)) {
				return g->focus;
			}
			continue; /* FOCUS_WRAP would loop here. No caller sets it. */
		}
		w = node_widget(p);
		if (OPS(w)->input != NULL) {
			g->focus = w;
			return w;
		}
		p = dir & FOCUS_PREV ? p->prev : p->next;
	}
	return g->focus;
}

void text_draw(struct ui *ui, struct widget *w)
{
	struct cell c;
	struct rect clip;
	int x, y;
	int dx, dy;
	int width;
	int i;
	unsigned char *s;

	DPRINTF(("text_draw\n"));
	CELL_SET_ATTR(c, w->attr);
	dy = 0;
	dx = 0;
	text_size(ui, w->text, &x, &y);
	if (w->flags & TEXT_CENTER) {
		dx = (w->r.w - x) / 2;
		dy = (w->r.h - y) / 2;
	}
	clip = w->r;
	rect_intersect(&clip, &ui->scr.r);
	y = w->r.y0 + dy;
	x = w->r.x0 + dx;
	if (y > clip.y1) {
		return;
	}
	width = ui->scr.r.w;
	s = w->text;
	i = y * width + x;
	while (*s != '\0') {
		if (*s == '\n') {
			if (y == clip.y1) {
				break;
			}
			x = w->r.x0 + dx;
			i = ++y * width + x;
		} else {
			if (x >= clip.x0 && x <= clip.x1) {
				c.ch = *s;
				ui->scr.cells[i] = c;
			}
			x++;
			i++;
		}
		s++;
	}
}

/* Measures line widths in bytes. A trailing newline adds an empty line. */
void text_size(struct ui *ui, const unsigned char *s, int *w, int *h)
{
	int n, maxw, lines;

	maxw = 0;
	lines = 0;
	n = 0;
	for (;; s++) {
		if (*s == '\n' || *s == '\0') {
			lines++;
			if (maxw < n) {
				maxw = n;
			}
			n = 0;
			if (*s == '\0') {
				break;
			}
		} else {
			n++;
		}
	}
	if (w != NULL) {
		*w = maxw;
	}
	if (h != NULL) {
		*h = lines;
	}
}

int text_init(struct ui *ui, struct widget *w)
{
	if (w->w == 0) {
		text_size(ui, w->text, &w->w, &w->h);
	}
}

/* Selection returns the button value for BUTTON_VALUE and KEY_SELECTED
   for toggles. BUTTON_PRESSED sets the value before reading the key. */
int button_input(struct ui *ui, struct widget *w, int *timeout)
{
	int key;
	int i;

	w->attr |= ATTR_FOCUS;
	widget_draw(ui, w);
	if (w->flags & BUTTON_PRESSED) {
		widget_set_value(ui, w, 1);
		key = ui_getkey(ui, timeout);
	} else {
		key = ui_getkey(ui, timeout);
		for (i = 0; i < ui->nkeys; i++) {
			if (ui->keys[i] == key) {
				break;
			}
		}
		if (i < ui->nkeys) {
			if (w->flags & BUTTON_VALUE) {
				key = w->value;
			} else if (w->flags & BUTTON_TOGGLE) {
				if (!(w->flags & BUTTON_RADIO)) {
					widget_set_value(ui, w, !w->value);
				} else {
					widget_set_value(ui, w, 1);
				}
				key = KEY_SELECTED;
			}
		}
	}
	w->attr &= ~ATTR_FOCUS;
	widget_draw(ui, w);
	return key;
}

/* Selecting a radio button clears its radio siblings. */
void button_set_value(struct ui *ui, struct widget *w, int value)
{
	struct widget *parent = w->parent;
	struct list *p;
	struct widget *c;

	if (w->value == value) {
		return;
	}
	if (value != 0 && (w->flags & BUTTON_RADIO) && parent != NULL) {
		FOR_EACH_CHILD_NODE(p, parent)
		{
			c = node_widget(p);
			if (c != w && c->type == WIDGET_BUTTON && (c->flags & BUTTON_RADIO)) {
				widget_set_value(ui, c, 0);
			}
		}
	}
	w->value = value;
	if (value != 0) {
		w->attr |= ATTR_ON;
	} else {
		w->attr &= ~ATTR_ON;
	}
	widget_draw(ui, w);
}

void group_draw(struct ui *ui, struct widget *w)
{}

/* POS_NEXT offsets start at the group's current extent. Centered items
   wait for the final size. Spacers reserve space without becoming children. */
int group_init(struct ui *ui, struct widget *w)
{
	struct group *g = (struct group *)w;
	struct widget **items = g->items;
	struct widget save;
	struct widget *c;
	int width, height;
	int cw, ch;
	int i;

	DPRINTF(("group_init\n"));
	height = 0;
	width = 0;
	for (i = 0; i < g->nitems; i++) {
		save = *items[i];
		widget_init(ui, items[i]);
		if ((items[i]->x & POS_MASK) == POS_NEXT) {
			items[i]->x = width + (items[i]->x & ~POS_MASK);
			if (items[i]->attr & ATTR_FRAME) {
				items[i]->x++;
			}
		}
		if ((items[i]->y & POS_MASK) == POS_NEXT) {
			items[i]->y = height + (items[i]->y & ~POS_MASK);
			if (items[i]->attr & ATTR_FRAME) {
				items[i]->y++;
			}
		}
		c = items[i];
		cw = c->attr & ATTR_FRAME ? c->w + 2 : c->w;
		ch = c->attr & ATTR_FRAME ? c->h + 2 : c->h;
		if (!(c->x & POS_MASK) && width < c->x + cw) {
			width = c->x + cw;
		}
		if (width < cw) {
			width = cw;
		}
		if (!(c->y & POS_MASK) && height < c->y + ch) {
			height = c->y + ch;
		}
		if (height < ch) {
			height = ch;
		}
		if (save.type == WIDGET_PAD) {
			*c = save;
		}
	}
	if (w->w == 0) {
		w->w = width;
	}
	if (w->h == 0) {
		w->h = height;
	}
	for (i = 0; i < g->nitems; i++) {
		if ((items[i]->x & POS_MASK) == POS_CENTER) {
			items[i]->x = (w->w - items[i]->w) / 2;
		}
		if ((items[i]->y & POS_MASK) == POS_CENTER) {
			items[i]->y = (w->h - items[i]->h) / 2;
		}
	}
	for (i = 0; i < g->nitems; i++) {
		if (items[i]->type != WIDGET_PAD) {
			widget_add(ui, w, items[i]);
		}
	}
}

#define GROUP_MOVE(prev, next)                      \
    do {                                            \
        switch (key) {                              \
        default:                                    \
            return key;                             \
        case next:                                  \
            group_focus(ui, w, NULL, FOCUS_NEXT);   \
            return KEY_NONE;                        \
        case prev:                                  \
            group_focus(ui, w, NULL, FOCUS_PREV);   \
            return KEY_NONE;                        \
        }                                           \
    } while (0)

/* With a focused child, consumes arrow keys along the group axis. */
int group_input(struct ui *ui, struct widget *w, int *timeout)
{
	int key;

	DPRINTF(("group_input\n"));
	widget_draw(ui, w);
	if (w->focus == NULL) {
		group_focus(ui, w, NULL, FOCUS_NEXT);
		if (w->focus == NULL) {
			return ui_getkey(ui, timeout);
		}
	}
	key = widget_input(ui, w->focus, timeout);
	if (w->flags & GROUP_VERTICAL) {
		GROUP_MOVE(KEY_UP, KEY_DOWN);
	} else {
		GROUP_MOVE(KEY_LEFT, KEY_RIGHT);
	}
}

struct widget_ops text_ops = { "Text", text_init, text_draw, NULL, NULL, NULL };
struct widget_ops button_ops = { "TextButton", text_init, text_draw, button_input, button_set_value, NULL };
struct widget_ops group_ops = { "Group", group_init, group_draw, group_input, NULL, NULL };
struct widget_ops pad_ops = { "Pad", NULL, NULL, NULL, NULL, NULL };

/* Spacers for the items of a group: an empty one, and gaps of 1 to 4
   cells across and down. */
struct widget ui_pad = { WIDGET_PAD }; /* unused, but part of the layout */
struct widget ui_hpad1 = { WIDGET_PAD, 0, 0, POS_NEXT | 1 }; /* unused, but part of the layout */
struct widget ui_hpad2 = { WIDGET_PAD, 0, 0, POS_NEXT | 2 }; /* unused, but part of the layout */
struct widget ui_hpad3 = { WIDGET_PAD, 0, 0, POS_NEXT | 3 }; /* unused, but part of the layout */
struct widget ui_hpad4 = { WIDGET_PAD, 0, 0, POS_NEXT | 4 }; /* unused, but part of the layout */
struct widget ui_vpad1 = { WIDGET_PAD, 0, 0, 0, POS_NEXT | 1 }; /* unused, but part of the layout */
struct widget ui_vpad2 = { WIDGET_PAD, 0, 0, 0, POS_NEXT | 2 }; /* unused, but part of the layout */
struct widget ui_vpad3 = { WIDGET_PAD, 0, 0, 0, POS_NEXT | 3 }; /* unused, but part of the layout */
struct widget ui_vpad4 = { WIDGET_PAD, 0, 0, 0, POS_NEXT | 4 }; /* unused, but part of the layout */
