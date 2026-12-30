/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * folder_reader.c - the provided include reader, limited to one folder   *
 * (FR-2612-anvl-load-001; ANVL Language Specification 6.9)               *
 * ---------------------------------------------------------------------- *
 * A path is walked one component at a time from the resolved folder, so  *
 * it can never be above it: a symbolic link is followed where it stands  *
 * and must land inside, and `..` is the parent of where the walk really  *
 * is.                                                                    *
 * POSIX only.                                                            *
 * ********************************************************************** */

#define _GNU_SOURCE // realpath

#include "anvil_flat.h"
#include "internal/folder_reader.h"
// ----------------
#include <sigma.core/allocator.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

struct anvil_folder_reader_t {
   char *root;  // the folder, resolved
   char *bytes; // the last answer of anvil_folder_reader_read
};

anvil_folder_reader anvil_folder_reader_new(const char *folder) {
   char root[PATH_MAX];
   if (!folder || !realpath(folder, root)) {
      return NULL;
   }
   struct stat st;
   if (stat(root, &st) != 0 || !S_ISDIR(st.st_mode)) {
      return NULL;
   }
   anvil_folder_reader reader = Allocator.alloc(sizeof(struct anvil_folder_reader_t));
   char *copy = Allocator.alloc(strlen(root) + 1);
   if (!reader || !copy) {
      Allocator.dispose(reader);
      Allocator.dispose(copy);
      return NULL;
   }
   strcpy(copy, root);
   *reader = (struct anvil_folder_reader_t){.root = copy};
   return reader;
}

bool anvl_folder_load(anvil_folder_reader reader, const char *path, size_t path_length, char **out_bytes,
                      size_t *out_length) {
   // absolute, or cut short by a NUL: refused
   if (!reader || !path_length || path[0] == '/' || path_length >= PATH_MAX || memchr(path, '\0', path_length)) {
      return false;
   }
   char name[PATH_MAX], at[PATH_MAX];
   memcpy(name, path, path_length);
   name[path_length] = '\0';
   if (snprintf(at, sizeof at, "%s/%s", reader->root, name) >= (int)sizeof at) {
      return false;
   }
   struct stat st;
   int fd = open(at, O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC); // a FIFO does not block
   if (fd < 0) {
      return false;
   }
   if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
      close(fd);
      return false;
   }
   size_t size = (size_t)st.st_size, got = 0;
   char *bytes = Allocator.alloc(size + 1);
   while (bytes && got < size) {
      ssize_t n = read(fd, bytes + got, size - got);
      if (n <= 0) {
         break;
      }
      got += (size_t)n;
   }
   close(fd);
   if (!bytes || got != size) {
      Allocator.dispose(bytes);
      return false;
   }
   *out_bytes = bytes;
   *out_length = size;
   return true;
}

bool anvil_folder_reader_read(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length) {
   anvil_folder_reader reader = user;
   if (!reader || !path || !out_bytes || !out_length) {
      return false;
   }
   Allocator.dispose(reader->bytes);
   reader->bytes = NULL;
   size_t length = 0;
   if (!anvl_folder_load(reader, path, path_length, &reader->bytes, &length)) {
      return false;
   }
   *out_bytes = reader->bytes;
   *out_length = length;
   return true;
}

void anvil_folder_reader_dispose(anvil_folder_reader folder) {
   if (folder) {
      Allocator.dispose(folder->bytes);
      Allocator.dispose(folder->root);
      Allocator.dispose(folder);
   }
}

#else // no POSIX file calls: there is no folder reader

bool anvl_folder_load(anvil_folder_reader reader, const char *path, size_t path_length, char **out_bytes,
                      size_t *out_length) {
   (void)reader, (void)path, (void)path_length, (void)out_bytes, (void)out_length;
   return false;
}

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

#endif
