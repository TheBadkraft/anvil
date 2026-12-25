/* positions-dump.c - the positions mode of anvil-dump (FR-2612-anvl-api-005). Stub: prints the version line only. */
#include "positions-dump.h"
#include <stdio.h>

int positions_dump_run(const char *path, bool fragment) {
   (void)path, (void)fragment;
   puts("anvil-positions 1");
   return 0;
}
