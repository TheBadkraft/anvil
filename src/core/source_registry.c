/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 *                                                                        *
 * This software is proprietary and confidential. Unauthorized copying,   *
 * distribution, modification, or use of this software, via any medium,   *
 * is strictly prohibited without express written permission from the     *
 * copyright holder.                                                      *
 *                                                                        *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * source_registry.c - Per-context identity -> document registry          *
 * ---------------------------------------------------------------------- *
 * Author: BadKraft                                                       *
 * Created: 2026-08-14                                                    *
 * File: src/core/source_registry.c                                       *
 * ---------------------------------------------------------------------- *
 * Description:                                                           *
 * Per-context registry mapping a document's identity (the file it was    *
 * read from, or its own address for a buffer) to the module_document.    *
 * Content is not identity (BR-2611-anvl-include-002).                    *
 * ********************************************************************** */

#include "internal/module.h"
#include "internal/source.h"
#include "internal/source_registry.h"
#include "std.h"
// ----------------
#include <sigma.core/allocator.h>
#include <sigma/map.h>

// Initial capacity of a context's source map. Must be a power-of-two (Sigma map contract).
#define SOURCE_REGISTRY_INITIAL_CAP 16

static bool registry_init(module_context ctx) {
   if (!ctx) {
      return false;
   }
   if (!ctx->sources) {
      ctx->sources = Map.new(SOURCE_REGISTRY_INITIAL_CAP);
   }
   return ctx->sources != NULL;
}

// A document is keyed by the file it was read from (its 16 bytes of (st_dev, st_ino)), or, when it has no
// file (a buffer), by its own address (8 bytes): the two key lengths can never be equal. The map keeps the
// key POINTER, not a copy, so the key lives as long as the registration does: `doc->file` for a file, and for
// a buffer the source's `owner` field, which `add` sets to the document before the key is stored and
// `remove` clears after the entry is gone. (A field of the source, not of the document: one more word in
// module_document moves it to another allocator size class, which slowed a 4 MB load by 1.24x, so the
// document stays 56 bytes.) Content is not identity: two documents with the same bytes register separately
// (BR-2611-anvl-include-002).

static module_document registry_find(module_context ctx, uint64_t dev, uint64_t ino) {
   if (!ctx || !ctx->sources || ino == 0) {
      return NULL;
   }
   const struct anvl_file_id id = {dev, ino};
   addr found = 0;
   if (Map.get(ctx->sources, (const char *)&id, sizeof(id), &found) == 0) {
      return NULL;
   }
   return (module_document)found;
}

static anvl_result registry_add(module_context ctx, module_document doc,
                                anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!ctx || !doc || !doc->source || doc->source->hash == 0) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   if (!registry_init(ctx)) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }

   module_document me = doc;
   const bool is_file = doc->file.ino != 0;
   const char *probe = is_file ? (const char *)&doc->file : (const char *)&me;
   const usize len = is_file ? sizeof(doc->file) : sizeof(me);
   if (Map.has(ctx->sources, probe, len)) {
      err_code = ANVL_ERR_SOURCE_ALREADY_LOADED; // the same file, or the same document, again
      goto error;
   }
   doc->source->owner = doc; // before the key is stored: a buffer's key is this field
   const char *key = is_file ? (const char *)&doc->file : (const char *)&doc->source->owner;
   if (Map.set(ctx->sources, key, len, (addr)doc) != 0) {
      doc->source->owner = NULL;
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }

   return ANVL_RES_OK;

error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}

static void registry_remove(module_context ctx, module_document doc) {
   if (!ctx || !ctx->sources || !doc) {
      return;
   }
   // Only the document registered under this identity is removed: a discarded duplicate (same file or same
   // bytes as a live document) must not evict that document's entry.
   module_document me = doc;
   usize len;
   const char *key = doc->file.ino != 0 ? (const char *)&doc->file : (const char *)&me;
   len = doc->file.ino != 0 ? sizeof(doc->file) : sizeof(me);
   addr found = 0;
   if (Map.get(ctx->sources, key, len, &found) == 0 || (module_document)found != doc) {
      return;
   }
   Map.remove(ctx->sources, key, len);
   if (doc->source && doc->source->owner == doc) {
      doc->source->owner = NULL;
   }
}

static usize registry_count(module_context ctx) {
   return ctx && ctx->sources ? Map.count(ctx->sources) : 0;
}

static void registry_clear(module_context ctx) {
   if (!ctx || !ctx->sources) {
      return;
   }
   // Clear owners first; the documents themselves are the context's list, not this map's.
   if (ctx->docs) {
      for (usize i = 0, n = List.size(ctx->docs); i < n; i++) {
         module_document d = NULL;
         List.get(ctx->docs, i, (object *)&d);
         if (d && d->source && d->source->owner == d) {
            d->source->owner = NULL;
         }
      }
   }
   Map.dispose(ctx->sources);
   ctx->sources = NULL;
}

// Dispose the map itself. Called from the context's own teardown, after its documents (whose
// doc_dispose already unregistered them), so it must not touch ctx->docs.
static void registry_release(module_context ctx) {
   if (ctx && ctx->sources) {
      Map.dispose(ctx->sources);
      ctx->sources = NULL;
   }
}

const anvl_source_registry_i Registry = {
   .add = registry_add,
   .remove = registry_remove,
   .find = registry_find,
   .count = registry_count,
   .clear = registry_clear,
   .init = registry_init,
   .release = registry_release,
};
