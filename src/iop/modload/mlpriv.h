/* MODLOAD: what its files share. */

#ifndef MODLOAD_MLPRIV_H
#define MODLOAD_MLPRIV_H

#include <types.h>

/* a doubly linked list, or a link in one; the head is a node of its own */
struct queue {
	struct queue *next;
	struct queue *prev;
};

/* list.c */
void list_init(struct queue *list);
int list_empty(struct queue *list);
void list_remove(struct queue *node);
int list_node_is_only(struct queue *node);
void list_insert(struct queue *list, struct queue *node);

/* romfile.c */
void *SearchRomFile(void *start, void *end, u_int *name);

#endif /* MODLOAD_MLPRIV_H */
