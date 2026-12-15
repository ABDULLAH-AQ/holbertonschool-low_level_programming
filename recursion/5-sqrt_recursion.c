#include "main.h"

/**
 * find_sqrt - tries each guess, starting from 1, until it finds the root
 * @n: the number to find the square root of
 * @guess: the number being tried
 *
 * Return: the natural square root of n, or -1 if it has none
 */
int find_sqrt(int n, int guess)
{
	if (guess > n / guess)
		return (-1);
	if (guess * guess == n)
		return (guess);
	return (find_sqrt(n, guess + 1));
}

/**
 * _sqrt_recursion - returns the natural square root of a number
 * @n: the number
 *
 * Return: the natural square root of n, or -1 if it has none
 */
int _sqrt_recursion(int n)
{
	if (n < 0)
		return (-1);
	if (n == 0)
		return (0);
	return (find_sqrt(n, 1));
}
