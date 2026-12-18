#include <tee_internal_api.h>
#include <stdint.h>

double trunc(double x);
int64_t rt_sys_seed(void);

double trunc(double x)
{
	__asm__("frintz %d0, %d1" : "=w" (x) : "w" (x));
	return x;
}

int64_t rt_sys_seed(void)
{
	uint64_t seed;

	TEE_GenerateRandom(&seed, sizeof(seed));
	return (int64_t)seed;
}
