/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * folder_reader.c - the provided include reader, limited to one folder   *
 * (FR-2612-anvl-load-001; ANVL Language Specification 6.9)               *
 * ********************************************************************** */

#include "anvil_flat.h"

anvil_folder_reader anvil_folder_reader_new(const char *folder) {
   (void)folder;
   return NULL;
}

bool anvil_folder_reader_read(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length) {
   (void)user, (void)path, (void)path_length, (void)out_bytes, (void)out_length;
   return false;
}

void anvil_folder_reader_dispose(anvil_folder_reader folder) {
   (void)folder;
}
