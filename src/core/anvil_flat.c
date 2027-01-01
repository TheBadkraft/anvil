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
 * anvil_flat.c - Public ABI implementation: flat exported functions      *
 * ---------------------------------------------------------------------- *
 * Description:                                                          *
 * anvil_load runs the whole internal pipeline (header scan, include     *
 * loading, arena creation, body parse of every document in the include   *
 * graph, resolution) and records which *phase* first failed, if any, on  *
 * the returned handle — not a translated internal anvl_err_code, so      *
 * internal error-code churn never becomes a public ABI change. See      *
 * notes/public-api.md.                                                  *
 * ********************************************************************** */

#include "anvil.h"
#include "anvil_flat.h"
#include "internal/fast_decimal.h"
#include "internal/flat_internal.h"
#include "internal/members.h"
#include "internal/module.h"
#include "internal/parser.h"
#include "internal/source.h"
// ----------------
#include <sigma.core/allocator.h>
#include <sigma/farray.h>
#include <sigma/list.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sigma/map.h>
#include <sigma/query.h>
#include <stddef.h>
#include <string.h>
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#if defined(__has_include)
#if __has_include(<sys/random.h>)
#include <sys/random.h>
#define ANVL_HAVE_GETRANDOM 1
#endif
#endif

struct anvil_document_t {
   module_context ctx;
   module_document root; // NULL once disposed, or if never successfully registered
   anvil_err_code error; // ANVIL_OK if the whole pipeline succeeded
   anvl_value fragment_value; // set only by anvil_parse_value_fragment; NULL otherwise
   anvil_error error_detail; // NULL until a phase fails; see make_error_detail
   bool owns_ctx; // true for every anvil_load*/parse_value_fragment handle (anvil_dispose tears
                  // down ctx); false for a handle synthesized by anvil_document_iterator_next —
                  // that handle shares its owning document's ctx, so anvil_dispose on it must
                  // only free the small handle itself, never the shared context.
};

struct anvil_error_t {
   anvil_err_code category;
   anvl_err_code code; // the specific reason (stable public ABI); ANVL_ERR_NONE when none was recorded
   const char *message; // static message text; NULL if nothing was recorded internally
   usize line;
   usize column;
   const char *source; // the document the error is in ("" for the root); points into this allocation
};

// Builds the diagnostic-detail object for a just-failed pipeline phase. Reads the single
// recorded internal error (anvl_error_set is first-error-wins, so there is never more than one)
// for its specific message/line/column, if the phase ever reached internal recording at all (an
// I/O failure, for instance, never does — doc_load_source's own failure has no source position
// to record). Always allocates, even when nothing internal was recorded, so every failure
// category consistently has a detail object to query (message/line/column simply read as
// empty/0 in that case) rather than some categories having one and others not.
static anvil_error make_error_detail(module_context ctx, anvil_err_code category,
                                     const char *root_path) {
   // The recorded error's file is the path of the document it occurred in; the root document's own
   // path is reported as "" (FR-2611-anvl-errors-001). The text lives in the same allocation.
   const char *file = "";
   if (ctx && ctx->errors && List.size(ctx->errors) > 0) {
      anvl_error recorded = anvl_error_get(ctx->errors, 0);
      if (recorded && recorded->file && !(root_path && strcmp(recorded->file, root_path) == 0)) {
         file = recorded->file;
      }
   }
   size_t file_len = strlen(file);
   struct anvil_error_t *detail = Allocator.alloc(sizeof(struct anvil_error_t) + file_len + 1);
   if (!detail) {
      return NULL;
   }
   char *text = (char *)(detail + 1);
   memcpy(text, file, file_len + 1);
   detail->source = text;
   detail->category = category;
   detail->code = ANVL_ERR_NONE;
   detail->message = NULL;
   detail->line = 0;
   detail->column = 0;

   if (ctx && ctx->errors && List.size(ctx->errors) > 0) {
      anvl_error recorded = anvl_error_get(ctx->errors, 0);
      if (recorded) {
         detail->code = recorded->code;
         detail->message = recorded->message;
         detail->line = recorded->line;
         detail->column = recorded->column;
      }
   }
   return (anvil_error)detail;
}

// Shared by anvil_load/anvil_load_buffer - identical pipeline regardless of where the root
// document's source comes from. `register_label` is the symbolic name registered for the root
// document (the real filepath for a file load; a fixed placeholder for a buffer load, which
// has no real path of its own).
static anvil_document load_common(anvl_source_origin origin, const char *source, size_t length,
                                  const char *register_label, const anvil_load_options *opts) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   module_context ctx = NULL;
   if (ANVL_RES_OK != mod_ctx_initialize(NULL, &ctx, &err_code) || !ctx) {
      return NULL; // truly foundational failure - nothing to hand back
   }
   // An options struct from an older caller ends before the member: it reads as its default, no limit.
   ctx->max_expanded = opts && opts->size >= offsetof(anvil_load_options, max_expanded_nodes) + sizeof opts->max_expanded_nodes
                          ? opts->max_expanded_nodes
                          : 0;
   // Text from memory refuses includes unless the caller asks to follow them; a load by path follows them (spec 6.8).
   // A value the enum does not name refuses.
   anvil_include_mode includes = opts && opts->size >= offsetof(anvil_load_options, includes) + sizeof opts->includes
                                     ? opts->includes
                                     : ANVIL_INCLUDES_DEFAULT;
   ctx->refuse_includes = includes == ANVIL_INCLUDES_DEFAULT ? origin == ANVL_SOURCE_FROM_BUFFER
                                                             : includes != ANVIL_INCLUDES_FOLLOW;
   anvil_include_reader reader = NULL;
   void *reader_user = NULL;
   if (opts && opts->size >= offsetof(anvil_load_options, reader_user) + sizeof opts->reader_user) {
      reader = opts->reader;
      reader_user = opts->reader_user;
   }

   module_document doc = NULL;
   if (ANVL_RES_OK != doc_initialize(&doc, &err_code) || !doc) {
      mod_ctx_dispose(ctx);
      return NULL;
   }

   struct anvil_document_t *handle = Allocator.alloc(sizeof(struct anvil_document_t));
   if (!handle) {
      doc_dispose(doc);
      mod_ctx_dispose(ctx);
      return NULL;
   }
   handle->ctx = ctx;
   handle->root = doc;
   handle->error = ANVIL_OK;
   handle->fragment_value = NULL; // load_common's documents are never fragments
   handle->error_detail = NULL;
   handle->owns_ctx = true;

   if (ANVL_RES_OK != doc_load_source(doc, origin, source, length, &err_code)) {
      // Never registered with ctx - mod_ctx_dispose won't reach it, so dispose it directly
      // here to avoid a leak, and clear the handle's reference to it.
      // Record why (file not found, unreadable, invalid path, ...), so the detail carries the
      // specific code's message instead of reading as an empty Io error (BR-2610-anvl-io-001).
      anvl_error_set(ctx->errors, err_code, 0, 0, NULL, NULL);
      doc_dispose(doc);
      handle->root = NULL;
      handle->error = ANVIL_ERR_IO;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_IO, register_label);
      return handle;
   }

   if (ANVL_RES_OK != mod_ctx_register_doc(ctx, doc, register_label, &err_code)) {
      // Record why, so the detail carries a real message (ANVL_ERR_SOURCE_ALREADY_LOADED for text
      // identical to a live document) instead of reading as an empty Io error.
      anvl_error_set(ctx->errors, err_code, 0, 0, NULL, NULL);
      doc_dispose(doc);
      handle->root = NULL;
      handle->error = ANVIL_ERR_IO;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_IO, register_label);
      return handle;
   }

   if (ANVL_RES_OK != doc_scan_header(doc, &err_code)) {
      handle->error = ANVIL_ERR_HEADER;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_HEADER, register_label);
      return handle;
   }

   usize size_hint = 0;
   if (ANVL_RES_OK != mod_load_includes_through(ctx, doc, reader, reader_user, &size_hint, &err_code)) {
      // Also covers a nested include's own header-scan failure (mod_load_includes scans each
      // child's header as it recurses) - the root document's own header was fine, so
      // ANVIL_ERR_INCLUDE ("something went wrong resolving the include graph") is the more
      // accurate category from this caller's perspective, not ANVIL_ERR_HEADER.
      handle->error = ANVIL_ERR_INCLUDE;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_INCLUDE, register_label);
      return handle;
   }

   usize capacity = mod_ctx_arena_size_hint(size_hint);
   if (ANVL_RES_OK != mod_ctx_create_arena(ctx, capacity, &err_code)) {
      handle->error = ANVIL_ERR_MEMORY;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_MEMORY, register_label);
      return handle;
   }

   usize doc_count = List.size(ctx->docs);
   for (usize i = 0; i < doc_count; i++) {
      module_document d = NULL;
      List.get(ctx->docs, i, (object *)&d);
      if (!d) {
         continue;
      }
      if (ANVL_RES_OK != doc_parse_body(d, &err_code)) {
         handle->error = ANVIL_ERR_SYNTAX;
         handle->error_detail = make_error_detail(ctx, ANVIL_ERR_SYNTAX, register_label);
         return handle;
      }
   }

   if (ANVL_RES_OK != mod_resolve_context(ctx, &err_code)) {
      handle->error = ANVIL_ERR_RESOLVE;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_RESOLVE, register_label);
      return handle;
   }

   return handle;
}

anvil_document anvil_load(const char *filepath) {
   return load_common(ANVL_SOURCE_FROM_FILE, filepath, 0, filepath, NULL);
}

anvil_document anvil_load_buffer(const char *source, size_t length) {
   return load_common(ANVL_SOURCE_FROM_BUFFER, source, length, "<buffer>", NULL);
}

anvil_document anvil_load_ex(const char *filepath, const anvil_load_options *opts) {
   return load_common(ANVL_SOURCE_FROM_FILE, filepath, 0, filepath, opts);
}

anvil_document anvil_load_buffer_ex(const char *source, size_t length, const anvil_load_options *opts) {
   return load_common(ANVL_SOURCE_FROM_BUFFER, source, length, "<buffer>", opts);
}

anvil_document anvil_parse_value_fragment(const char *text, size_t length) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   module_context ctx = NULL;
   if (ANVL_RES_OK != mod_ctx_initialize(NULL, &ctx, &err_code) || !ctx) {
      return NULL; // truly foundational failure - nothing to hand back
   }

   module_document doc = NULL;
   if (ANVL_RES_OK != doc_initialize(&doc, &err_code) || !doc) {
      mod_ctx_dispose(ctx);
      return NULL;
   }

   struct anvil_document_t *handle = Allocator.alloc(sizeof(struct anvil_document_t));
   if (!handle) {
      doc_dispose(doc);
      mod_ctx_dispose(ctx);
      return NULL;
   }
   handle->ctx = ctx;
   handle->root = doc;
   handle->error = ANVIL_OK;
   handle->fragment_value = NULL;
   handle->error_detail = NULL;
   handle->owns_ctx = true;

   if (ANVL_RES_OK != doc_load_source(doc, ANVL_SOURCE_FROM_BUFFER, text, length, &err_code)) {
      doc_dispose(doc);
      handle->root = NULL;
      handle->error = ANVIL_ERR_IO;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_IO, "<fragment>");
      return handle;
   }

   if (ANVL_RES_OK != mod_ctx_register_doc(ctx, doc, "<fragment>", &err_code)) {
      doc_dispose(doc);
      handle->root = NULL;
      handle->error = ANVIL_ERR_IO;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_IO, "<fragment>");
      return handle;
   }

   // No header, no includes — a fragment is just the value text itself.
   usize capacity = mod_ctx_arena_size_hint(length);
   if (ANVL_RES_OK != mod_ctx_create_arena(ctx, capacity, &err_code)) {
      handle->error = ANVIL_ERR_MEMORY;
      handle->error_detail = make_error_detail(ctx, ANVIL_ERR_MEMORY, "<fragment>");
      return handle;
   }

   anvl_value value = NULL;
   if (ANVL_RES_OK != anvl_parse_value_fragment(doc, &value, &err_code)) {
      // The category is per pipeline phase (anvil_types.h). The shebang checks a fragment runs are the
      // header phase, as in a document (HEADER); these four codes arise nowhere else in a fragment.
      // Everything else is the body phase (SYNTAX).
      bool header_phase = err_code == ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT ||
                          err_code == ANVL_ERR_HEADER_ASL_NOT_SUPPORTED ||
                          err_code == ANVL_ERR_PARSER_MULTIPLE_SHEBANG ||
                          err_code == ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS;
      anvil_err_code category = header_phase ? ANVIL_ERR_HEADER : ANVIL_ERR_SYNTAX;
      handle->error = category;
      handle->error_detail = make_error_detail(ctx, category, "<fragment>");
      return handle;
   }

   handle->fragment_value = value;
   return handle;
}

void anvil_dispose(anvil_document doc) {
   if (!doc) {
      return;
   }
   if (!doc->owns_ctx) {
      // A handle synthesized by anvil_document_iterator_next — shares its owning document's
      // ctx, so disposing it here must only free this small handle, never the shared context
      // the caller's real (owning) document handle still needs. Harmless no-op beyond that.
      Allocator.dispose(doc);
      return;
   }
   mod_ctx_dispose(doc->ctx); // disposes every registered document too (root included, once registered)
   Allocator.dispose(doc->error_detail); // a dedicated wrapper struct (see make_error_detail), not
                                          // arena-owned or ctx-owned — disposed here explicitly
   Allocator.dispose(doc);
}

bool anvil_has_errors(anvil_document doc) {
   if (!doc) {
      return false;
   }
   return doc->error != ANVIL_OK;
}

anvil_err_code anvil_get_error(anvil_document doc) {
   if (!doc) {
      return ANVIL_ERR_INVALID_ARGUMENT;
   }
   return doc->error;
}

const char *anvil_get_version(void) {
   return Anvl.get_version();
}

uint32_t anvil_get_abi_level(void) {
   return ANVL_ABI_LEVEL;
}

uint32_t anvil_get_abi_level_min(void) {
   return ANVL_ABI_LEVEL_MIN;
}

bool anvil_is_script_enabled(void) {
   return false; // the public API reads no AnvilScript yet; the per-load flag is internal (FR-2612-anvl-asl-002)
}

anvil_statement anvil_document_find_statement(anvil_document doc, const char *name) {
   if (!doc || !doc->ctx || !doc->ctx->identifiers || !name) {
      return NULL;
   }
   // A load that failed finds nothing, whatever phase failed (a handle of an included document has no error of its own,
   // so the context's error list decides); the statements captured before the error are in anvil_document_get_statements.
   if (doc->error != ANVIL_OK || (doc->ctx->errors && List.size(doc->ctx->errors) > 0)) {
      return NULL;
   }
   addr val = 0;
   if (!Map.get(doc->ctx->identifiers, name, strlen(name), &val)) {
      return NULL;
   }
   return (anvil_statement)(anvl_statement)val;
}

struct anvil_statement_iterator_t {
   sc_queryable q;
};

anvil_statement_iterator anvil_document_get_statements(anvil_document doc) {
   if (!doc || !doc->root || !doc->root->body) {
      return NULL;
   }
   struct anvil_statement_iterator_t *it = Allocator.alloc(sizeof(struct anvil_statement_iterator_t));
   if (!it) {
      return NULL;
   }
   it->q = FArray.as_queryable(doc->root->body, sizeof(anvl_statement));
   return (anvil_statement_iterator)it;
}

bool anvil_statement_iterator_next(anvil_statement_iterator it, anvil_statement *out_stmt) {
   struct anvil_statement_iterator_t *i = (struct anvil_statement_iterator_t *)it;
   if (!i || !out_stmt) {
      return false;
   }
   const void *element = NULL;
   if (!Query.next(&i->q, &element, NULL)) {
      return false;
   }
   *out_stmt = (anvil_statement)(*(anvl_statement *)element);
   return true;
}

void anvil_statement_iterator_dispose(anvil_statement_iterator it) {
   Allocator.dispose(it);
}

struct anvil_document_iterator_t {
   module_context ctx;
   sc_queryable q;
};

anvil_document_iterator anvil_document_get_includes(anvil_document doc) {
   if (!doc || !doc->root || !doc->root->header) {
      return NULL;
   }
   struct anvil_document_iterator_t *it =
      Allocator.alloc(sizeof(struct anvil_document_iterator_t));
   if (!it) {
      return NULL;
   }
   it->ctx = doc->ctx;
   it->q = List.as_queryable(doc->root->header->includes);
   return (anvil_document_iterator)it;
}

// Each call allocates a fresh handle — the iterator itself never tracks or frees them (see
// anvil_document_iterator's own doc comment: each yielded handle is the caller's to dispose,
// same as any other anvil_document, safe because owns_ctx=false makes that a small, harmless
// free rather than tearing down the shared context).
bool anvil_document_iterator_next(anvil_document_iterator it, anvil_document *out_doc) {
   struct anvil_document_iterator_t *i = (struct anvil_document_iterator_t *)it;
   if (!i || !out_doc) {
      return false;
   }
   const void *element = NULL;
   while (Query.next(&i->q, &element, NULL)) {
      anvl_include inc = *(anvl_include *)element;
      if (!inc || !inc->resolved) {
         continue; // skip a broken/unresolved entry rather than yielding a bad handle
      }
      struct anvil_document_t *handle = Allocator.alloc(sizeof(struct anvil_document_t));
      if (!handle) {
         return false;
      }
      handle->ctx = i->ctx;
      handle->root = inc->resolved;
      handle->error = ANVIL_OK;
      handle->fragment_value = NULL;
      handle->error_detail = NULL;
      handle->owns_ctx = false; // shares i->ctx — anvil_dispose on this handle must not tear it down
      *out_doc = (anvil_document)handle;
      return true;
   }
   return false;
}

void anvil_document_iterator_dispose(anvil_document_iterator it) {
   Allocator.dispose(it); // frees only the scan cursor — never touches any handle it yielded
}

// Forward declaration — defined below, shared by every buffer-supplied accessor; needed here
// too for anvil_error_get_message.
static size_t copy_to_buffer(const char *src, size_t src_len, char *buf, size_t buflen);
static bool locate_position(const char *data, const char *p, size_t *out_offset, size_t *out_line, size_t *out_column);

anvil_error anvil_document_get_error(anvil_document doc) {
   if (!doc) {
      return NULL;
   }
   return doc->error_detail;
}

anvil_err_code anvil_error_get_category(anvil_error err) {
   struct anvil_error_t *e = (struct anvil_error_t *)err;
   if (!e) {
      return ANVIL_OK;
   }
   return e->category;
}

size_t anvil_error_get_message(anvil_error err, char *buf, size_t buflen) {
   struct anvil_error_t *e = (struct anvil_error_t *)err;
   if (!e || !e->message) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(e->message, strlen(e->message), buf, buflen);
}

anvl_err_code anvil_error_get_code(anvil_error err) {
   struct anvil_error_t *e = (struct anvil_error_t *)err;
   return e ? e->code : ANVL_ERR_NONE;
}

size_t anvil_error_get_name(anvil_error err, char *buf, size_t buflen) {
   struct anvil_error_t *e = (struct anvil_error_t *)err;
   if (!e) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   const char *name = anvl_error_code_name(e->code);
   return copy_to_buffer(name, strlen(name), buf, buflen);
}

size_t anvil_error_get_line(anvil_error err) {
   struct anvil_error_t *e = (struct anvil_error_t *)err;
   return e ? (size_t)e->line : 0;
}

size_t anvil_error_get_column(anvil_error err) {
   struct anvil_error_t *e = (struct anvil_error_t *)err;
   return e ? (size_t)e->column : 0;
}

size_t anvil_error_get_source(anvil_error err, char *buf, size_t buflen) {
   struct anvil_error_t *e = (struct anvil_error_t *)err;
   if (!e || !e->source) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(e->source, strlen(e->source), buf, buflen);
}

anvil_value anvil_statement_get_value(anvil_statement stmt) {
   anvl_statement s = (anvl_statement)stmt;
   if (!s) {
      return NULL;
   }
   return (anvil_value)s->value; // OBJECT_BLOCK synthesizes its own OBJECT value at parse
                                  // time (parser.c) — populated for both statement kinds now
}

// Copies up to buflen-1 bytes from [src, src+src_len) into buf, NUL-terminating - shared by
// every buffer-supplied accessor. Always returns src_len itself (the full, untruncated
// length), regardless of whether buf/buflen was big enough to hold it - matches snprintf's
// convention (call once with buf NULL/buflen 0 to size a buffer).
static size_t copy_to_buffer(const char *src, size_t src_len, char *buf, size_t buflen) {
   if (buf && buflen > 0) {
      size_t n = src_len < buflen - 1 ? src_len : buflen - 1;
      if (n > 0) {
         memcpy(buf, src, n);
      }
      buf[n] = '\0';
   }
   return src_len;
}

size_t anvil_statement_get_name(anvil_statement stmt, char *buf, size_t buflen) {
   anvl_statement s = (anvl_statement)stmt;
   if (!s) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(s->name.start, (size_t)Source.slice_length(s->name), buf, buflen);
}

// Follows a resolved VarRef to its (already-flattened, by the resolver) final concrete
// value. Returns NULL for an unresolved VarRef (missing target, cycle) - callers translate
// that to ANVIL_VALUE_NULL / an empty/zero result, matching VarRef's overall "unresolved is
// not an error" policy.
static anvl_value deref_varref(anvl_value v) {
   if (v && v->type == ANVL_VALUE_VARREF) {
      return v->varref.resolved;
   }
   return v;
}

anvil_value_type anvil_value_get_type(anvil_value val) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v) {
      return ANVIL_VALUE_NULL;
   }
   switch (v->type) {
   case ANVL_VALUE_BOOL:
      return ANVIL_VALUE_BOOL;
   case ANVL_VALUE_NUMERIC:
      return ANVIL_VALUE_NUMERIC;
   case ANVL_VALUE_STRING:
      return ANVIL_VALUE_STRING;
   case ANVL_VALUE_BLOB:
      return ANVIL_VALUE_BLOB;
   case ANVL_VALUE_BARE:
      return ANVIL_VALUE_BARE;
   case ANVL_VALUE_ARRAY:
      return ANVIL_VALUE_ARRAY;
   case ANVL_VALUE_TUPLE:
      return ANVIL_VALUE_TUPLE;
   case ANVL_VALUE_OBJECT:
      return ANVIL_VALUE_OBJECT;
   case ANVL_VALUE_NULL:
   case ANVL_VALUE_NONE:
   case ANVL_VALUE_VARREF:
   default:
      return ANVIL_VALUE_NULL;
   }
}

// Resolves the minimal, deterministic escape set (\n \t \r \\ \") into out_buf (capacity
// out_cap), or just computes and returns the resolved length if out_buf is NULL - one
// function serves both the length-query and the actual-copy call, matching
// anvil_value_get_text's two-call buffer-sizing convention. An unrecognized escape (backslash
// followed by anything else) passes both characters through unchanged - never ambiguous,
// never silently drops data.
static size_t resolve_string_escapes(const char *raw, size_t raw_len, char *out_buf,
                                     size_t out_cap) {
   // Fast path: a string with no backslash at all (e.g. base64, UUIDs, most
   // identifiers) needs no per-byte escape scanning - copy it verbatim.
   if (raw_len > 0 && !memchr(raw, '\\', raw_len)) {
      if (out_buf && out_cap > 0) {
         size_t n = raw_len < out_cap ? raw_len : out_cap;
         memcpy(out_buf, raw, n);
      }
      return raw_len;
   }
   size_t out_len = 0;
   for (size_t i = 0; i < raw_len; i++) {
      char c = raw[i];
      char resolved = c;
      bool is_escape = false;
      if (c == '\\' && i + 1 < raw_len) {
         switch (raw[i + 1]) {
         case 'n':
            resolved = '\n';
            is_escape = true;
            break;
         case 't':
            resolved = '\t';
            is_escape = true;
            break;
         case 'r':
            resolved = '\r';
            is_escape = true;
            break;
         case '\\':
            resolved = '\\';
            is_escape = true;
            break;
         case '"':
            resolved = '"';
            is_escape = true;
            break;
         default:
            break; // unrecognized - fall through, keep '\' as its own output byte
         }
      }
      if (out_buf && out_len < out_cap) {
         out_buf[out_len] = resolved;
      }
      out_len++;
      if (is_escape) {
         i++; // consume the escaped character too
      }
   }
   return out_len;
}

size_t anvil_value_get_bytes(anvil_value val, void *buf, size_t buflen) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v) {
      return 0;
   }
   switch (v->type) {
   case ANVL_VALUE_NULL:
   case ANVL_VALUE_BOOL:
   case ANVL_VALUE_NUMERIC:
   case ANVL_VALUE_STRING:
   case ANVL_VALUE_BLOB:
   case ANVL_VALUE_BARE:
      break;
   default:
      return 0; // collections, and the internal NONE placeholder
   }
   size_t len = (size_t)Source.slice_length(v->text);
   if (len == 0 || !v->text.start) {
      return 0;
   }
   if (buf && buflen > 0) {
      memcpy(buf, v->text.start, len < buflen ? len : buflen);
   }
   return len;
}

size_t anvil_value_get_blob_tag(anvil_value val, char *buf, size_t buflen) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v || v->type != ANVL_VALUE_BLOB) {
      return 0;
   }
   size_t len = (size_t)Source.slice_length(v->blob.tag); // 0 for an untagged blob
   if (len == 0) {
      return 0;
   }
   return copy_to_buffer(v->blob.tag.start, len, buf, buflen);
}

size_t anvil_value_get_text(anvil_value val, char *buf, size_t buflen) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   usize raw_len = Source.slice_length(v->text);
   if (v->type != ANVL_VALUE_STRING) {
      return copy_to_buffer(v->text.start, (size_t)raw_len, buf, buflen);
   }
   size_t needed;
   if (buf && buflen > 0) {
      // resolve_string_escapes always returns the full resolved length, even
      // when out_cap truncates what it actually writes - no separate sizing
      // scan is needed when a real buffer is already supplied.
      needed = resolve_string_escapes(v->text.start, (size_t)raw_len, buf, buflen - 1);
      size_t term_at = needed < buflen - 1 ? needed : buflen - 1;
      buf[term_at] = '\0';
   } else {
      needed = resolve_string_escapes(v->text.start, (size_t)raw_len, NULL, 0);
   }
   return needed;
}

// Reads `text` (an integral numeric literal: -?digits) into an int64_t without strtoll, because
// the span isn't NUL-terminated and may be arbitrarily long (leading zeros are legal, so a
// 70-digit literal can still be 1). Returns false if the value doesn't fit.
static bool parse_integral(const char *text, size_t len, int64_t *out) {
   size_t i = 0;
   bool negative = len > 0 && text[0] == '-';
   if (negative) {
      i = 1;
   }
   const uint64_t limit = negative ? (uint64_t)INT64_MAX + 1u : (uint64_t)INT64_MAX;
   uint64_t magnitude = 0;
   for (; i < len; i++) {
      unsigned digit = (unsigned)(text[i] - '0');
      if (magnitude > (limit - digit) / 10u) {
         return false;
      }
      magnitude = magnitude * 10u + digit;
   }
   *out = negative ? (int64_t)(0u - magnitude) : (int64_t)magnitude;
   return true;
}

anvil_numeric_t anvil_value_get_numeric(anvil_value val) {
   anvil_numeric_t none = {.is_integral = false, .overflowed = true};
   anvl_value v = deref_varref((anvl_value)val);
   if (!v || v->type != ANVL_VALUE_NUMERIC) {
      return none;
   }
   const char *text = v->text.start;
   size_t len = (size_t)Source.slice_length(v->text);
   if (!text || len == 0) {
      return none;
   }

   bool integral = true;
   for (size_t i = 0; i < len; i++) {
      if (text[i] == '.' || text[i] == 'e' || text[i] == 'E') {
         integral = false;
         break;
      }
   }

   anvil_numeric_t result = {.is_integral = integral, .overflowed = false};
   if (integral) {
      result.overflowed = !parse_integral(text, len, &result.as_int64);
      if (result.overflowed) {
         result.as_int64 = 0;
      }
      return result;
   }

   double fast;
   if (fast_decimal(text, len, &fast)) {
      result.as_double = fast;
      return result;
   }

   // strtod needs a NUL-terminated copy; a stack buffer covers every ordinary literal.
   char stack_buf[64];
   char *buf = len < sizeof stack_buf ? stack_buf : malloc(len + 1);
   if (!buf) {
      return none;
   }
   memcpy(buf, text, len);
   buf[len] = '\0';
   double d = strtod(buf, NULL);
   if (buf != stack_buf) {
      free(buf);
   }
   if (isinf(d)) {
      result.overflowed = true;
   } else {
      result.as_double = d;
   }
   return result;
}

size_t anvil_value_get_count(anvil_value val) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v) {
      return 0;
   }
   if (v->type == ANVL_VALUE_ARRAY || v->type == ANVL_VALUE_TUPLE) {
      return (size_t)List.size(anvl_elements(v));
   }
   if (v->type == ANVL_VALUE_OBJECT) {
      return (size_t)anvl_members_count(v);
   }
   return 0;
}

anvil_value anvil_value_get_element(anvil_value val, size_t index) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v || (v->type != ANVL_VALUE_ARRAY && v->type != ANVL_VALUE_TUPLE)) {
      return NULL;
   }
   if (index >= (size_t)List.size(anvl_elements(v))) {
      return NULL;
   }
   anvl_value elem = NULL;
   List.get(anvl_elements(v), index, (object *)&elem);
   return (anvil_value)elem;
}

anvil_statement anvil_value_get_statement(anvil_value val, size_t index) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v || v->type != ANVL_VALUE_OBJECT) {
      return NULL;
   }
   return (anvil_statement)anvl_members_at(v, index);
}

// Identity is the address of the resolved value node. A `$` reference aliases its target's node
// (varref.resolved) and an inherited field is the base's own statement, so every handle on one value,
// however it was reached, derefs to one node; and every node of a loaded document lives in that
// document's arena, so a node of another document (or another load of the same text) is another address.
bool anvil_value_same_as(anvil_value a, anvil_value b) {
   if (!a || !b) {
      return false;
   }
   if (a == b) { // a handle is the same as itself, even an unresolved reference
      return true;
   }
   anvl_value da = deref_varref((anvl_value)a);
   return da && da == deref_varref((anvl_value)b);
}

// The id is a keyed bijective mix of the resolved value node's address. The address is the identity
// anvil_value_same_as compares; the mix keeps it unique (every step below is invertible modulo 2^64, so two
// nodes never share an id and equal ids are exactly same_as) while hiding it: the keys are random per process,
// so an id leaks no address (a host may hand ids to untrusted clients), is different on every run, and is
// stable for the process. It is not cryptographic. Free: no field in the 64-byte node, no work at parse time.
static struct {
   uint64_t k1, k2, k3; // k2 and k3 are odd: multiplying by an odd number is a bijection
} g_id_keys;
static _Atomic int g_id_keys_state; // 0 not set, 1 being set, 2 ready

static uint64_t id_splitmix(uint64_t *x) { // only for the fallback seed
   uint64_t z = (*x += 0x9E3779B97F4A7C15ULL);
   z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
   z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
   return z ^ (z >> 31);
}

// Fills 24 random bytes: getrandom, else /dev/urandom, else a splitmix stream seeded from the clock, the
// process and the stack and heap layout. Never leaves a key zero or derived from a bare node address.
static void id_random_bytes(uint64_t out[3]) {
#ifdef ANVL_HAVE_GETRANDOM
   if (getrandom(out, 3 * sizeof out[0], 0) == (ssize_t)(3 * sizeof out[0])) {
      return;
   }
#endif
   FILE *f = fopen("/dev/urandom", "rb");
   if (f) {
      size_t got = fread(out, sizeof out[0], 3, f);
      fclose(f);
      if (got == 3) {
         return;
      }
   }
   struct timespec ts = {0, 0};
   (void)clock_gettime(CLOCK_REALTIME, &ts);
   int local = 0;
   void *heap = malloc(1);
   uint64_t seed = (uint64_t)ts.tv_nsec ^ ((uint64_t)ts.tv_sec << 20) ^ ((uint64_t)getpid() << 40) ^
                   (uint64_t)(uintptr_t)&local ^ ((uint64_t)(uintptr_t)heap << 7) ^ (uint64_t)(uintptr_t)&g_id_keys;
   free(heap);
   for (int i = 0; i < 3; i++) {
      out[i] = id_splitmix(&seed);
   }
}

static void id_keys_init(void) {
   int expect = 0;
   if (atomic_compare_exchange_strong_explicit(&g_id_keys_state, &expect, 1, memory_order_acquire, memory_order_acquire)) {
      uint64_t r[3] = {0, 0, 0};
      id_random_bytes(r);
      g_id_keys.k1 = r[0];
      g_id_keys.k2 = r[1] | 1;
      g_id_keys.k3 = r[2] | 1;
      atomic_store_explicit(&g_id_keys_state, 2, memory_order_release);
      return;
   }
   while (atomic_load_explicit(&g_id_keys_state, memory_order_acquire) != 2) { // another thread is setting them: a few microseconds
   }
}

static uint64_t id_mask(uint64_t x) {
   if (atomic_load_explicit(&g_id_keys_state, memory_order_acquire) != 2) {
      id_keys_init();
   }
   x ^= g_id_keys.k1;
   x *= g_id_keys.k2;
   x ^= x >> 31;
   x *= g_id_keys.k3;
   x ^= x >> 29;
   return x;
}

bool anvil_value_get_id(anvil_value val, uint64_t *out) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v || !out) {
      return false;
   }
   *out = id_mask((uint64_t)(uintptr_t)v);
   return true;
}

anvil_statement anvil_value_find_statement(anvil_value val, const char *key) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v || v->type != ANVL_VALUE_OBJECT || !key) {
      return NULL;
   }
   return (anvil_statement)anvl_members_find(v, key, strlen(key));
}

anvil_value anvil_document_get_fragment_value(anvil_document doc) {
   if (!doc) {
      return NULL;
   }
   return (anvil_value)doc->fragment_value;
}

size_t anvil_document_get_attribute_count(anvil_document doc) {
   if (!doc || !doc->root || !doc->root->header) {
      return 0;
   }
   return (size_t)List.size(doc->root->header->attributes);
}

anvil_attribute anvil_document_get_attribute(anvil_document doc, size_t index) {
   if (!doc || !doc->root || !doc->root->header) {
      return NULL;
   }
   list attrs = doc->root->header->attributes;
   if (index >= (size_t)List.size(attrs)) {
      return NULL;
   }
   anvl_attribute attr = NULL;
   List.get(attrs, index, (object *)&attr);
   return (anvil_attribute)attr;
}

size_t anvil_document_get_path(anvil_document doc, char *buf, size_t buflen) {
   if (!doc || !doc->root || !doc->root->filepath) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(doc->root->filepath, strlen(doc->root->filepath), buf, buflen);
}

anvil_attribute anvil_document_find_attribute(anvil_document doc, const char *key) {
   if (!doc || !doc->root || !doc->root->header || !key) {
      return NULL;
   }
   list attrs = doc->root->header->attributes;
   usize count = List.size(attrs);
   for (usize i = 0; i < count; i++) {
      anvl_attribute attr = NULL;
      List.get(attrs, i, (object *)&attr);
      if (attr && Source.slice_equals(attr->key, key)) {
         return (anvil_attribute)attr;
      }
   }
   return NULL;
}

// The view of a based statement's attributes, own and inherited; NULL when its own list is all it has.
static const anvl_view *attribute_view(const anvl_statement_t *s) {
   anvl_value obj = Source.slice_length(s->base) ? anvl_statement_object(s) : NULL;
   return obj ? anvl_members_attribute_view(obj) : NULL;
}

size_t anvil_statement_get_attribute_count(anvil_statement stmt) {
   anvl_statement s = (anvl_statement)stmt;
   if (!s) {
      return 0;
   }
   const anvl_view *view = attribute_view(s);
   return view ? (size_t)anvl_view_count(view) : (size_t)List.size(s->attributes);
}

anvil_attribute anvil_statement_get_attribute(anvil_statement stmt, size_t index) {
   anvl_statement s = (anvl_statement)stmt;
   const anvl_view *view = s ? attribute_view(s) : NULL;
   if (view) {
      return (anvil_attribute)anvl_view_item(view, index);
   }
   if (!s || index >= (size_t)List.size(s->attributes)) {
      return NULL;
   }
   anvl_attribute attr = NULL;
   List.get(s->attributes, index, (object *)&attr);
   return (anvil_attribute)attr;
}

anvil_attribute anvil_statement_find_attribute(anvil_statement stmt, const char *key) {
   anvl_statement s = (anvl_statement)stmt;
   if (!s || !key) {
      return NULL;
   }
   const anvl_view *view = attribute_view(s);
   if (view) {
      return (anvil_attribute)anvl_view_lookup(view, key, strlen(key));
   }
   usize count = List.size(s->attributes);
   for (usize i = 0; i < count; i++) {
      anvl_attribute attr = NULL;
      List.get(s->attributes, i, (object *)&attr);
      if (attr && Source.slice_equals(attr->key, key)) {
         return (anvil_attribute)attr;
      }
   }
   return NULL;
}

size_t anvil_statement_get_attribute_from(anvil_statement stmt, anvil_attribute attr, char *buf, size_t buflen) {
   const anvl_statement_t *s = (anvl_statement)stmt;
   const anvl_attribute_t *a = (anvl_attribute)attr;
   const anvl_view *view = s && a ? attribute_view(s) : NULL;
   // what the statement writes lies between its name and its value
   if (!view || (a->key.start > s->name.start && a->key.start < s->value->text.start)) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   const anvl_statement_t *writer = anvl_view_owner(view, a, a->key.start, Source.slice_length(a->key));
   if (!writer) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(writer->name.start, Source.slice_length(writer->name), buf, buflen);
}

// The public forms are the internal statement kinds, one up, so that 0 can say "no statement".
_Static_assert((int)ANVIL_STATEMENT_ASSIGN == (int)ANVL_STMT_ASSIGN + 1 && (int)ANVIL_STATEMENT_OBJECT_BLOCK == (int)ANVL_STMT_OBJECT_BLOCK + 1 &&
                  (int)ANVIL_STATEMENT_VARS == (int)ANVL_STMT_VARS + 1 && (int)ANVIL_STATEMENT_IMPORT == (int)ANVL_STMT_IMPORT + 1 &&
                  (int)ANVIL_STATEMENT_FUNCTION == (int)ANVL_STMT_FUNCTION + 1,
               "anvil_statement_form follows anvl_stmt_kind");

anvil_statement_form anvil_statement_get_form(anvil_statement stmt) {
   return stmt ? (anvil_statement_form)(((anvl_statement)stmt)->kind + 1) : ANVIL_STATEMENT_NONE;
}

size_t anvil_statement_get_base(anvil_statement stmt, char *buf, size_t buflen) {
   const anvl_statement_t *s = (anvl_statement)stmt;
   if (!s || Source.slice_length(s->base) == 0) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(s->base.start, Source.slice_length(s->base), buf, buflen);
}

bool anvil_statement_get_base_span(anvil_statement stmt, size_t *out_offset, size_t *out_length) {
   const anvl_statement_t *s = (anvl_statement)stmt;
   if (!s || Source.slice_length(s->base) == 0) {
      return false;
   }
   if (out_offset) {
      *out_offset = (size_t)(s->base.start - s->base.data);
   }
   if (out_length) {
      *out_length = Source.slice_length(s->base);
   }
   return true;
}

bool anvil_statement_get_base_position(anvil_statement stmt, size_t *out_offset, size_t *out_line, size_t *out_column) {
   const anvl_statement_t *s = (anvl_statement)stmt;
   return s && Source.slice_length(s->base) != 0 && locate_position(s->base.data, s->base.start, out_offset, out_line, out_column);
}

size_t anvil_attribute_get_key(anvil_attribute attr, char *buf, size_t buflen) {
   anvl_attribute a = (anvl_attribute)attr;
   if (!a) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(a->key.start, (size_t)Source.slice_length(a->key), buf, buflen);
}

anvil_value anvil_attribute_get_value_handle(anvil_attribute attr) {
   anvl_attribute a = (anvl_attribute)attr;
   return a ? (anvil_value)a->decoded : NULL; // read as a value when the attribute was parsed
}

size_t anvil_attribute_get_value(anvil_attribute attr, char *buf, size_t buflen) {
   anvl_attribute a = (anvl_attribute)attr;
   if (!a) {
      return copy_to_buffer("", 0, buf, buflen);
   }
   return copy_to_buffer(a->value.start, (size_t)Source.slice_length(a->value), buf, buflen);
}

/* ---------------------------------------------------------------------- *
 * Internal accessors (include/internal/flat_internal.h) - not public, not exported.
 * ---------------------------------------------------------------------- */
module_context anvil_internal_document_context(anvil_document doc) {
   return doc ? doc->ctx : NULL;
}

module_document anvil_internal_document_root(anvil_document doc) {
   return doc ? doc->root : NULL;
}

anvl_value anvil_internal_document_fragment(anvil_document doc) {
   return doc ? doc->fragment_value : NULL;
}

/* Whether a plain decimal NUMERIC literal (-?digits[.digits][(e|E)[+-]digits]) is a whole number, decided from
 * its text alone (BR-2610-anvl-schema-006): its exact decimal value has no nonzero digit after the point. One
 * bounded pass over the literal, no allocation; the exponent saturates, so no input costs more than its length.
 * Returns false (and leaves *whole alone) for anything that is not a plain decimal, which the caller decides. */
bool anvil_internal_numeric_text_is_whole(anvil_value val, bool *whole) {
   anvl_value v = deref_varref((anvl_value)val);
   if (!v || v->type != ANVL_VALUE_NUMERIC || !whole) {
      return false;
   }
   const char *t = v->text.start;
   size_t len = (size_t)Source.slice_length(v->text);
   if (!t || len == 0) {
      return false;
   }
   const int64_t cap = (int64_t)1 << 50; // exponent saturation; far beyond any literal length
   size_t i = 0, digits = 0, last_nz = 0, frac = 0; // digits seen; 1-based index of the last nonzero one
   bool after_point = false, any = false;
   if (t[i] == '-' || t[i] == '+') {
      i++;
   }
   for (; i < len; i++) {
      char c = t[i];
      if (c >= '0' && c <= '9') {
         digits++;
         any = true;
         if (c != '0') {
            last_nz = digits;
         }
         if (after_point) {
            frac++;
         }
      } else if (c == '.' && !after_point) {
         after_point = true;
      } else {
         break;
      }
   }
   if (!any) {
      return false;
   }
   int64_t exp = 0;
   if (i < len) {
      if (t[i] != 'e' && t[i] != 'E') {
         return false;
      }
      i++;
      bool neg = false;
      if (i < len && (t[i] == '+' || t[i] == '-')) {
         neg = t[i] == '-';
         i++;
      }
      if (i >= len) {
         return false;
      }
      for (; i < len; i++) {
         if (t[i] < '0' || t[i] > '9') {
            return false;
         }
         if (exp < cap) {
            exp = exp * 10 + (t[i] - '0');
         }
      }
      if (exp > cap) {
         exp = cap;
      }
      if (neg) {
         exp = -exp;
      }
   }
   if (last_nz == 0) {
      *whole = true; // zero, whatever its spelling
      return true;
   }
   // value = digits * 10^(exp - frac); whole when the shift is non-negative or only trailing zeros move past the point
   int64_t shift = exp - (int64_t)frac;
   int64_t trailing_zeros = (int64_t)(digits - last_nz);
   *whole = shift >= -trailing_zeros;
   return true;
}

/* ---- source positions (FR-2612-anvl-api-005) ---------------------------------------------------------------------- */

// Where the first byte of a blob is written: its tag's `@`, the `@` of an untagged counted blob (`@#3` then the
// backtick), or else the opening backtick. The slices hold the payload only; the tag slice excludes the `@`.
static const char *blob_start(const anvl_value_t *v) {
   if (v->blob.tag.start && v->blob.tag.end > v->blob.tag.start) {
      return v->blob.tag.start - 1;
   }
   const char *backtick = v->text.start - 1, *q = backtick;
   while (q > v->text.data && q[-1] >= '0' && q[-1] <= '9') {
      q--;
   }
   return q != backtick && q - 2 >= v->text.data && q[-1] == '#' && q[-2] == '@' ? q - 2 : backtick;
}

// The token as written: [*start, *end). Deliberately no deref_varref: a reference handle reports its own `$name`.
static bool value_extent(const anvl_value_t *v, const char **start, const char **end) {
   if (!v || v->type == ANVL_VALUE_NONE || !v->text.data || !v->text.start || v->text.end < v->text.start) {
      return false;
   }
   *start = v->text.start;
   *end = v->text.end;
   if (v->type == ANVL_VALUE_STRING) {
      (*start)--, (*end)++; // the slice is the content; the quotes are written around it
   } else if (v->type == ANVL_VALUE_BLOB) {
      *start = blob_start(v);
      (*end)++;
   }
   return true;
}

bool anvil_value_get_span(anvil_value val, size_t *out_offset, size_t *out_length) {
   const char *start = NULL, *end = NULL;
   if (!value_extent((anvl_value)val, &start, &end)) {
      return false;
   }
   if (out_offset) {
      *out_offset = (size_t)(start - ((anvl_value)val)->text.data);
   }
   if (out_length) {
      *out_length = (size_t)(end - start);
   }
   return true;
}

// Offset, line and column of `p` in the text `data` names, written only on success (the three outs may be NULL).
static bool locate_position(const char *data, const char *p, size_t *out_offset, size_t *out_line, size_t *out_column) {
   usize offset = 0, line = 0, column = 0;
   if (!anvl_source_locate(data, p, &offset, &line, &column)) {
      return false;
   }
   if (out_offset) {
      *out_offset = (size_t)offset;
   }
   if (out_line) {
      *out_line = (size_t)line;
   }
   if (out_column) {
      *out_column = (size_t)column;
   }
   return true;
}

bool anvil_value_get_position(anvil_value val, size_t *out_offset, size_t *out_line, size_t *out_column) {
   const char *start = NULL, *end = NULL;
   if (!value_extent((anvl_value)val, &start, &end)) {
      return false;
   }
   return locate_position(((anvl_value)val)->text.data, start, out_offset, out_line, out_column);
}

static size_t copy_source_name(const char *data, char *buf, size_t buflen) {
   const char *name = anvl_source_name(data);
   return copy_to_buffer(name, strlen(name), buf, buflen);
}

size_t anvil_value_get_source(anvil_value val, char *buf, size_t buflen) {
   const char *start = NULL, *end = NULL;
   return copy_source_name(value_extent((anvl_value)val, &start, &end) ? ((anvl_value)val)->text.data : NULL, buf, buflen);
}

// The value whose text answers a target question: the end of a chain of references (resolved), or the value itself.
// NULL for a reference with no target.
static anvl_value target_of(anvil_value val) {
   anvl_value v = (anvl_value)val;
   return v && v->type == ANVL_VALUE_VARREF ? v->varref.resolved : v;
}

bool anvil_value_get_target_position(anvil_value val, size_t *out_offset, size_t *out_line, size_t *out_column) {
   return anvil_value_get_position((anvil_value)target_of(val), out_offset, out_line, out_column);
}

size_t anvil_value_get_target_source(anvil_value val, char *buf, size_t buflen) {
   return anvil_value_get_source((anvil_value)target_of(val), buf, buflen);
}

// A statement spans from its name through the end of its value (the `}` of a block form), never the `;`.
// `*data` is the text the offsets count from. A statement with no name (VARS, IMPORT) starts at its value.
static bool statement_extent(const anvl_statement_t *s, const char **data, const char **start, const char **end) {
   const char *value_start = NULL, *value_end = NULL;
   bool has_value = s && s->value && value_extent(s->value, &value_start, &value_end);
   if (!s || (!(s->name.start && s->name.data) && !has_value)) {
      return false;
   }
   bool named = s->name.start && s->name.data;
   *data = named ? s->name.data : s->value->text.data;
   *start = named ? s->name.start : value_start;
   *end = has_value ? value_end : s->base.start ? s->base.end : s->name.end;
   return true;
}

bool anvil_statement_get_span(anvil_statement stmt, size_t *out_offset, size_t *out_length) {
   const char *data = NULL, *start = NULL, *end = NULL;
   if (!statement_extent((anvl_statement)stmt, &data, &start, &end)) {
      return false;
   }
   if (out_offset) {
      *out_offset = (size_t)(start - data);
   }
   if (out_length) {
      *out_length = (size_t)(end - start);
   }
   return true;
}

bool anvil_statement_get_position(anvil_statement stmt, size_t *out_offset, size_t *out_line, size_t *out_column) {
   const char *data = NULL, *start = NULL, *end = NULL;
   return statement_extent((anvl_statement)stmt, &data, &start, &end) &&
          locate_position(data, start, out_offset, out_line, out_column);
}

size_t anvil_statement_get_source(anvil_statement stmt, char *buf, size_t buflen) {
   const char *data = NULL, *start = NULL, *end = NULL;
   return copy_source_name(statement_extent((anvl_statement)stmt, &data, &start, &end) ? data : NULL, buf, buflen);
}

// An attribute spans from its key through the end of its value (a flag: the key alone). The value slice already
// holds the text as written, a quoted value's closing quote included.
static bool attribute_extent(const anvl_attribute_t *a, const char **end) {
   if (!a || !a->key.data || !a->key.start) {
      return false;
   }
   *end = a->value.start && a->value.end > a->value.start ? a->value.end : a->key.end;
   return true;
}

bool anvil_attribute_get_span(anvil_attribute attr, size_t *out_offset, size_t *out_length) {
   const char *end = NULL;
   if (!attribute_extent((anvl_attribute)attr, &end)) {
      return false;
   }
   const anvl_attribute_t *a = (anvl_attribute)attr;
   if (out_offset) {
      *out_offset = (size_t)(a->key.start - a->key.data);
   }
   if (out_length) {
      *out_length = (size_t)(end - a->key.start);
   }
   return true;
}

bool anvil_attribute_get_position(anvil_attribute attr, size_t *out_offset, size_t *out_line, size_t *out_column) {
   const char *end = NULL;
   const anvl_attribute_t *a = (anvl_attribute)attr;
   return attribute_extent(a, &end) && locate_position(a->key.data, a->key.start, out_offset, out_line, out_column);
}

size_t anvil_attribute_get_source(anvil_attribute attr, char *buf, size_t buflen) {
   const char *end = NULL;
   return copy_source_name(attribute_extent((anvl_attribute)attr, &end) ? ((anvl_attribute)attr)->key.data : NULL, buf, buflen);
}
