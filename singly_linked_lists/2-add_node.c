#include "lists.h"
#include <stdio.h>
#include <stdlib.h>

/**
 * add_node - adds a new node at the beginning of a list_t list
 * @head: double pointer to the head of the list
 * @str: string to be added (malloc'ed string)
 *
 * Return: the address of the new element, or NULL if it failed
 */
list_t *add_node(list_t **head, const char *str)
{
	list_t *new_node;
	size_t len = 0;
	const char *s = str;

	while (*s)
	{
		len++;
		s++;
	}

	new_node = malloc(sizeof(list_t));
	if (new_node == NULL)
		return (NULL);

	new_node->str = malloc((len + 1) * sizeof(char));
	if (new_node->str == NULL)
	{
		free(new_node);
		return (NULL);
	}

	for (size_t i = 0; i < len; i++)
		new_node->str[i] = str[i];
	new_node->str[len] = '\0';

	new_node->len = len;
	new_node->next = *head;
	*head = new_node;

	return (new_node);
}
