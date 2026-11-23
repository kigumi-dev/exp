#ifndef SGX_LIBC_ERRNO_H
#define SGX_LIBC_ERRNO_H

#define EINVAL 22
#define ERANGE 34

int *__errno_location(void);
#define errno (*__errno_location())

#endif
