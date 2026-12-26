/* positions-dump.h - the positions mode of anvil-dump (FR-2612-anvl-api-005; conformance/FORMAT.md, "The positions
 * mode"). Built on the public flat API only. */
#pragma once
#include <stdbool.h>

// Loads `path` ("-" is stdin) as a document, or as a value fragment when `fragment`, and prints the span, position, source
// and target position of every statement, value and attribute. Returns 0, or 2 for a tool error (an unreadable fragment).
int positions_dump_run(const char *path, bool fragment);
