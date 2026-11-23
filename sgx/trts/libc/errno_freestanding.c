#include "errno.h"

static int g_errno;

int *__errno_location(void) {
    return &g_errno;
}
