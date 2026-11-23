#include "libc.h"

extern void rt_sys_exit(int code);

_Noreturn void abort(void) {
    rt_sys_exit(134);
    for (;;) {}
}
