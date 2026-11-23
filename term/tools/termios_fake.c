#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>

int tcgetattr(int fd, struct termios* t) {
    const char* mode = getenv("KG_TCGETATTR");
    if (mode && !strcmp(mode, "fail")) {
        errno = EIO;
        return -1;
    }
    int (*real)(int, struct termios*) = dlsym(RTLD_NEXT, "tcgetattr");
    return real(fd, t);
}

int tcsetattr(int fd, int act, const struct termios* t) {
    const char* mode = getenv("KG_TCSETATTR");
    if (mode && !strcmp(mode, "eintr")) {
        errno = EINTR;
        return -1;
    }
    if (mode && !strcmp(mode, "noop")) return 0;
    int (*real)(int, int, const struct termios*) = dlsym(RTLD_NEXT, "tcsetattr");
    return real(fd, act, t);
}
