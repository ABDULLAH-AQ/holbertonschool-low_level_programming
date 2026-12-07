#include "hash_tables.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/**
 * hash_table_print - prints a hash table
 * @ht: hash table to print
 */
void hash_table_print(const hash_table_t *ht)
{
	hash_node_t *current_node;
	unsigned long int i;

	if (ht == NULL)
		return;
	printf("{");
	for (i = 0; i < ht->size; i++)
	{
		current_node = ht->array[i];
		while (current_node != NULL)
		{
			printf("'%s': '%s'", current_node->key,
			       current_node->value);
			if (current_node->next != NULL)
				printf(", ");
			current_node = current_node->next;
		}
		if (i < ht->size - 1 && ht->array[i + 1] != NULL)
			printf(", ");
	}
	printf("}\n");
}
