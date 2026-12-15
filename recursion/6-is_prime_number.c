#include "main.h"

/**
 * check_prime - tries each divisor, starting from 2, to see if n has one
 * @n: the number to check
 * @divisor: the divisor being tried
 *
 * Return: 1 if no divisor is found (n is prime), 0 otherwise
 */
int check_prime(int n, int divisor)
{
	if (divisor > n / divisor)
		return (1);
	if (n % divisor == 0)
		return (0);
	return (check_prime(n, divisor + 1));
}

/**
 * is_prime_number - checks if a number is a prime number
 * @n: the number to check
 *
 * Return: 1 if n is prime, 0 otherwise
 */
int is_prime_number(int n)
{
	if (n < 2)
		return (0);
	return (check_prime(n, 2));
}
