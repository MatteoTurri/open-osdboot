/* MODLOAD: the doubly linked lists of the areas of AllocLoadMemory() and of their blocks. */

#include "mlpriv.h"

void list_init(struct queue *list)
{
	list->next = list;
	list->prev = list;
}

int list_empty(struct queue *list)
{
	return list->next == list;
}

void list_remove(struct queue *node)
{
	node->next->prev = node->prev;
	node->prev->next = node->next;
}

/* whether the list of node holds node alone */
int list_node_is_only(struct queue *node)
{
	return node->prev == node->next;
}

/* puts node before list: at the end of the list, if list is its head */
void list_insert(struct queue *list, struct queue *node)
{
	node->next = list;
	node->prev = list->prev;
	list->prev = node;
	node->prev->next = node;
}
