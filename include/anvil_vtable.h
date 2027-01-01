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
 * anvil_vtable.h - Public ABI: vtable convenience layer for Anvil Native *
 * ---------------------------------------------------------------------- *
 * Description:                                                          *
 * A single-level (never nested) `extern const` struct of function       *
 * pointers per logical group, mirroring anvil_flat.h one-for-one — every *
 * field here is the *exact same function* as its flat counterpart, not a *
 * separate implementation, verified by pointer identity in              *
 * test/unit/test_anvil_vtable.c. Deliberately includes only              *
 * anvil_types.h, never anvil_flat.h — a file that includes this header   *
 * alone has no way to see the individual flat function names, keeping    *
 * the two calling styles from mixing. No getter function: these are      *
 * plain exported data symbols, linkable the same way from every target   *
 * language's FFI as the internal codebase's own `Anvl` vtable already is *
 * from C. See notes/public-api.md.                                      *
 *                                                                        *
 * NOTE: `Anvil` (full word) here is a *different* symbol from the        *
 * legacy `Anvl` (missing the second 'i') declared in anvil.h — an        *
 * unfortunate but deliberate near-collision inherited from that file's   *
 * own retirement (anvil.h's own header comment explains why `Anvl` still *
 * exists). Do not conflate the two.                                     *
 * ********************************************************************** */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "anvil_types.h"
#include <stddef.h>

// See anvil_flat.h's own comment: the library compiles with -fvisibility=hidden, so this
// pragma keeps every vtable global below exported exactly as before.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

typedef struct anvil_i {
   anvil_document (*load)(const char *filepath);
   anvil_document (*load_buffer)(const char *source, size_t length);
   void (*dispose)(anvil_document doc);
   bool (*has_errors)(anvil_document doc);
   anvil_err_code (*get_error)(anvil_document doc);
   const char *(*get_version)(void);
   anvil_document (*parse_value_fragment)(const char *text, size_t length);
   bool (*is_script_enabled)(void);
   anvil_document (*load_ex)(const char *filepath, const anvil_load_options *opts);                       // appended: existing offsets unchanged
   anvil_document (*load_buffer_ex)(const char *source, size_t length, const anvil_load_options *opts); // appended: existing offsets unchanged
   uint32_t (*get_abi_level)(void);                                                                        // appended: FR-2612-anvl-api-006
   uint32_t (*get_abi_level_min)(void);                                                                    // appended: FR-2612-anvl-api-006
   anvil_folder_reader (*folder_reader_new)(const char *folder);                                           // appended: FR-2612-anvl-load-001
   bool (*folder_reader_read)(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length);
   void (*folder_reader_dispose)(anvil_folder_reader folder);
} anvil_i;
extern const anvil_i Anvil;

typedef struct anvil_statement_i {
   anvil_value (*get_value)(anvil_statement stmt);
   size_t (*get_name)(anvil_statement stmt, char *buf, size_t buflen);
   size_t (*get_attribute_count)(anvil_statement stmt);
   anvil_attribute (*get_attribute)(anvil_statement stmt, size_t index);
   anvil_attribute (*find_attribute)(anvil_statement stmt, const char *key);
   bool (*get_span)(anvil_statement stmt, size_t *out_offset, size_t *out_length);                         // appended: FR-2612-anvl-api-005
   bool (*get_position)(anvil_statement stmt, size_t *out_offset, size_t *out_line, size_t *out_column);   // appended: FR-2612-anvl-api-005
   size_t (*get_source)(anvil_statement stmt, char *buf, size_t buflen);                                   // appended: FR-2612-anvl-api-005
   size_t (*get_attribute_from)(anvil_statement stmt, anvil_attribute attr, char *buf, size_t buflen);     // appended: FR-2612-anvl-spec-007
   anvil_statement_form (*get_form)(anvil_statement stmt);                                                 // appended: FR-2612-anvl-api-008
   size_t (*get_base)(anvil_statement stmt, char *buf, size_t buflen);                                     // appended: FR-2612-anvl-api-008
   bool (*get_base_span)(anvil_statement stmt, size_t *out_offset, size_t *out_length);                    // appended: FR-2612-anvl-api-008
   bool (*get_base_position)(anvil_statement stmt, size_t *out_offset, size_t *out_line, size_t *out_column); // appended: FR-2612-anvl-api-008
} anvil_statement_i;
extern const anvil_statement_i Statement;

typedef struct anvil_document_i {
   size_t (*get_attribute_count)(anvil_document doc);
   anvil_attribute (*get_attribute)(anvil_document doc, size_t index);
   anvil_attribute (*find_attribute)(anvil_document doc, const char *key);
   anvil_statement (*find_statement)(anvil_document doc, const char *name);
   anvil_value (*get_fragment_value)(anvil_document doc);
   anvil_statement_iterator (*get_statements)(anvil_document doc);
   anvil_document_iterator (*get_includes)(anvil_document doc);
   anvil_error (*get_error)(anvil_document doc);
   size_t (*get_path)(anvil_document doc, char *buf, size_t buflen); // appended last: existing
                                                                     // field offsets are unchanged
} anvil_document_i;
extern const anvil_document_i Document;

typedef struct anvil_statement_iterator_i {
   bool (*next)(anvil_statement_iterator it, anvil_statement *out_stmt);
   void (*dispose)(anvil_statement_iterator it);
} anvil_statement_iterator_i;
extern const anvil_statement_iterator_i StatementIterator;

typedef struct anvil_document_iterator_i {
   bool (*next)(anvil_document_iterator it, anvil_document *out_doc);
   void (*dispose)(anvil_document_iterator it);
} anvil_document_iterator_i;
extern const anvil_document_iterator_i DocumentIterator;

typedef struct anvil_attribute_i {
   size_t (*get_key)(anvil_attribute attr, char *buf, size_t buflen);
   size_t (*get_value)(anvil_attribute attr, char *buf, size_t buflen);
   anvil_value (*get_value_handle)(anvil_attribute attr); // appended: existing offsets unchanged
   bool (*get_span)(anvil_attribute attr, size_t *out_offset, size_t *out_length);                         // appended: FR-2612-anvl-api-005
   bool (*get_position)(anvil_attribute attr, size_t *out_offset, size_t *out_line, size_t *out_column);   // appended: FR-2612-anvl-api-005
   size_t (*get_source)(anvil_attribute attr, char *buf, size_t buflen);                                   // appended: FR-2612-anvl-api-005
} anvil_attribute_i;
extern const anvil_attribute_i Attribute;

typedef struct anvil_error_i {
   anvil_err_code (*get_category)(anvil_error err);
   size_t (*get_message)(anvil_error err, char *buf, size_t buflen);
   size_t (*get_line)(anvil_error err);
   size_t (*get_column)(anvil_error err);
   size_t (*get_source)(anvil_error err, char *buf, size_t buflen);
   anvl_err_code (*get_code)(anvil_error err);                      // appended: existing offsets unchanged
   size_t (*get_name)(anvil_error err, char *buf, size_t buflen);  // appended: existing offsets unchanged
} anvil_error_i;
extern const anvil_error_i Error;

typedef struct anvil_value_i {
   anvil_value_type (*get_type)(anvil_value val);
   size_t (*get_text)(anvil_value val, char *buf, size_t buflen);
   size_t (*get_count)(anvil_value val);
   anvil_value (*get_element)(anvil_value val, size_t index);
   anvil_statement (*get_statement)(anvil_value val, size_t index);
   anvil_statement (*find_statement)(anvil_value val, const char *key);
   anvil_numeric_t (*get_numeric)(
      anvil_value val); // appended: existing field offsets are unchanged
   size_t (*get_bytes)(anvil_value val, void *buf, size_t buflen);    // appended, same reason
   size_t (*get_blob_tag)(anvil_value val, char *buf, size_t buflen); // appended, same reason
   bool (*same_as)(anvil_value a, anvil_value b);                     // appended, same reason
   bool (*get_id)(anvil_value val, uint64_t *out);                    // appended last, same reason
   bool (*get_span)(anvil_value val, size_t *out_offset, size_t *out_length);                              // appended: FR-2612-anvl-api-005
   bool (*get_position)(anvil_value val, size_t *out_offset, size_t *out_line, size_t *out_column);        // appended: FR-2612-anvl-api-005
   size_t (*get_source)(anvil_value val, char *buf, size_t buflen);                                        // appended: FR-2612-anvl-api-005
   bool (*get_target_position)(anvil_value val, size_t *out_offset, size_t *out_line, size_t *out_column); // appended: FR-2612-anvl-api-005
   size_t (*get_target_source)(anvil_value val, char *buf, size_t buflen);                                 // appended: FR-2612-anvl-api-005
} anvil_value_i;
extern const anvil_value_i Value;

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#ifdef __cplusplus
}
#endif
