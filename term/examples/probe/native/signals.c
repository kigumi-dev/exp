#include <signal.h>

void kg_term_probe_segv(void) {
    raise(SIGSEGV);
}
