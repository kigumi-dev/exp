#include "libc.h"

/* The runtime references POSIX file descriptors through its net accelerator. An enclave has no
   descriptors and never reaches that path, but the symbol still has to resolve at link time. */
int close(int fd)
{
    (void)fd;
    return -1;
}
