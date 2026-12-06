#include "lists.h"
#include <stdlib.h>

/**
 * get_dnodeint_at_index - gets the nth node of a dlistint_t list
 * @head: pointer to the head of the list
 * @index: index of the node to retrieve
 *
 * Return: address of the node at the given index, or NULL if it failed
 */
dlistint_t *get_dnodeint_at_index(dlistint_t *head, unsigned int index)
{
	unsigned int i;
	dlistint_t *current;

	if (head == NULL)
		return (NULL);

	current = head;
	for (i = 0; i < index; i++)
	{
		if (current == NULL)
			return (NULL);
		current = current->next;
	}

	return (current);
}
