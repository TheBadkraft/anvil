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
 * document.c - Implementation of Anvil document                           *
 * ----------------------------------------------------------------------- *
 * Author: BadKraft                                                        *
 * Created: 2026-07-13                                                     *
 * File: src/core/document.c                                               *
 * *********************************************************************** */

#include "std.h"
#include "types.h"
#include "internal/constants.h"
#include "internal/module.h"
#include "internal/parser.h"
#include "internal/source.h"
#include "internal/source_registry.h"
//
#include "internal/files.h"
#include <sigma.core/allocator.h>
#include <sigma/strings.h>

static ssize_t doc_size = sizeof(struct anvl_mod_doc_t);
static ssize_t header_size = sizeof(struct anvl_doc_header_t);
static ssize_t include_size = sizeof(struct anvl_include_t);
static ssize_t attribute_size = sizeof(struct anvl_attribute_t);
static ssize_t list_ptr_size = sizeof(void *);

/* ----------------------------------------------------------------------- *
 * module_document management
 * ----------------------------------------------------------------------- */
anvl_result doc_initialize(module_document *out_doc, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   module_document doc = NULL;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!out_doc) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   *out_doc = NULL;

   doc = Allocator.alloc(doc_size);
   if (!doc) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }
   memset(doc, 0, doc_size);

   // finish initializing document struct
   Source.create(&doc->source, &err_code);
   if (err_code != ANVL_ERR_NONE) {
      goto error;
   }

   doc->header = Allocator.alloc(header_size);
   if (!doc->header) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }
   memset(doc->header, 0, header_size);

   *out_doc = doc;
   return ANVL_RES_OK;

error:
   doc_dispose(doc);
   doc = NULL;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (out_doc) {
      *out_doc = doc;
   }
   return ANVL_RES_ERR;
}
void doc_dispose(module_document doc) {
   if (!doc) {
      return;
   }

   if (doc->source) {
      // Registry.remove unregisters only the document that is actually registered under
      // this identity. A document that never registered (e.g. the discarded duplicate of a
      // diamond include, which include_load_child finds by file identity) shares that identity
      // with a different, still-alive document; disposing it must not evict that document's entry.
      if (doc->context) {
         Registry.remove(doc->context, doc);
      }
      Source.dispose(doc->source);
      doc->source = NULL;
   }

   if (doc->filepath) {
      String.dispose(doc->filepath);
      doc->filepath = NULL;
   }

   if (doc->header) {
      if (doc->header->includes) {
         for (usize i = 0; i < List.size(doc->header->includes); i++) {
            anvl_include inc = NULL;
            List.get(doc->header->includes, i, (object *)&inc);
            Allocator.dispose(inc);
         }
         List.dispose(doc->header->includes);
      }
      if (doc->header->attributes) {
         for (usize i = 0; i < List.size(doc->header->attributes); i++) {
            anvl_attribute attr = NULL;
            List.get(doc->header->attributes, i, (object *)&attr);
            Allocator.dispose(attr);
         }
         List.dispose(doc->header->attributes);
      }
      Allocator.dispose(doc->header);
      doc->header = NULL;
   }

   if (doc->body) {
      // doc->body is a frozen farray of anvl_statement pointers, owned by Source.finish_body
      // (see notes/document-body-parse.md "Document body — accumulate then freeze"). The
      // pointed-to statement/value nodes themselves are arena-owned, freed with the context's
      // arena — this only releases the array's own backing storage.
      FArray.dispose(doc->body);
      doc->body = NULL;
   }

   doc->context = NULL;
   Allocator.dispose(doc);
}

/* ----------------------------------------------------------------------- *
 * Header scanning helpers
 * ----------------------------------------------------------------------- */
static void header_scan_set_error(module_document doc, anvl_err_code code) {
   if (!doc || !doc->source) {
      return;
   }
   Source.set_error(doc->source, code, Source.line(doc->source), Source.column(doc->source),
                    doc->filepath, NULL);
}
// Records a header error at a position the scanner saved earlier (the start of the token at fault)
// and sets *err_code. doc_scan_header's own error path records the same code at the cursor, which
// the first-error-wins recording ignores.
static void header_fail_at(module_document doc, anvl_err_code *err_code, anvl_err_code code,
                           usize line, usize col) {
   Source.set_error(doc->source, code, line, col, doc->filepath, NULL);
   *err_code = code;
}
static bool header_skip_ws_comments(module_document doc, anvl_err_code *err_code) {
   anvl_source src = doc->source;
   const char *data = Source.data(src);

   while (!Source.is_eof(src)) {
      char c = Source.peek(src);

      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
         Source.consume(src, 1);
         continue;
      }

      if (c == '/' && Source.peek_offset(src, 1) == '/') {
         while (!Source.is_eof(src) && Source.peek(src) != '\n') {
            Source.consume(src, 1);
         }
         continue;
      }

      if (c == '/' && Source.peek_offset(src, 1) == '*') {
         Source.consume(src, 2);
         bool closed = false;
         while (!Source.is_eof(src)) {
            if (Source.peek(src) == '*' && Source.peek_offset(src, 1) == '/') {
               Source.consume(src, 2);
               closed = true;
               break;
            }
            Source.consume(src, 1);
         }
         if (!closed) {
            // (This used to test "at EOF and not looking at '*/'", which is also true right after
            // a comment that closed as the very last thing in the file.)
            *err_code = ANVL_ERR_PARSER_UNTERMINATED_COMMENT;
            return false;
         }
         continue;
      }

      break;
   }

   (void)data;
   return true;
}
static bool header_scan_includes(module_document doc, anvl_err_code *err_code) {
   anvl_source src = doc->source;

   while (true) {
      if (!header_skip_ws_comments(doc, err_code)) {
         return false;
      }

      if (Source.match_length(src, "include", 7) != 7 ||
          Source.is_identifier_part(Source.peek_offset(src, 7))) {
         break;
      }

      if (Source.dialect(src) == ANVL_DIALECT_AMP) {
         *err_code = ANVL_ERR_INCLUDE_AMP_FORBIDDEN;
         return false;
      }

      // Refused at the word, before anything after it is read: no path is taken from the text, so no file is
      // opened or looked up (BR-2612-anvl-load-001, specification 6.8).
      if (doc->context && doc->context->refuse_includes) {
         *err_code = ANVL_ERR_INCLUDE_REFUSED;
         return false;
      }

      usize decl_start = Source.position(src);
      Source.consume(src, 7); // "include"

      if (!header_skip_ws_comments(doc, err_code)) {
         return false;
      }

      if (Source.peek(src) != '"') {
         *err_code = ANVL_ERR_PARSER_UNEXPECTED_TOKEN;
         return false;
      }

      usize path_start = Source.position(src);
      Source.consume(src, 1); // opening quote
      while (!Source.is_eof(src) && Source.peek(src) != '"') {
         Source.consume(src, 1);
      }
      if (Source.peek(src) != '"') {
         *err_code = ANVL_ERR_PARSER_UNTERMINATED_STRING;
         return false;
      }
      usize path_end = Source.position(src); // index of closing quote
      Source.consume(src, 1);                // closing quote
      usize decl_end = Source.position(src); // after closing quote, before ';'

      if (!header_skip_ws_comments(doc, err_code)) {
         return false;
      }
      if (Source.peek(src) != ';') {
         *err_code = ANVL_ERR_PARSER_UNEXPECTED_TOKEN;
         return false;
      }
      Source.consume(src, 1); // semicolon

      anvl_include inc = Allocator.alloc(include_size);
      if (!inc) {
         *err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
         return false;
      }
      // Store the positions of the declaration and path slices in the include struct.
      inc->decl.data = src->buffer.bucket;
      inc->decl.start = src->buffer.bucket + decl_start;
      inc->decl.end = src->buffer.bucket + decl_end;
      inc->path.data = src->buffer.bucket;
      inc->path.start = src->buffer.bucket + path_start;
      inc->path.end = src->buffer.bucket + path_end + 1;
      List.append(doc->header->includes, (object)inc);
   }

   return true;
}
static bool header_scan_attributes_body(module_document, anvl_err_code *, name_set *);
static bool header_scan_attributes(module_document doc, anvl_err_code *err_code) {
   name_set keys; // the module's keys, across all its blocks: a repeat is 4013
   anvl_name_set_init(&keys);
   bool ok = header_scan_attributes_body(doc, err_code, &keys);
   anvl_name_set_dispose(&keys);
   return ok;
}
static bool header_scan_attributes_body(module_document doc, anvl_err_code *err_code, name_set *keys) {
   anvl_source src = doc->source;

   while (true) {
      if (!header_skip_ws_comments(doc, err_code)) {
         return false;
      }

      if (Source.match_length(src, "@[", 2) != 2) {
         break;
      }

      if (Source.dialect(src) == ANVL_DIALECT_AMP) {
         *err_code = ANVL_ERR_PARSER_UNEXPECTED_TOKEN;
         return false;
      }

      Source.consume(src, 2); // "@["

      bool first = true;
      while (true) {
         if (!header_skip_ws_comments(doc, err_code)) {
            return false;
         }

         if (!Source.is_identifier_start(Source.peek(src))) {
            // `@[]` is an empty block (2008); any other non-key is an invalid attribute identifier
            *err_code = first && Source.peek(src) == ']' ? ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK
                                                         : ANVL_ERR_PARSER_INVALID_ATTRIBUTE;
            return false;
         }
         first = false;

         usize key_line = src->line, key_col = src->col;
         usize key_start = Source.position(src);
         Source.consume(src, 1);
         while (Source.is_identifier_part(Source.peek(src))) {
            Source.consume(src, 1);
         }
         usize key_end = Source.position(src);

         // a keyword or reserved word is not an attribute name (4004), reported where the key starts
         anvl_slice key_slice = {0};
         Source.init_slice(src, &key_slice);
         key_slice.start = (const char *)src->buffer.bucket + key_start;
         key_slice.end = (const char *)src->buffer.bucket + key_end;
         if (Source.is_keyword(key_slice)) {
            header_fail_at(doc, err_code, ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD, key_line, key_col);
            return false;
         }

         // a key repeated anywhere in the module's attributes (4013), reported at the repeat
         bool duplicate = false;
         if (!anvl_name_set_add(keys, key_slice, &duplicate)) {
            *err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
            return false;
         }
         if (duplicate) {
            header_fail_at(doc, err_code, ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY, key_line, key_col);
            return false;
         }

         anvl_attribute attr = Allocator.alloc(attribute_size);
         if (!attr) {
            *err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
            return false;
         }
         attr->key.data = src->buffer.bucket;
         attr->key.start = src->buffer.bucket + key_start;
         attr->key.end = src->buffer.bucket + key_end;

         if (!header_skip_ws_comments(doc, err_code)) {
            Allocator.dispose(attr);
            return false;
         }

         if (Source.peek(src) == '=') {
            Source.consume(src, 1); // '='
            if (!header_skip_ws_comments(doc, err_code)) {
               Allocator.dispose(attr);
               return false;
            }
            if (Source.peek(src) == '$') {
               *err_code = ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_ATTRIBUTE;
               Allocator.dispose(attr);
               return false;
            }
            usize value_start = Source.position(src);
            usize value_line = src->line, value_col = src->col;
            bool in_string = false;
            while (!Source.is_eof(src)) {
               char c = Source.peek(src);
               if (!in_string && (c == ',' || c == ']')) {
                  break;
               }
               if (in_string && c == '\\') {
                  Source.consume(src, 1); // an escape: the next character never toggles the string
                  if (Source.is_eof(src)) {
                     break;
                  }
               } else if (c == '"') {
                  in_string = !in_string;
               }
               Source.consume(src, 1);
            }
            usize value_end = Source.position(src);
            // The value ends at the end of its TOKEN, not at the delimiter: whitespace before the ','
            // or ']' (spaces, tabs, CR, LF) is not part of it (BR-2610-anvl-attr-001).
            while (value_end > value_start) {
               char last = ((const char *)src->buffer.bucket)[value_end - 1];
               if (last != ' ' && last != '\t' && last != '\r' && last != '\n') {
                  break;
               }
               value_end--;
            }
            attr->value.data = src->buffer.bucket;
            attr->value.start = src->buffer.bucket + value_start;
            attr->value.end = src->buffer.bucket + value_end;
            if (anvl_attr_value_is_compound(attr->value.start, attr->value.end)) {
               // an array, object or tuple (2006)
               header_fail_at(doc, err_code, ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE, value_line,
                              value_col);
               Allocator.dispose(attr);
               return false;
            }
         }

         if (!header_skip_ws_comments(doc, err_code)) {
            Allocator.dispose(attr);
            return false;
         }

         List.append(doc->header->attributes, (object)attr);

         if (Source.peek(src) == ',') {
            Source.consume(src, 1);
            continue;
         }
         if (Source.peek(src) == ']') {
            Source.consume(src, 1);
            break;
         }
         // another key where a ',' or ']' belongs is a missing comma (3014)
         *err_code = Source.is_identifier_start(Source.peek(src))
                        ? ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES
                        : ANVL_ERR_PARSER_UNEXPECTED_TOKEN;
         return false;
      }
   }

   return true;
}
const char *doc_library_refusal(module_document doc) {
   anvl_source src = doc->source;
   if (Source.is_shebang(src)) {
      // Only blank space precedes a shebang, so the first '#' is its own.
      const char *text = Source.data(src);
      const char *mark = memchr(text, '#', Source.length(src));
      if (mark && Source.length(src) - (usize)(mark - text) >= ANVL_SHEBANG_ANVS_LEN &&
          memcmp(mark, ANVL_SHEBANG_ANVS, ANVL_SHEBANG_ANVS_LEN) == 0) {
         return "Document declares '#!anvs', an AnvilScript library, but this build of Anvil Native has no "
                "AnvilScript support";
      }
   } else {
      const char *ext = doc->filepath ? strrchr(doc->filepath, '.') : NULL;
      if (ext && strcmp(ext, ANVL_EXT_ANVS) == 0) {
         return "Document is an AnvilScript library by its '.anvs' extension, but this build of Anvil Native "
                "has no AnvilScript support";
      }
   }
   return NULL;
}

/* ----------------------------------------------------------------------- *
 * Document header scanning
 * ----------------------------------------------------------------------- */
anvl_result doc_scan_header(module_document doc, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   const char *asl_message = NULL; // a 2012 message other than the code's own

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!doc || !doc->source || !doc->header) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   // A shebang was detected at source-load time (source_parse_shebang) but its dialect
   // token didn't match any known dialect — surfaced here as a real header error instead
   // of silently falling through to AML-permissive behavior. Checked before anything else
   // so it isn't shadowed by the generic "#!" repeated-shebang check below, which would
   // otherwise fire first and report the wrong reason.
   if (Source.is_shebang(doc->source) && Source.dialect(doc->source) == ANVL_DIALECT_ERROR) {
      err_code = ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT;
      goto error;
   }

   // The dialect is ASL -- by a '#!asl' shebang, or, with no shebang, by the file's own '.asl'
   // extension (the hint source_from_file applies; a shebang overrides it, so '#!aml' in a .asl
   // file is AML) -- but this load may not read AnvilScript (the internal allow_script flag,
   // false by default). Reject loudly
   // here, before any body content is read, rather than silently parsing as if nothing were
   // different and only failing later if a function declaration happens to appear (or not
   // failing at all, if the document has none). Costs one compare, and no work in the extension
   // hint itself.
   // A library ('#!anvs', '.anvs') is refused whatever the flag says: nothing here reads one.
   if (Source.dialect(doc->source) == ANVL_DIALECT_ASL) {
      asl_message = doc_library_refusal(doc);
      if (asl_message || !(doc->context && doc->context->allow_script)) {
         err_code = ANVL_ERR_HEADER_ASL_NOT_SUPPORTED;
         // No shebang: the extension made it ASL, so the stock message ("declares '#!asl'") would be wrong.
         if (!asl_message && !Source.is_shebang(doc->source)) {
            asl_message = "Document is AnvilScript by its '.asl' extension, but this build of Anvil Native "
                          "was compiled without AnvilScript support (WITH_ASL=0)";
         }
         goto error;
      }
   }

   if (!doc->header->includes) {
      doc->header->includes = List.new(4, list_ptr_size);
   }
   if (!doc->header->attributes) {
      doc->header->attributes = List.new(4, list_ptr_size);
   }
   if (!doc->header->includes || !doc->header->attributes) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }

   if (!header_scan_includes(doc, &err_code)) {
      goto error;
   }
   if (!header_scan_attributes(doc, &err_code)) {
      goto error;
   }

   // Leave source position at the first body statement.
   if (!header_skip_ws_comments(doc, &err_code)) {
      goto error;
   }

   // Enforce header ordering: no includes may follow attributes.
   if (Source.match_length(doc->source, "include", 7) == 7 &&
       !Source.is_identifier_part(Source.peek_offset(doc->source, 7))) {
      err_code = ANVL_ERR_INCLUDE_NOT_FIRST;
      goto error;
   }

   // The one legitimate shebang was already reconciled at source-load time
   // (before the header scanner ever runs); any repeated '#!' here is invalid. A document that
   // opened with a shebang has a second one (2004); a '#!' with none before it is not on the
   // first line (2005).
   if (Source.match_length(doc->source, "#!", 2) == 2) {
      err_code = Source.is_shebang(doc->source) ? ANVL_ERR_PARSER_MULTIPLE_SHEBANG
                                                : ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS;
      goto error;
   }

   return ANVL_RES_OK;

error: {
   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (doc && doc->source && err_code != ANVL_ERR_INVALID_ARGUMENT &&
       err_code != ANVL_ERR_MEMORY_ALLOC_FAILED) {
      if (asl_message) {
         if (doc->context) {
            // By an extension the refusal is about the whole file, not a token in it: always 1:1, whatever
            // leading whitespace the source loader has already consumed. By a shebang it is at the cursor.
            bool shebang = Source.is_shebang(doc->source);
            anvl_error_set_message(doc->context->errors, err_code, shebang ? Source.line(doc->source) : 1,
                                   shebang ? Source.column(doc->source) : 1, doc->filepath, asl_message, NULL);
         }
      } else {
         header_scan_set_error(doc, err_code);
      }
   }
   return ANVL_RES_ERR;
}
}

/* ----------------------------------------------------------------------- *
 * Document body parsing
 * ----------------------------------------------------------------------- *
 * Delegates to anvl_parse (src/core/parser.c) — see notes/document-body-parse.md
 * for the full grammar and current implementation status. doc->body is set by
 * Source.finish_body at the end of anvl_parse, not by this function directly.
 * ----------------------------------------------------------------------- */
anvl_result doc_parse_body(module_document doc, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;

   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!doc || !doc->source) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   // doc->body is no longer pre-created here — it stays NULL until Source.finish_body
   // freezes the parser's scratch list into it at the end of anvl_parse, on both the
   // success and failure exit paths (partial results stay inspectable after a failed parse).
   if (anvl_parse(doc->source) != ANVL_RES_OK) {
      // Read the actual recorded error back from doc->context->errors (the same list
      // Source.set_error appends to) instead of guessing a code from has_errors' bool —
      // parser.c's own err_code is file-local static state, not reachable from here.
      anvl_error last = doc->context ? anvl_error_get(doc->context->errors,
                                                      List.size(doc->context->errors) - 1)
                                     : NULL;
      err_code = last ? last->code : ANVL_ERR_PARSER_INITIALIZATION_FAILED;
      goto error;
   }
   return ANVL_RES_OK;

error:
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}

/* ----------------------------------------------------------------------- *
 * document loading and unloading
 * ----------------------------------------------------------------------- */
anvl_result doc_load_source(module_document doc, anvl_source_origin origin, const char *source,
                            size_t len, anvl_err_code *out_err_code) {
   // set up locals
   anvl_err_code err_code = ANVL_ERR_NONE;
   // ok if NULL, just won't report errors to caller
   if (out_err_code) {
      *out_err_code = err_code;
   }

   // validate parameters
   if (!doc || !source) {
      // a file load without a path is a path error; anything else is a bad argument
      err_code = (doc && origin == ANVL_SOURCE_FROM_FILE) ? ANVL_ERR_IO_INVALID_PATH
                                                          : ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   // does document have a source object; if not, create one
   if (!doc->source) {
      if (ANVL_RES_OK != Source.create(&doc->source, &err_code)) {
         goto error;
      }
   }

   // switch on origin to load source from file or buffer
   switch (origin) {
   case ANVL_SOURCE_FROM_FILE:
      if (ANVL_RES_OK != Source.from_file(&doc->source, source, &err_code)) {
         goto error;
      }
      doc->file = anvl_last_file_id; // the file Source.from_file just read
      break;
   case ANVL_SOURCE_FROM_BUFFER:
      if (ANVL_RES_OK != Source.from_buffer(&doc->source, source, len, &err_code)) {
         goto error;
      }
      anvl_last_file_id = (struct anvl_file_id){0, 0}; // a buffer has no file identity
      doc->file = anvl_last_file_id;
      break;
   default:
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }

   return ANVL_RES_OK;

error:
   if (out_err_code) {
      *out_err_code = err_code;
   }

   return ANVL_RES_ERR;
}
void doc_unload_source(module_document doc) {
   // unload the source return the source object to a pristine state (creates a new source object).
   if (!doc || !doc->source) {
      return;
   }
   if (doc->context) {
      Registry.remove(doc->context, doc); // the old content's identity
   }
   Source.dispose(doc->source);
   anvl_err_code err_code = ANVL_ERR_NONE;
   Source.create(&doc->source, &err_code);

   if (err_code != ANVL_ERR_NONE) {
      // if we can't create a new source object, set the document's source to NULL
      doc->source = NULL;
      // set doc error code to indicate failure to create new source object
   }
}

/* ----------------------------------------------------------------------- *
 * document error handling
 * ----------------------------------------------------------------------- */
bool doc_has_errors(module_document doc) {
   if (!doc || !doc->context) {
      return false;
   }

   return anvl_error_is_set(doc->context->errors);
}
bool doc_set_error(module_document doc, anvl_err_code code, usize line, usize col,
                   const char *file) {
   if (!doc || !doc->context) {
      return false;
   }

   return anvl_error_set(doc->context->errors, code, line, col, file, NULL) == ANVL_RES_OK;
}
