#pragma once

#include "anvil_types.h"
#include <stdbool.h>
#include <stddef.h>

// The loader's way into a folder reader: the whole of the file `path` names in the folder, in new memory the caller
// disposes of with Allocator. It does not use the handle's buffer, so concurrent loads may share one handle.
bool anvl_folder_load(anvil_folder_reader reader, const char *path, size_t path_length, char **out_bytes,
                      size_t *out_length);
