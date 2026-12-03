/* 0052: feckless_launcher, for the render: a launcher above, so the
 * settings draw their "TO LAUNCHER"; leaving does nothing here. */
#pragma once
#include <stdbool.h>
static inline bool feckless_launcher_present(void) { return true; }
static inline void feckless_launcher_exit(void) {}
