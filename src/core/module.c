/* *********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.               *
 *                                                                         *
 * This software is proprietary and confidential. Unauthorized copying,    *
 * distribution, modification, or use of this software, via any medium,    *
 * is strictly prohibited without express written permission from the      *
 * copyright holder.                                                       *
 *                                                                         *
 * SPDX-License-Identifier: Proprietary                                    *
 * ----------------------------------------------------------------------- *
 * module.c - Module implementation for Anvil                              *
 * ----------------------------------------------------------------------- *
 * Author: BadKraft                                                        *
 * Created: 2025-07-22                                                     *
 * File: src/core/module.c                                                 *
 * *********************************************************************** */

#include "internal/asl_parser.h"
#include "internal/constants.h"
#include "internal/files.h"
#include "internal/folder_reader.h"
#include "anvil_flat.h"
#include "internal/module.h"
#include "internal/source.h"
#include "internal/source_registry.h"
#include "types.h"
#include "constants.h"
#include "std.h"
#include <sigma/math.h>
#include <sigma/strings.h>

static ssize_t mod_size = sizeof(struct anvl_mod_t);
static ssize_t ctx_size = sizeof(struct anvl_mod_ctx_t);

/* ----------------------------------------------------------------------- *
 * Context Specification
 * ----------------------------------------------------------------------- */
static const anvl_ctx_spec ANVL_CTX_DEFAULTS = {
   .docs_cap = ANVL_CTX_DEFAULT_DOC_CAP,
   .errs_cap = ANVL_CTX_DEFAULT_ERR_CAP,
   .map_cap = ANVL_CTX_DEFAULT_MAP_CAP, // must be power-of-two for map
};
// modify base if context initialized with custom spec
static anvl_ctx_spec ANVL_CTX_BASE = ANVL_CTX_DEFAULTS; // struct copy of defaults

/* ----------------------------------------------------------------------- *
 * Internal context specification resolution functions
 * ----------------------------------------------------------------------- */
// Resolves context specification, returning the default if NULL is provided
anvl_result resolve_context_spec(context_spec *spec_ptr, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   anvl_ctx_spec candidate;
   usize normalized_map_cap = 0;
   if (out_err_code) {
      *out_err_code = err_code;
   }
   // if the spec_ptr is NULL, return an error state
   if (!spec_ptr) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   // if no spec is provided, return the default spec
   if (!*spec_ptr) {
      *spec_ptr = &ANVL_CTX_BASE;
      return ANVL_RES_OK;
   }

   /* Transactional merge target. */
   candidate = ANVL_CTX_BASE;

   if ((*spec_ptr)->docs_cap) {
      candidate.docs_cap = (*spec_ptr)->docs_cap;
   }
   if ((*spec_ptr)->errs_cap) {
      candidate.errs_cap = (*spec_ptr)->errs_cap;
   }
   if ((*spec_ptr)->map_cap) {
      candidate.map_cap = (*spec_ptr)->map_cap;
   }

   if (Math.normalize_pow_2_min_checked(candidate.map_cap, 8, &normalized_map_cap) != SC_MATH_OK) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   candidate.map_cap = normalized_map_cap;

   /* Validation gate: fail before commit. */
   if (candidate.docs_cap == 0 || candidate.errs_cap == 0 || candidate.map_cap == 0) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   ANVL_CTX_BASE = candidate; // commit
   *spec_ptr = &ANVL_CTX_BASE;
   return ANVL_RES_OK;

error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}

/* ----------------------------------------------------------------- *
 * Module Function Declarations
 * ----------------------------------------------------------------- */
void mod_ctx_dispose_arena(bump_allocator);

/* ----------------------------------------------------------------------- *
 * AnvlMod management
 * ----------------------------------------------------------------------- */
#if 1 // module management
anvl_result mod_initialize(AnvlMod *out_mod, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   AnvlMod mod = NULL;

   module_context ctx;
   // we treat a NULL ctx_spec as the user saying they do not want a copy returned
   context_spec spec = NULL;
   if (mod_new(out_mod ? &mod : NULL, out_err_code) == ANVL_RES_OK &&
       mod_ctx_initialize(spec, &ctx, out_err_code) == ANVL_RES_OK &&
       mod_attach_context(&mod, ctx) == ANVL_RES_OK) {

      mod->root = NULL;
      *out_mod = mod;
   } else {
      err_code = out_err_code ? *out_err_code : ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   if (!mod) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }

   return ANVL_RES_OK;

error: {
   mod_dispose(&mod);

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (out_mod) {
      *out_mod = mod;
   }
   return ANVL_RES_ERR;
}
}
anvl_result mod_new(AnvlMod *out_mod, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   AnvlMod mod = NULL;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!out_mod || !out_err_code) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   *out_mod = NULL;

   mod = Allocator.alloc(mod_size);
   if (!mod) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }

   memset(mod, 0, mod_size);
   mod->context = NULL;
   mod->root = NULL;

   *out_mod = mod;
   return ANVL_RES_OK;

error: {
   Allocator.dispose(mod);
   mod = NULL;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (out_mod) {
      *out_mod = mod;
   }
   return ANVL_RES_ERR;
}
}
void mod_dispose(AnvlMod *mod_ptr) {
   if (!mod_ptr || !*mod_ptr) {
      return;
   }
   AnvlMod mod = *mod_ptr;
   if (mod->context) {
      mod_ctx_dispose(mod->context);
   }

   Allocator.dispose(mod);
   *mod_ptr = NULL;
}
anvl_result mod_attach_context(AnvlMod *mod, module_context ctx) {
   module_context old_ctx = NULL;
   if (!mod || !*mod || !ctx) {
      goto error;
   }

   if ((*mod)->context == ctx) {
      return ANVL_RES_OK;
   }

   old_ctx = (*mod)->context;
   (*mod)->context = ctx;

   if (old_ctx) {
      mod_ctx_dispose(old_ctx);
   }

   return ANVL_RES_OK;

error:
   return ANVL_RES_ERR;
}
#endif

/* ----------------------------------------------------------------------- *
 * Context management
 * ----------------------------------------------------------------------- */
#if 1 // module_context management
// if context_spec is NULL, use default values
anvl_result mod_ctx_initialize(context_spec ctx_spec, module_context *out_ctx,
                               anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   module_context ctx = NULL;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!out_ctx || !out_err_code) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   *out_ctx = NULL;

   if (ANVL_RES_OK != resolve_context_spec(&ctx_spec, &err_code) || !ctx_spec) {
      goto error;
   }

   ctx = Allocator.alloc(ctx_size);
   if (!ctx) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }
   memset(ctx, 0, ctx_size);

   ctx->docs = List.new(ctx_spec->docs_cap, sizeof(module_document));
   ctx->errors = List.new(ctx_spec->errs_cap, sizeof(anvl_error));
   ctx->statements = List.new(ANVL_CTX_DEFAULT_NODE_CAP, sizeof(anvl_statement));
   ctx->values = List.new(ANVL_CTX_DEFAULT_NODE_CAP, sizeof(anvl_value));
   if (!ctx->docs || !ctx->errors || !ctx->statements || !ctx->values || !Registry.init(ctx)) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }
   *out_ctx = ctx;
   *out_err_code = err_code;
   return ANVL_RES_OK;

error: {
   if (ctx) {
      List.dispose(ctx->docs);
      List.dispose(ctx->errors);
      List.dispose(ctx->statements);
      List.dispose(ctx->values);
      Registry.release(ctx);
      ctx->docs = NULL;
      ctx->errors = NULL;
      ctx->statements = NULL;
      ctx->values = NULL;
      Allocator.dispose(ctx);
   }
   ctx = NULL;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (out_ctx) {
      *out_ctx = ctx;
   }
   return ANVL_RES_ERR;
}
}
void mod_ctx_dispose(module_context ctx) {
   if (!ctx) {
      return;
   }
   mod_ctx_clear_docs(ctx->docs);
   Registry.release(ctx); // after the documents: doc_dispose unregisters from it
   mod_ctx_clear_errs(ctx->errors);
   ctx->docs = NULL;
   ctx->errors = NULL;

   // statements/values are non-owning indexes into the arena (see
   // notes/document-body-parse.md "Arena node iteration") — the arena release
   // below frees the pointed-to nodes themselves. But a value's own
   // collection/object list (.collection.items for ARRAY/TUPLE,
   // .object.statements for OBJECT) is a separate list, heap-allocated via
   // List.new — not part of the arena, so the arena release doesn't touch it,
   // and nothing else walks the value tree to free it. No tree recursion
   // needed to reach every one, though: source_new_node already registers
   // every value node — at any nesting depth — in this same flat ctx->values
   // index, so one pass over it here reaches them all.
   usize value_count = List.size(ctx->values);
   for (usize i = 0; i < value_count; i++) {
      anvl_value val = NULL;
      List.get(ctx->values, i, (object *)&val);
      if (!val) {
         continue;
      }
      if (val->type == ANVL_VALUE_ARRAY || val->type == ANVL_VALUE_TUPLE) {
         List.dispose(val->collection.items);
      } else if (val->type == ANVL_VALUE_OBJECT) {
         List.dispose(val->object.statements);
#if WITH_ASL
      } else if (val->type == ANVL_VALUE_FUNCTION) {
         // Same reasoning as .attributes elsewhere in this pass: each anvl_asl_param is its
         // own individual heap allocation (not arena-owned), so each needs disposing before
         // the list container itself. This whole branch is WITH_ASL-only: anvl_asl_param
         // isn't even declared otherwise (include/internal/asl_parser.h), consistent with
         // nothing ever producing an ANVL_VALUE_FUNCTION value in that build either. Each
         // param's own default_value (if any) is NOT disposed here -- it's an arena-owned
         // anvl_value, already reachable through this same pass as an ordinary ctx->values
         // entry (or, on a mid-parse failure, released by the arena itself), not a second,
         // separately-owned allocation.
         usize param_count = List.size(val->function.params);
         for (usize j = 0; j < param_count; j++) {
            anvl_asl_param param = NULL;
            List.get(val->function.params, j, (object *)&param);
            Allocator.dispose(param);
         }
         List.dispose(val->function.params);
#endif
      }
   }

   // Same reasoning as the value-tree pass above, for a statement's own .attributes: each
   // anvl_attribute is its own individual heap allocation (not arena-owned, not just a list
   // container to release), so it needs disposing per-element, not just List.dispose on the
   // container. ctx->statements already indexes every statement node flatly, same as values.
   usize stmt_count = List.size(ctx->statements);
   for (usize i = 0; i < stmt_count; i++) {
      anvl_statement stmt = NULL;
      List.get(ctx->statements, i, (object *)&stmt);
      if (!stmt) {
         continue;
      }
      if (stmt->attributes) {
         usize attr_count = List.size(stmt->attributes);
         for (usize j = 0; j < attr_count; j++) {
            anvl_attribute attr = NULL;
            List.get(stmt->attributes, j, (object *)&attr);
            Allocator.dispose(attr);
         }
         List.dispose(stmt->attributes);
      }
      // OBJECT_BLOCK's own body — a nested statement list reached directly, not through a
      // value. Its member statements are already indexed flatly in ctx->statements (any
      // nesting depth), same as array/object values' items are in ctx->values, so this is
      // just releasing the list container, not walking into it again.
      //
      // OBJECT_BLOCK also synthesizes its own OBJECT-kind .value aliasing this same .body
      // list (parser.c, so anvil_statement_get_value works uniformly for both statement
      // forms — see notes/public-api.md), and the value-tree pass above already disposes
      // that same list via .value->object.statements — disposing it again here would
      // double-free. Skip whenever .value was synthesized (the normal case); the direct
      // dispose below is now only a defensive fallback for an OBJECT_BLOCK statement that
      // somehow never got its value synthesized.
      if (stmt->body && !(stmt->kind == ANVL_STMT_OBJECT_BLOCK && stmt->value)) {
         List.dispose(stmt->body);
      }
   }

   List.dispose(ctx->statements);
   List.dispose(ctx->values);
   ctx->statements = NULL;
   ctx->values = NULL;

   // identifiers' keys borrow statement-name slices (arena-owned) and its values are
   // anvl_statement pointers (also arena-owned) — Map.dispose only releases the map's own
   // bucket storage, nothing it points to, matching statements/values' non-owning relationship
   // to the arena above.
   if (ctx->identifiers) {
      Map.dispose(ctx->identifiers);
      ctx->identifiers = NULL;
   }

   mod_ctx_dispose_arena(ctx->arena);

   Allocator.dispose(ctx);
}
/*
 * Register a document with the context (and its per-context source map). The document's
 * source must be loaded and have a non-zero hash. If a document is already registered
 * for the same file (or this very document), the call fails with ANVL_ERR_SOURCE_ALREADY_LOADED;
 * a different document with the same bytes registers fine.
 * If a filepath is provided, it is copied into the document's filepath field.
 * The document is appended to the context's docs list.
 * Returns ANVL_RES_OK on success, or ANVL_RES_ERR on failure.
 */
anvl_result mod_ctx_register_doc(module_context ctx, module_document doc, const char *filepath,
                                 anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!ctx || !doc || !doc->source) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   if (Source.hash(doc->source) == 0) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   doc->context = ctx;
   if (filepath) {
      if (doc->filepath) {
         String.dispose(doc->filepath);
      }
      doc->filepath = String.copy((string)filepath);
      if (!doc->filepath) {
         // String.copy gives nothing for an empty string too: that is a bad path, not a failed allocation
         err_code = *filepath ? ANVL_ERR_MEMORY_ALLOC_FAILED : ANVL_ERR_INVALID_ARGUMENT;
         goto error;
      }
   }

   if (Registry.add(ctx, doc, &err_code) != ANVL_RES_OK) {
      goto error;
   }

   List.append(ctx->docs, (object)doc);

   return ANVL_RES_OK;

error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}
/*
 * Set the parser for the context.
 */
void mod_ctx_set_parser(module_context ctx, anvl_parser parser) {
   // make sure we have a valid context and document
   if (!ctx || !parser) {
      return;
   }
   ctx->parser = parser;
}
/*
 * Get arena-backed bump allocator for the context. Sets out_err_code to ANVL_ERR_INVALID_ARGUMENT
 * if ctx is NULL, or ANVL_ERR_MEMORY_ALLOC_FAILED if the arena is not initialized. If allocation
 * fails, the context's arena is NULL.
 */
anvl_result mod_ctx_create_arena(module_context ctx, usize size, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!ctx || size == 0) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   ctx->arena = NULL;

   // get arena memory allocation
   bump_allocator arena = Allocator.create_bump(size);
   if (!arena) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }
   ctx->arena = arena;

   return ANVL_RES_OK;

error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}
/*
 * Calculate a size hint for the context's arena based on the summed length of all source files. The
 * size hint is the greater of the summed source length multiplied by ANVL_ARENA_SIZE_MULTIPLIER or
 * ANVL_ARENA_MIN_SIZE. This function does not allocate memory; it only computes a size value. The
 * caller is responsible for creating the arena with the returned size hint using
 * mod_ctx_create_arena(). Returns the calculated size hint.
 */
usize mod_ctx_arena_size_hint(usize summed_source_length) {
   // calculate arena size hint
   usize hint = summed_source_length * ANVL_ARENA_SIZE_MULTIPLIER;
   // ensure hint is at least the minimum size
   return hint > ANVL_ARENA_MIN_SIZE ? hint : ANVL_ARENA_MIN_SIZE;
}
/*
 * Dispose context's arena.
 */
void mod_ctx_dispose_arena(bump_allocator arena) {
   if (!arena) {
      return;
   }
   Allocator.release((sc_ctrl_base_s *)arena);
}
/* ----------------------------------------------------------------------- *
 * Include graph expansion
 * ----------------------------------------------------------------------- */
#define INCLUDE_PATH_MAX 1024

// The file identity (st_dev, st_ino) of a document still being loaded, chained through the recursion
// on the C stack (BR-2611-anvl-include-001). ino 0 = no file (a buffer): no identity.
// A load's include reader and what it has given, for the include pass only (on the stack of mod_load_includes_through).
typedef struct include_reading {
   anvil_include_reader reader; // when set, the only way an include is reached (spec 6.9)
   void *user;
   map docs;  // normalised reader path -> document: a path is its identity
   list keys; // the keys of docs, which the map does not copy
} include_reading;

typedef struct include_file_frame {
   uint64_t dev, ino;
   const struct include_file_frame *up;
   include_reading *reading; // NULL for the file system
} include_file_frame;

static anvl_result include_load_dependencies(module_context ctx, module_document doc,
                                             const char *identity, uint64_t dev, uint64_t ino,
                                             const include_file_frame *up, include_reading *reading, list stack,
                                             usize *out_size, anvl_err_code *out_err_code);

static void include_resolve_dir(const char *path, char *out_dir, usize out_size) {
   if (!path || out_size == 0) {
      if (out_size > 0) {
         out_dir[0] = '\0';
      }
      return;
   }

   const char *last_slash = strrchr(path, '/');
   if (!last_slash) {
      if (out_size > 0) {
         out_dir[0] = '.';
         out_dir[1] = '\0';
      }
      return;
   }

   usize len = (usize)(last_slash - path);
   if (len >= out_size) {
      len = out_size - 1;
   }
   memcpy(out_dir, path, len);
   out_dir[len] = '\0';
}

// Lexically normalises a path into `out` (`out_size` bytes): "." components and repeated slashes
// vanish, "name/.." cancels, a leading ".." is kept for a relative path and dropped for an absolute
// one. "a.anvl", "./a.anvl", "d/../a.anvl" and ".//a.anvl" all become "a.anvl". It is textual
// (symbolic links are not followed), which is what document identity for include-cycle detection
// needs: the same file reached by another spelling is the same document. Never longer than the input.
// Returns the normal form: a pointer into `path` itself when only a leading "./" had to go (the
// common composed spelling, no copy), otherwise `out`, which then holds it (`out_size` bytes, at
// least strlen(path) + 1 for the result never to be cut short).
static const char *include_normalize_path(const char *path, char *out, usize out_size) {
   if (out_size == 0) {
      return path;
   }
   // Fast path for the common composed spelling "./name/sub/file": drop leading "./", and when what
   // is left has no "." or empty component it is already in normal form and is returned as it is.
   if (path) {
      const char *p = path;
      while (p[0] == '.' && p[1] == '/') {
         p += 2;
         while (*p == '/') {
            p++;
         }
      }
      if (*p && *p != '.' && *p != '/') {
         const char *slash = strchr(p, '/');
         while (slash) {
            // a separator followed by another separator, a "." or the end is not in normal form
            if (slash[1] == '/' || slash[1] == '.' || slash[1] == '\0') {
               break;
            }
            slash = strchr(slash + 1, '/');
         }
         if (!slash) {
            return p;
         }
      }
   }
   usize n = path ? strlen(path) : 0;
   bool absolute = n > 0 && path[0] == '/';
   usize w = 0;
   usize floor = 0; // output length that ".." may not pop below (after leading ".." components)
   if (absolute && w + 1 < out_size) {
      out[w++] = '/';
      floor = 1;
   }
   usize i = absolute ? 1 : 0;
   while (i < n) {
      usize start = i;
      while (i < n && path[i] != '/') {
         i++;
      }
      usize len = i - start;
      if (i < n) {
         i++; // the slash
      }
      if (len == 0 || (len == 1 && path[start] == '.')) {
         continue;
      }
      if (len == 2 && path[start] == '.' && path[start + 1] == '.') {
         if (w > floor) {
            // pop the last component, unless it is itself a kept ".."
            usize e = w;
            while (e > floor && out[e - 1] == '/') {
               e--;
            }
            usize b = e;
            while (b > floor && out[b - 1] != '/') {
               b--;
            }
            if (!(e - b == 2 && out[b] == '.' && out[b + 1] == '.')) {
               w = b;
               continue;
            }
         } else if (absolute) {
            continue; // the parent of the root is the root
         }
      }
      if (w > 0 && out[w - 1] != '/' && w + 1 < out_size) {
         out[w++] = '/';
      }
      if (w + len >= out_size) {
         len = out_size - 1 - w;
      }
      memcpy(out + w, path + start, len);
      w += len;
      if (len == 2 && path[start] == '.' && path[start + 1] == '.') {
         floor = w; // a kept leading ".." cannot be popped
      }
   }
   while (w > floor && out[w - 1] == '/') {
      w--;
   }
   if (w == 0) {
      out[w++] = '.';
   }
   out[w] = '\0';
   return out;
}

// The recursion stack holds the normalised path of every document still being loaded.
static bool include_path_on_stack(list stack, const char *normalized) {
   if (!stack || !normalized) {
      return false;
   }

   for (usize i = 0; i < List.size(stack); i++) {
      const char *entry = NULL;
      List.get(stack, i, (object *)&entry);
      if (entry && strcmp(entry, normalized) == 0) {
         return true;
      }
   }
   return false;
}

// Whether the file with identity (dev, ino) is the file of a document still being loaded: the same
// (st_dev, st_ino), taken from the descriptor each file was read through, so no path is walked. It
// catches the spellings the lexical test cannot equate (absolute, "../" past the root's own name,
// symbolic links, hard links). Two distinct files with equal bytes are distinct here. A document
// with no file (a buffer) has ino 0, no identity, and is never matched.
static bool include_file_on_stack(const include_file_frame *top, uint64_t dev, uint64_t ino) {
   for (; top && ino != 0; top = top->up) {
      if (top->ino == ino && top->dev == dev) {
         return true;
      }
   }
   return false;
}

// The 1-based line and column of the `include` keyword of `inc` in `parent`'s source, counted in
// bytes (a line break is `\n` alone): where an include error is reported (BR-2611-anvl-errors-001).
static void include_error_position(module_document parent, anvl_include inc, usize *line,
                                   usize *col) {
   *line = 1;
   *col = 1;
   const char *data = parent && parent->source ? Source.data(parent->source) : NULL;
   if (!data || !inc || !inc->decl.start || inc->decl.start < data) {
      return;
   }
   for (const char *p = data; p < inc->decl.start; p++) {
      if (*p == '\n') {
         (*line)++;
         *col = 1;
      } else {
         (*col)++;
      }
   }
}

// The child's source from the load's reader. A file the reader does not give is a file that is not found.
static anvl_result include_read_child(const include_reading *reading, module_document child, const char *path,
                                      anvl_err_code *out_err_code) {
   const char *bytes = NULL;
   char *owned = NULL; // the folder reader's file, taken without its handle's buffer: loads may share the handle
   size_t length = 0;
   struct anvl_file_id file = {0, 0}; // only the folder reader names the file; a caller's reader is known by its paths
   bool found;
   if (reading->reader == anvil_folder_reader_read) {
      found = anvl_folder_load(reading->user, path, strlen(path), &owned, &length, &file);
      bytes = owned;
   } else {
      found = reading->reader(reading->user, path, strlen(path), &bytes, &length);
   }
   if (!found || (!bytes && length)) { // no bytes for a length is no answer
      *out_err_code = ANVL_ERR_IO_FILE_NOT_FOUND;
      return ANVL_RES_ERR;
   }
   anvl_result res = doc_load_source(child, ANVL_SOURCE_FROM_BUFFER, bytes ? bytes : "", length, out_err_code);
   // the file alone decides its dialect (spec 6.6): its shebang, otherwise its extension
   if (res == ANVL_RES_OK && !child->source->has_shebang) {
      child->source->dialect = Files.dialect_hint(path);
   }
   child->file = file;
   Allocator.dispose(owned);
   return res;
}

// With a reader a file is its path: the document already loaded for this normalised path, or NULL.
static module_document include_reader_find(const include_reading *reading, const char *identity) {
   addr found = 0;
   return reading->docs && Map.get(reading->docs, identity, strlen(identity), &found) ? (module_document)found : NULL;
}

static bool include_reader_keep(include_reading *reading, const char *identity, module_document doc) {
   if (!reading->docs) {
      reading->docs = Map.new(16);
      reading->keys = List.new(8, sizeof(char *));
   }
   usize length = strlen(identity);
   char *key = reading->docs && reading->keys ? Allocator.alloc(length + 1) : NULL;
   if (!key) {
      return false;
   }
   memcpy(key, identity, length + 1);
   List.append(reading->keys, (object)key);
   return Map.set(reading->docs, key, length, (addr)doc) == 0;
}

static void include_reader_forget(include_reading *reading) {
   if (reading->docs) {
      Map.dispose(reading->docs);
      reading->docs = NULL;
   }
   if (reading->keys) {
      for (usize i = 0; i < List.size(reading->keys); i++) {
         char *key = NULL;
         List.get(reading->keys, i, (object *)&key);
         Allocator.dispose(key);
      }
      List.dispose(reading->keys);
      reading->keys = NULL;
   }
}

static anvl_result include_load_child(module_context ctx, module_document parent,
                                      anvl_include inc, const include_file_frame *files, list stack,
                                      usize *out_size,
                                      anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   include_reading *reading = files->reading;
   const char *child_path = NULL; // set when the failure is in the child document's own content
   usize path_len = Source.slice_length(inc->path);
   if (path_len < 2) {
      err_code = ANVL_ERR_INCLUDE_FILE_NOT_FOUND;
      goto error;
   }

   // Strip surrounding quotes from the path slice.
   path_len -= 2;
   if (path_len >= INCLUDE_PATH_MAX) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   char include_name[INCLUDE_PATH_MAX];
   memcpy(include_name, inc->path.start + 1, path_len);
   include_name[path_len] = '\0';
   // A NUL would cut the path a reader is given, and so the identity of the document: no such file.
   // An empty path is no file (spec 6.2): a reader is not asked for that either.
   if (reading && (path_len == 0 || memchr(include_name, '\0', path_len))) {
      err_code = ANVL_ERR_INCLUDE_FILE_NOT_FOUND;
      goto error;
   }

   // Resolve relative to the parent document's directory. A reader is given paths relative to the root (spec 6.9),
   // so with one a declaration in the root (the frame with none above it) is used as written.
   char resolved[INCLUDE_PATH_MAX];
   if (include_name[0] == '/' || (reading && !files->up)) {
      if (strlen(include_name) >= INCLUDE_PATH_MAX) {
         err_code = ANVL_ERR_INVALID_ARGUMENT;
         goto error;
      }
      strcpy(resolved, include_name);
   } else {
      char parent_dir[INCLUDE_PATH_MAX];
      include_resolve_dir(parent->filepath, parent_dir, sizeof(parent_dir));

      int written = snprintf(resolved, sizeof(resolved), "%s/%s", parent_dir[0] ? parent_dir : ".",
                             include_name);
      if (written < 0 || (usize)written >= sizeof(resolved)) {
         err_code = ANVL_ERR_INVALID_ARGUMENT;
         goto error;
      }
   }

   // Cycle detection: the resolved path must not already be on the recursion stack.
   // The include name is dead once `resolved` is composed, so its buffer holds the identity (the
   // normalised path) without growing this recursive function's stack frame.
   const char *resolved_id = include_normalize_path(resolved, include_name, sizeof(include_name));
   if (include_path_on_stack(stack, resolved_id)) {
      err_code = ANVL_ERR_INCLUDE_CYCLIC;
      goto error;
   }

   // Attempt to load the child source. If the file is missing or unreadable, report it.
   module_document child = NULL;
   if (ANVL_RES_OK != doc_initialize(&child, &err_code) || !child) {
      goto error;
   }

   anvl_result res = reading ? include_read_child(reading, child, resolved, &err_code)
                                 : doc_load_source(child, ANVL_SOURCE_FROM_FILE, resolved, 0, &err_code);
   if (res != ANVL_RES_OK) {
      if (err_code == ANVL_ERR_IO_FILE_NOT_FOUND || err_code == ANVL_ERR_IO_FILE_READ ||
          err_code == ANVL_ERR_IO_INVALID_PATH) {
         err_code = ANVL_ERR_INCLUDE_FILE_NOT_FOUND;
      } else {
         child_path = resolved; // e.g. an invalid shebang: the child's own line 1, column 1
      }
      goto error_child;
   }

   // The file just read is a document still being loaded: a cycle, whatever path led to it.
   uint64_t child_dev = child->file.dev; // the file doc_load_source just read
   uint64_t child_ino = child->file.ino;
   if (include_file_on_stack(files, child_dev, child_ino)) {
      err_code = ANVL_ERR_INCLUDE_CYCLIC;
      goto error_child;
   }

   // A document already registered for this very file is a diamond: reuse it and discard the freshly
   // loaded duplicate. Identity is the file, never the bytes: another file with the same bytes is its
   // own document, and its relative includes resolve from its own directory (BR-2611-anvl-include-002).
   module_document existing = reading && !child_ino ? include_reader_find(reading, resolved_id)
                                                        : Registry.find(ctx, child_dev, child_ino);
   if (existing) {
      inc->resolved = existing;
      doc_dispose(child);
      return ANVL_RES_OK;
   }
   res = mod_ctx_register_doc(ctx, child, resolved, &err_code);
   if (res != ANVL_RES_OK) {
      goto error_child;
   }

   if (reading && !child_ino && !include_reader_keep(reading, resolved_id, child)) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }

   // New document registered — count its source toward the module's body-parse
   // arena size hint before recursing into its own includes.
   if (out_size) {
      *out_size += Source.length(child->source);
   }

   // Scan its header and recurse into its includes.
   res = doc_scan_header(child, &err_code);
   if (res != ANVL_RES_OK) {
      goto error;
   }

   inc->resolved = child;

   res = include_load_dependencies(ctx, child, resolved_id, child_dev, child_ino, files, reading, stack, out_size,
                                  &err_code);
   if (res != ANVL_RES_OK) {
      goto error;
   }

   return ANVL_RES_OK;

error_child:
   doc_dispose(child);
error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (err_code != ANVL_ERR_NONE && !doc_has_errors(parent)) {
      if (child_path) {
         doc_set_error(parent, err_code, 1, 1, child_path);
      } else {
         usize line = 1, col = 1;
         include_error_position(parent, inc, &line, &col);
         doc_set_error(parent, err_code, line, col, parent->filepath);
      }
   }
   return ANVL_RES_ERR;
}

// `identity` is the normalised path of `doc`, owned by the caller for the duration of the call.
static anvl_result include_load_dependencies(module_context ctx, module_document doc,
                                             const char *identity, uint64_t dev, uint64_t ino,
                                             const include_file_frame *up, include_reading *reading, list stack,
                                             usize *out_size, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   if (!doc || !doc->filepath) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   // Push this document's normalised path onto the recursion stack for cycle detection.
   List.append(stack, (object)identity);
   const include_file_frame frame = {dev, ino, up, reading};

   for (usize i = 0; i < List.size(doc->header->includes); i++) {
      anvl_include inc = NULL;
      List.get(doc->header->includes, i, (object *)&inc);
      if (!inc) {
         continue;
      }

      if (ANVL_RES_OK != include_load_child(ctx, doc, inc, &frame, stack, out_size, &err_code)) {
         goto error_pop;
      }
   }

   List.remove(stack, List.size(stack) - 1);
   return ANVL_RES_OK;

error_pop:
   List.remove(stack, List.size(stack) - 1);
error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}

anvl_result mod_load_includes(module_context ctx, module_document root, usize *out_body_size_hint,
                              anvl_err_code *out_err_code) {
   return mod_load_includes_through(ctx, root, NULL, NULL, out_body_size_hint, out_err_code);
}

anvl_result mod_load_includes_through(module_context ctx, module_document root, anvil_include_reader reader,
                                      void *reader_user, usize *out_body_size_hint, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!ctx || !root) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   // Root counts toward the arena size hint too — it never passes through
   // include_load_child, so it isn't picked up by the recursion below.
   usize total = Source.length(root->source);

   list stack = List.new(8, sizeof(const char *));
   if (!stack) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }

   // The root's file identity is the one its load recorded in the document (ino 0 for a buffer).
   uint64_t root_dev = root->file.dev, root_ino = root->file.ino;
   char root_buf[INCLUDE_PATH_MAX];
   // A reader is never given the root's path, so no path it is asked for names the root ("" is no normalised path).
   include_reading reading = {.reader = reader, .user = reader_user};
   const char *root_id = reader ? "" : include_normalize_path(root->filepath, root_buf, sizeof(root_buf));
   anvl_result res = include_load_dependencies(ctx, root, root_id, root_dev, root_ino, NULL, reader ? &reading : NULL,
                                               stack, &total, &err_code);

   List.dispose(stack);
   include_reader_forget(&reading);

   if (out_body_size_hint) {
      *out_body_size_hint = total;
   }
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return res;

error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}
void mod_ctx_clear_docs(list docs) {
   // iterate through the list and dispose of each module_document
   for (usize i = 0; i < List.size(docs); i++) {
      module_document doc = NULL;
      List.get(docs, i, (object *)&doc);
      if (doc) {
         doc_dispose(doc);
      }
   }
   List.dispose(docs);
}
void mod_ctx_clear_errs(list errors) {
   for (usize i = 0; i < List.size(errors); i++) {
      anvl_error err = NULL;
      List.get(errors, i, (object *)&err);
      anvl_error_dispose(err);
   }
   List.dispose(errors);
}

#endif