#ifndef GBACAM_PROBE_H
#define GBACAM_PROBE_H

#include <stddef.h>

// Fills out with one line per probe (executable memory, CPU count, loop rate).
void probe_run(char *out, size_t n);

#endif
