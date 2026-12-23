// The saved termios lives in static storage so an atexit hook and signal
// handlers can restore it without entering the refcounted Kigumi runtime.
// It is captured on the first enter and kept across cooked/raw re-entry until
// kg_term_close. One raw-mode session at a time; not thread-safe.
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

enum {
    KG_TERM_OK = 0,
    KG_TERM_STDIN_NOT_TTY = 1,
    KG_TERM_STDOUT_NOT_TTY = 2,
    KG_TERM_BUSY = 3,
    KG_TERM_GETATTR = 4,
    KG_TERM_SETATTR = 5,
    KG_TERM_NOT_APPLIED = 6,
};

static struct termios kg_saved;
static volatile sig_atomic_t kg_armed;
static int kg_have_saved;
static int kg_hooked;

static const char kg_ui_restore[] = "\x1b[?2004l\x1b[?25h\x1b[?1049l";

static const int kg_fatal[] = {
    SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGABRT, SIGBUS, SIGFPE, SIGSEGV, SIGTERM,
};

static void kg_restore(void) {
    if (kg_armed) {
        ssize_t ignored = write(STDOUT_FILENO, kg_ui_restore, sizeof kg_ui_restore - 1);
        (void)ignored;
        tcsetattr(STDIN_FILENO, TCSANOW, &kg_saved);
    }
}

void rt_sys_fault_cleanup(void) {
    kg_restore();
}

static void kg_on_fatal(int sig) {
    kg_restore();
    raise(sig);
}

// A signal the program already ignores or handles is left alone: the program
// asked for that behaviour, and a cooperative handler ends in a normal exit.
static void kg_hook(void) {
    if (kg_hooked) return;
    kg_hooked = 1;
    atexit(kg_restore);
    for (size_t i = 0; i < sizeof kg_fatal / sizeof kg_fatal[0]; i++) {
        struct sigaction cur;
        if (sigaction(kg_fatal[i], NULL, &cur) != 0 || cur.sa_handler != SIG_DFL) continue;
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = kg_on_fatal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND | SA_NODEFER;
        sigaction(kg_fatal[i], &sa, NULL);
    }
}

int kg_term_enter(void) {
    if (!isatty(STDIN_FILENO)) return KG_TERM_STDIN_NOT_TTY;
    if (!isatty(STDOUT_FILENO)) return KG_TERM_STDOUT_NOT_TTY;
    if (kg_armed) return KG_TERM_BUSY;
    if (!kg_have_saved) {
        if (tcgetattr(STDIN_FILENO, &kg_saved) != 0) return KG_TERM_GETATTR;
        kg_have_saved = 1;
    }

    struct termios raw = kg_saved;
    cfmakeraw(&raw);
    kg_hook();
    kg_armed = 1;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) {
        int e = errno;
        kg_armed = 0;
        errno = e;
        return KG_TERM_SETATTR;
    }
    // tcsetattr reports success when it applied only some of the changes.
    struct termios got;
    if (tcgetattr(STDIN_FILENO, &got) != 0 || got.c_lflag != raw.c_lflag) {
        tcsetattr(STDIN_FILENO, TCSANOW, &kg_saved);
        kg_armed = 0;
        return KG_TERM_NOT_APPLIED;
    }
    return KG_TERM_OK;
}

int kg_term_leave(void) {
    if (!kg_armed) return 0;
    int rc = tcsetattr(STDIN_FILENO, TCSANOW, &kg_saved);
    kg_armed = 0;
    return rc;
}

int kg_term_close(void) {
    int rc = kg_term_leave();
    kg_have_saved = 0;
    return rc;
}

int kg_term_winsize(int fd, void* ws) {
    return ioctl(fd, TIOCGWINSZ, ws);
}
