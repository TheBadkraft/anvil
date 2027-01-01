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
 * anvil_types.h - Public ABI types for Anvil Native                      *
 * ---------------------------------------------------------------------- *
 * Description:                                                          *
 * Opaque handles and stable enums shared by every public Anvil header.   *
 * Never includes anything from an internal header — nothing in here is   *
 * permitted to depend on, or leak, an internal representation. See       *
 * notes/public-api.md for the full design.                              *
 * ********************************************************************** */
#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "anvil_error_codes.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Opaque handle to a loaded, fully-resolved Anvil document.
 *
 * Not thread-safe: a single anvil_document must only be used from the
 * thread that obtained it, unless the caller provides its own external
 * synchronization. Never dereferenced by the caller — every operation on
 * it goes through an accessor function.
 */
typedef struct anvil_document_t *anvil_document;

/**
 * @brief Opaque handle to one statement (a declared name and what it's
 * assigned, or an anonymous OBJECT_BLOCK's namespace).
 *
 * Lifetime is tied to the anvil_document it came from — never valid after
 * that document is disposed.
 */
typedef struct anvil_statement_t *anvil_statement;

/**
 * @brief Opaque, heapless-scan cursor over a document's own top-level
 * statements — see anvil_document_get_statements/anvil_statement_iterator_next.
 *
 * Owns only its own scan position, never the statements it yields (those
 * follow anvil_statement's own lifetime, tied to the anvil_document). Never
 * valid after that document is disposed. Dispose with
 * anvil_statement_iterator_dispose once done.
 */
typedef struct anvil_statement_iterator_t *anvil_statement_iterator;

/**
 * @brief Opaque, heapless-scan cursor over a document's own direct includes
 * (`include "...";`, not the whole transitive graph) — see
 * anvil_document_get_includes/anvil_document_iterator_next.
 *
 * Owns only its own scan position, never the documents it yields — those are
 * the caller's own responsibility. A yielded anvil_document is a real, fully
 * usable handle (anvil_document_get_statements, anvil_document_get_attribute*,
 * etc. all work on it normally) but does not own the underlying parse
 * context — it shares that with the document anvil_document_get_includes was
 * called on. Dispose each yielded handle with anvil_dispose once done with
 * it, same as any other anvil_document — safe, since disposing one of these
 * only frees the small handle itself and never touches the shared context
 * (so disposing a yielded handle is fine even while the owning document, or
 * other handles sharing its context, are still in use). Never valid after
 * the owning document is disposed. Dispose the iterator itself with
 * anvil_document_iterator_dispose once done — this does not affect any
 * document handle it already yielded, disposed or not.
 */
typedef struct anvil_document_iterator_t *anvil_document_iterator;

/**
 * @brief Opaque handle to one value.
 *
 * Lifetime is tied to the anvil_document it came from — never valid after
 * that document is disposed. A resolved `$identifier` VarRef is always
 * transparent here: every accessor reports the target's own type/content,
 * never a distinct "this was a reference" type — see anvil_value_get_type.
 */
typedef struct anvil_value_t *anvil_value;

/**
 * @brief Opaque handle to one `@[key]`/`@[key=value]` attribute, attached
 * either to a document's header (module-level) or to an individual
 * statement.
 *
 * Lifetime is tied to the anvil_document it came from — never valid after
 * that document is disposed.
 */
typedef struct anvil_attribute_t *anvil_attribute;

/**
 * @brief Opaque handle to the diagnostic detail behind a document's
 * recorded error, if any - richer than the stable anvil_err_code category
 * alone (a specific message, plus source line/column), pushed the moment
 * the pipeline phase that produced anvil_get_error()'s category actually
 * failed. It also carries the specific reason: anvil_error_get_code() gives
 * the anvl_err_code value and anvil_error_get_name() its symbolic name. Those
 * codes are stable public ABI (see anvil_error_codes.h): a shipped code is
 * never renumbered or reused, new ones are only appended.
 *
 * Lifetime is tied to the anvil_document it came from - never valid after
 * that document is disposed.
 */
typedef struct anvil_error_t *anvil_error;

/**
 * @brief Stable public value-kind enum.
 *
 * Mirrors the internal anvl_value_type categories a caller can actually do
 * something useful with. Two are deliberately absent: VARREF (transparent —
 * see anvil_value, above — an unresolved reference just reports as
 * ANVIL_VALUE_NULL) and the internal NONE placeholder (never a real parsed
 * value's type).
 */
typedef enum {
   ANVIL_VALUE_NULL = 0,
   ANVIL_VALUE_BOOL,
   ANVIL_VALUE_NUMERIC,
   ANVIL_VALUE_STRING,
   ANVIL_VALUE_BLOB,
   ANVIL_VALUE_BARE,
   ANVIL_VALUE_ARRAY,
   ANVIL_VALUE_TUPLE,
   ANVIL_VALUE_OBJECT,
} anvil_value_type;

/**
 * @brief A statement's form (FR-2612-anvl-api-008; Part I 4.2): how it is written. Part I defines the assign and the
 * block form; the other three are AnvilScript kinds, which only a reader of AnvilScript reports (the keywords
 * `vars` and `import` are reserved and make no statement yet).
 */
typedef enum anvil_statement_form {
   ANVIL_STATEMENT_NONE = 0,     // no statement (NULL)
   ANVIL_STATEMENT_ASSIGN,       // name [: base] [@[...]] := value;
   ANVIL_STATEMENT_OBJECT_BLOCK, // name [: base] [@[...]] { ... };
   ANVIL_STATEMENT_VARS,         // AnvilScript
   ANVIL_STATEMENT_IMPORT,       // AnvilScript
   ANVIL_STATEMENT_FUNCTION,     // AnvilScript
} anvil_statement_form;

/**
 * @brief Whether a load follows include declarations (anvil_load_options.includes).
 */
typedef enum anvil_include_mode {
   ANVIL_INCLUDES_DEFAULT = 0, // decided by the entry point: text from memory refuses, a load by path follows
   ANVIL_INCLUDES_REFUSE = 1, // the value of the `bool refuse_includes` that stood in this slot, so true still refuses
   ANVIL_INCLUDES_FOLLOW = 2,
} anvil_include_mode;

/**
 * @brief An include reader, given for one load (anvil_load_options.reader; ANVL Language Specification, section 6.9).
 * With a reader, it is the only way the load reaches an included file.
 *
 * `path` is relative to the root document: as written for a declaration in the root; for one in an included document,
 * the path the reader was given for that document, joined with the declaration's path by the rule of section 6.2
 * (`sub/a.anvl` including `b.anvl` gives `sub/b.anvl`; `a.anvl` including `b.anvl` gives `./b.anvl`); a path that
 * starts with `/` as written. The reader is never given the root's own path. `path_length` is its length; a
 * terminating NUL follows it, and a path holding a NUL is not found without asking the reader.
 *
 * Return true with `*out_bytes` and `*out_length` set to the file's bytes, or false for no such file (the include is
 * then ANVL_ERR_INCLUDE_FILE_NOT_FOUND; a reader refuses a path the same way). `*out_bytes` may be NULL when
 * `*out_length` is 0. The library copies the bytes and never frees them: they stay the reader's, and need to stay valid
 * only until the reader's next call or the end of the load, whichever comes first. `path` is valid only during the call.
 * The reader is called on the loading thread; loads on several threads that share one `user` call it concurrently.
 *
 * A caller's reader's documents are identified by their path with `.` and `..` segments and repeated slashes
 * collapsed, so two spellings of one path are one document; the reader is asked at each declaration. The folder
 * reader's documents are identified by their file, as those from the file system are.
 */
typedef bool (*anvil_include_reader)(void *user, const char *path, size_t path_length, const char **out_bytes,
                                     size_t *out_length);

/**
 * @brief The provided include reader, limited to one folder (anvil_folder_reader_new in anvil_flat.h).
 */
typedef struct anvil_folder_reader_t *anvil_folder_reader;

/**
 * @brief Options for anvil_load_ex and anvil_load_buffer_ex. A zero-initialised struct (with `size` set) loads exactly as
 * the plain entry point does: anvil_load for a path, anvil_load_buffer for text in memory. `size` is the caller's
 * sizeof, so the struct can grow at the end without breaking compiled callers: members beyond `size` read as their
 * defaults.
 */
typedef struct anvil_load_options {
   size_t size; // sizeof(anvil_load_options) as the caller compiled it
   // The most value nodes the fully expanded document may have; 0 means no limit. A `$` reference counts as the value it
   // refers to and a derived statement counts the fields it inherits, as a walker that copied them would visit. A
   // document over the limit fails to resolve with ANVL_ERR_RESOLVER_EXPANSION_LIMIT (4055). See docs/language-reference.md.
   uint64_t max_expanded_nodes;
   // Whether the load follows includes. ANVIL_INCLUDES_DEFAULT (zero, and the value for a caller whose `size` ends
   // before this member) is decided by the entry point: a load by path (anvil_load_ex) follows them, and text from
   // memory (anvil_load_buffer_ex) refuses them. ANVIL_INCLUDES_FOLLOW and ANVIL_INCLUDES_REFUSE replace the default
   // for this load. A value that is none of the three refuses, so an unknown or uninitialised setting never follows. A
   // refused load fails with ANVL_ERR_INCLUDE_REFUSED (4207), reported at the word `include` before anything after it
   // is read, so no path is resolved and no file is opened or looked up, and the result is the same whether the named
   // file exists or not. See the ANVL Language Specification, section 6.8.
   anvil_include_mode includes;
   // The include reader of this load, and the pointer it is given back. NULL (and the value for a caller whose `size` ends
   // before `reader_user`) reads included files from the file system. Giving a reader does not make a load follow
   // includes: while they are refused it is never called.
   anvil_include_reader reader;
   void *reader_user;
} anvil_load_options;

/**
 * @brief A NUMERIC value read as a machine number - see anvil_value_get_numeric.
 *
 * Returned by value (24 bytes, no ownership). Exactly one of `as_int64`/`as_double` is
 * meaningful, and only when `overflowed` is false: `as_int64` when `is_integral`, `as_double`
 * otherwise. The other field is 0.
 */
typedef struct anvil_numeric_t {
   bool is_integral; // the source text had no '.' and no exponent
   bool overflowed;  // doesn't fit the representation below - fall back to anvil_value_get_bytes()
                     // and parse it as a bignum/arbitrary-precision number
   int64_t as_int64; // valid when is_integral && !overflowed
   double as_double; // valid when !is_integral && !overflowed
} anvil_numeric_t;

/**
 * @brief Stable, deliberately small public error category.
 *
 * One category per document-pipeline phase, plus the cross-cutting
 * infrastructure cases. This is the coarse answer; the specific reason is
 * the anvl_err_code (anvil_error_codes.h), reachable through
 * anvil_error_get_code() and anvil_error_get_name(). A category is never
 * numerically tied to a code. Full detail (message text, line/column) is
 * reachable through separate accessors, not this enum.
 */
typedef enum {
   ANVIL_OK = 0,
   ANVIL_ERR_IO,                // couldn't read the source at all
   ANVIL_ERR_HEADER,            // phase 1 - shebang/include/attribute scan
   ANVIL_ERR_INCLUDE,           // phase 2 - include graph loading
   ANVIL_ERR_SYNTAX,            // phase 3 - body/grammar
   ANVIL_ERR_RESOLVE,           // phase 4 - identifier/base/inheritance resolution
   ANVIL_ERR_MEMORY,            // allocation failure
   ANVIL_ERR_INVALID_ARGUMENT,  // bad call into the API itself
} anvil_err_code;

#ifdef __cplusplus
}
#endif
