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
 * anvil_flat.h - Public ABI: flat exported functions for Anvil Native    *
 * ---------------------------------------------------------------------- *
 * Description:                                                          *
 * The guaranteed-universal Anvil Native ABI surface — every function     *
 * here is an independently-callable, individually-documented extern      *
 * symbol, reachable via ordinary FFI from any language (JNI, ctypes,     *
 * N-API, extern "C" linking, P/Invoke) with no extra machinery. A        *
 * vtable convenience layer will mirror this surface later, one entry     *
 * per function here, but this header is never conditional on that layer *
 * existing. See notes/public-api.md for the full design.                *
 * ********************************************************************** */
#pragma once

#include "anvil_types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// The library is built with -fvisibility=hidden (src/sigma/* and other internals must never
// leak into a consumer's global dynamic symbol table -- see notes/symbol-visibility.md); this
// pragma pins every declaration below back to default visibility so the public ABI stays
// exported from libanvil.so/anvil_node.node exactly as before.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

/**
 * @brief Load, scan, include, parse, and resolve a document from a file path.
 * @param filepath Path to the root .anvl/.aml/.amp source file.
 * @return A document handle on success. Also returns a valid, non-NULL
 * handle when a later pipeline phase fails (bad path, syntax error, include
 * or resolve failure) — check anvil_has_errors()/anvil_get_error() to know
 * whether the document actually loaded cleanly. Returns NULL only when the
 * handle itself could not be allocated.
 *
 * Security: a load by path follows include declarations, and they can name any file the process can read. For a file you do
 * not trust, use anvil_load_ex with anvil_load_options.includes set to ANVIL_INCLUDES_REFUSE.
 */
anvil_document anvil_load(const char *filepath);

/**
 * @brief Load, scan, include, parse, and resolve a document from an in-memory
 * buffer, rather than a file path — otherwise identical to anvil_load.
 * @param source The source text. Not required to be NUL-terminated; exactly
 * `length` bytes are read, and nothing beyond it.
 * @param length Length of `source` in bytes.
 * @return Same contract as anvil_load: a non-NULL handle for every failure
 * category (check anvil_has_errors()/anvil_get_error()), NULL only if the
 * handle itself could not be allocated.
 *
 * Includes are refused: a load of text from memory fails with ANVL_ERR_INCLUDE_REFUSED (4207) at the word `include`,
 * and no file is opened or looked up. For text you trust, ask with anvil_load_buffer_ex and
 * anvil_load_options.includes set to ANVIL_INCLUDES_FOLLOW; an include path can name any file the process can read, and
 * a relative one is resolved against the working directory. (ANVL Language Specification, section 6.8.)
 */
anvil_document anvil_load_buffer(const char *source, size_t length);

/**
 * @brief anvil_load with options.
 * @param filepath Path to the root source file.
 * @param opts Options, or NULL for the defaults (exactly anvil_load).
 * @return Same contract as anvil_load.
 */
anvil_document anvil_load_ex(const char *filepath, const anvil_load_options *opts);

/**
 * @brief anvil_load_buffer with options.
 * @param source The source text; exactly `length` bytes are read.
 * @param length Length of `source` in bytes.
 * @param opts Options, or NULL for the defaults (exactly anvil_load_buffer).
 * @return Same contract as anvil_load_buffer.
 */
anvil_document anvil_load_buffer_ex(const char *source, size_t length, const anvil_load_options *opts);

/**
 * @brief The provided include reader: files under one folder, nothing else (ANVL Language Specification, section 6.9).
 *
 * Use it as `opts.reader = anvil_folder_reader_read; opts.reader_user = folder;`. The root document stands at the top of
 * the folder, so each path is read relative to it. Refused, exactly as a file that does not exist: a path that starts
 * with `/`; `..` leading above the folder (`sub/../a.anvl` is fine); a file reached through a symbolic link that leads
 * outside the folder (links are followed first, then checked); anything but a regular file (a directory, a FIFO, a
 * device). A file reached by two spellings is one document, as from the file system.
 *
 * A hard link inside the folder to a file outside it cannot be told from any other file of the folder by its path, and is
 * served. A host that needs that guarantee keeps the folder free of hard links.
 *
 * One folder handle may serve concurrent loads that install it as above. POSIX only.
 * @param folder The folder; resolved once, here.
 * @return The handle, or NULL when `folder` is NULL, is not a directory that can be opened, or memory ran out (and
 * always on a platform without POSIX file calls).
 */
anvil_folder_reader anvil_folder_reader_new(const char *folder);

/**
 * @brief The reader function of a folder reader, an anvil_include_reader. `user` is the anvil_folder_reader.
 *
 * It may be wrapped by a caller's own reader. Called directly or wrapped, the returned bytes belong to the handle and
 * are freed by its next such call or its disposal, so one handle must not be used that way from two threads at once;
 * and a wrapped folder reader identifies documents by path, as any caller's reader does.
 */
bool anvil_folder_reader_read(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length);

/**
 * @brief Release a folder reader. NULL is ignored. No load may still be using it.
 */
void anvil_folder_reader_dispose(anvil_folder_reader folder);

/**
 * @brief Parse a single, standalone value expression (a "Value Fragment")
 * with no enclosing document/statement context — no header, no includes, no
 * top-level statements. Unlike anvil_load/anvil_load_buffer, a '$identifier'
 * VarRef is never supported here, at any nesting depth: there is no
 * identifier map to resolve one against outside a real document.
 * @param text The fragment source text. Not required to be NUL-terminated;
 * exactly `length` bytes are read. A trailing ';' is tolerated but never
 * required; any other trailing content after the value is an error.
 * @param length Length of `text` in bytes.
 * @return Same contract as anvil_load: a non-NULL handle for every failure
 * category (check anvil_has_errors()/anvil_get_error()), NULL only if the
 * handle itself could not be allocated. Use
 * anvil_document_get_fragment_value() to retrieve the parsed value.
 */
anvil_document anvil_parse_value_fragment(const char *text, size_t length);

/**
 * @brief Release a document and everything it owns (every included
 * document, the shared arena, all recorded errors).
 * @param doc The document to dispose. Safe to call with NULL (no-op).
 */
void anvil_dispose(anvil_document doc);

/**
 * @brief Whether any error was recorded while loading this document.
 * @param doc The document to check. NULL returns false.
 */
bool anvil_has_errors(anvil_document doc);

/**
 * @brief The category of the first error recorded while loading this
 * document, if any.
 * @param doc The document to check. NULL returns ANVIL_ERR_INVALID_ARGUMENT.
 * @return ANVIL_OK if anvil_has_errors(doc) is false.
 */
anvil_err_code anvil_get_error(anvil_document doc);

/**
 * @brief The Anvil Native library version string.
 */
const char *anvil_get_version(void);

/**
 * @def ANVL_ABI_LEVEL
 * The public-ABI level of the headers (and core) this was compiled from. A consumer records it at
 * build time as the level it was built for, and checks it at run time against
 * anvil_get_abi_level() and anvil_get_abi_level_min(). It lives in this header, which ships in the
 * release package, and is bumped by hand with every ABI change (scripts/check-abi-level.sh fails
 * when it is not).
 * @def ANVL_ABI_LEVEL_MIN
 * The oldest level a consumer may have been built for and still run on this core; see
 * anvil_get_abi_level_min().
 */
#define ANVL_ABI_LEVEL 6
#define ANVL_ABI_LEVEL_MIN 6

/**
 * @brief The public-ABI level of this core (FR-2612-anvl-api-006).
 * @return ANVL_ABI_LEVEL: a number that rises by exactly 1 per merged change set that changes the
 * public ABI (an export, a public type, enum value or struct member, or documented behaviour a
 * consumer can rely on) and never falls. A consumer compares it with the level it was built
 * against instead of parsing the version string.
 */
uint32_t anvil_get_abi_level(void);

/**
 * @brief The oldest ABI level a consumer may have been built for and still run on this core.
 * @return ANVL_ABI_LEVEL_MIN: it rises only on a change that breaks consumers built for older
 * levels (a removal, or a signature or meaning change), and then equals the level that change
 * lands at. A consumer built for level B runs on this core when
 * anvil_get_abi_level_min() <= B <= anvil_get_abi_level().
 */
uint32_t anvil_get_abi_level_min(void);

/**
 * @brief Whether this build of Anvil Native was compiled with AnvilScript
 * (ASL) support (`WITH_ASL=1`). A compile-time constant, not a runtime
 * toggle — lets a caller tell the two build configurations apart without
 * needing compile-time knowledge of which one it linked against.
 */
bool anvil_is_script_enabled(void);

/**
 * @brief The diagnostic detail behind this document's recorded error, if
 * any — richer than anvil_get_error()'s stable category alone.
 * @param doc The document to check. NULL, or a document with no recorded
 * error, returns NULL.
 */
anvil_error anvil_document_get_error(anvil_document doc);

/**
 * @brief Same category anvil_get_error(doc) would report — provided here
 * too so a caller holding only the anvil_error handle never needs the
 * document back to know it.
 * @param err The error to check. NULL returns ANVIL_OK.
 */
anvil_err_code anvil_error_get_category(anvil_error err);

/**
 * @brief A specific, human-readable message for this error, copied into a
 * caller-supplied buffer. Same buffer-sizing convention as
 * anvil_statement_get_name. Empty (returns 0) when the failure category has
 * no meaningful message beyond its category (e.g. ANVIL_ERR_IO).
 * @param err The error to read. NULL writes nothing and returns 0.
 */
size_t anvil_error_get_message(anvil_error err, char *buf, size_t buflen);

/**
 * @brief The 1-based source line this error was recorded at.
 * @param err The error to check. NULL, or a category with no meaningful
 * source position (e.g. ANVIL_ERR_IO), returns 0.
 */
size_t anvil_error_get_line(anvil_error err);

/**
 * @brief The 1-based source column this error was recorded at, same
 * contract as anvil_error_get_line.
 */
size_t anvil_error_get_column(anvil_error err);

/**
 * @brief The specific reason for this error: its anvl_err_code (anvil_error_codes.h), for example
 * ANVL_ERR_RESOLVER_REFERENCE_CYCLE (4054). Stable public ABI: a shipped code keeps its number for
 * ever, and new codes are only appended. ANVL_ERR_NONE (0) when no specific reason was recorded for
 * the failure.
 * @param err The error to read. NULL returns ANVL_ERR_NONE.
 */
anvl_err_code anvil_error_get_code(anvil_error err);

/**
 * @brief The symbolic name of this error's code, exactly the enum identifier: "ANVL_ERR_NONE" when no
 * specific reason was recorded. Same buffer-sizing convention as anvil_error_get_message: the full
 * length is returned whatever the buffer size, and the text is copied NUL-terminated up to buflen - 1
 * bytes.
 * @param err The error to read. NULL writes an empty string and returns 0.
 */
size_t anvil_error_get_name(anvil_error err, char *buf, size_t buflen);

/**
 * @brief The document this error occurred in, as the path it was opened by: the including document's
 * directory, a `/`, and the include string as written (not normalised), so a document in `sub/` that
 * includes `"../x.anvl"` is `<root dir>/sub/../x.anvl`. Empty when the error is in the root document
 * (or has no document, e.g. an unreadable root file). The line and column of this error are positions
 * inside that document. Same buffer-sizing convention as anvil_error_get_message: the full length is
 * returned whatever the buffer size, and the text is copied NUL-terminated up to buflen - 1 bytes.
 * @param err The error to read. NULL writes an empty string and returns 0.
 */
size_t anvil_error_get_source(anvil_error err, char *buf, size_t buflen);

/**
 * @brief Look up a top-level statement by name.
 * @param doc The document to search.
 * @param name The statement's declared name.
 * @return The statement handle, or NULL if doc/name is NULL, doc failed to
 * load, or no top-level statement has that name. A load that failed finds nothing, whatever phase failed; the statements
 * captured before the error stay available through anvil_document_get_statements.
 */
anvil_statement anvil_document_find_statement(anvil_document doc, const char *name);

/**
 * @brief A heapless cursor over this document's own top-level statements, in
 * declaration order (never descending into nested/included documents' own
 * statements) — backed by Sigma's Query/sc_queryable mechanism over
 * `module_document->body` (an farray), not a hand-rolled scan.
 * @param doc The document to iterate. A document whose body parse failed
 * partway still has a real (if partial or empty) body to iterate — the
 * pipeline freezes whatever was captured before the failure rather than
 * discarding it — so this only returns NULL for `doc` itself being NULL or
 * never having reached body-parsing at all, never for a mid-parse failure.
 * @return The iterator handle, or NULL as described above. Dispose with
 * anvil_statement_iterator_dispose once done — never valid after `doc`
 * itself is disposed.
 */
anvil_statement_iterator anvil_document_get_statements(anvil_document doc);

/**
 * @brief Pull the next statement from an iterator, in order.
 * @param it The iterator to advance (mutated in place).
 * @param out_stmt Set to the next statement on success; untouched otherwise.
 * @return true if a statement was yielded; false once exhausted, or if
 * it/out_stmt is NULL.
 */
bool anvil_statement_iterator_next(anvil_statement_iterator it, anvil_statement *out_stmt);

/**
 * @brief Release an iterator. Safe to call with NULL (no-op). Does not
 * affect the document it was created from.
 */
void anvil_statement_iterator_dispose(anvil_statement_iterator it);

/**
 * @brief A heapless cursor over this document's own direct includes
 * (`include "...";`), in declaration order — never the whole transitive
 * include graph; call this again on a yielded document to walk further.
 * Backed by Sigma's Query/sc_queryable mechanism over
 * `module_document->header->includes`, not a hand-rolled scan.
 * @param doc The document to iterate.
 * @return The iterator handle, or NULL if doc is NULL or invalid. A document
 * with zero includes still yields a real, immediately-exhausted iterator, not
 * NULL — NULL is reserved for `doc` itself being unusable. Dispose with
 * anvil_document_iterator_dispose once done — never valid after `doc` itself
 * is disposed.
 */
anvil_document_iterator anvil_document_get_includes(anvil_document doc);

/**
 * @brief Pull the next included document from an iterator, in order.
 * @param it The iterator to advance (mutated in place).
 * @param out_doc Set to the next document on success; untouched otherwise.
 * The yielded handle is a real, fully usable anvil_document — every other
 * accessor works on it normally — but it shares its underlying parse context
 * with the document anvil_document_get_includes was called on. Dispose it
 * with anvil_dispose once done, same as any other anvil_document (see
 * anvil_document_iterator's own doc comment for why that's safe here).
 * @return true if a document was yielded; false once exhausted, or if
 * it/out_doc is NULL.
 */
bool anvil_document_iterator_next(anvil_document_iterator it, anvil_document *out_doc);

/**
 * @brief Release an iterator. Safe to call with NULL (no-op). Does not
 * affect the document it was created from, or any document it yielded
 * (disposed or not) — those follow their own, separate anvil_dispose calls.
 */
void anvil_document_iterator_dispose(anvil_document_iterator it);

/**
 * @brief A statement's own value.
 * @param stmt The statement to read.
 * @return The value handle, or NULL if stmt is NULL. A bare anonymous
 * block statement ('ident { ... };') reports an ANVIL_VALUE_OBJECT value
 * here, like an ASSIGN statement with an object value ('ident := { ... };'),
 * so this accessor cannot tell the two forms apart. They are not the same
 * statement elsewhere: the block form is an anonymous, read-only block. It
 * cannot be a base (inheriting from it is ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS,
 * 4052). A '$ident' reference to it resolves like any other statement,
 * because a reference is a read. See the language reference, section 3.
 */
anvil_value anvil_statement_get_value(anvil_statement stmt);

/**
 * @brief A statement's declared name, copied into a caller-supplied buffer.
 * @param stmt The statement to read. NULL writes nothing and returns 0.
 * @param buf Destination buffer, or NULL to only query the required length.
 * @param buflen Size of buf in bytes, including room for the NUL terminator.
 * @return The full name length (excluding NUL), regardless of buflen — call
 * once with buf NULL/buflen 0 to size a buffer, matching snprintf's
 * convention. If buf is non-NULL, the copy is NUL-terminated and truncated
 * to fit buflen if the name doesn't fit (compare the return value against
 * buflen to detect truncation).
 */
size_t anvil_statement_get_name(anvil_statement stmt, char *buf, size_t buflen);

/**
 * @brief A value's kind. Transparent through a resolved $identifier VarRef
 * — reports the target's own type, never a distinct "this was a reference"
 * kind. An unresolved VarRef (missing target, or a plain chain cycle such as
 * `a := $b; b := $a;`) reports as ANVIL_VALUE_NULL. A reference that leads back
 * to a container holding it never gets here: the load fails with
 * ANVL_ERR_RESOLVER_REFERENCE_CYCLE (4054), so a walk through this accessor ends.
 * @param val The value to check. NULL returns ANVIL_VALUE_NULL.
 */
anvil_value_type anvil_value_get_type(anvil_value val);

/**
 * @brief The exact bytes of a scalar value's source span, copied into a caller-supplied buffer -
 * the primitive every other reader is a view of. Uninterpreted: a STRING's escape sequences are
 * left as written (`a\nb` is four bytes, not three), a BLOB's content comes back byte for byte
 * (it may hold NUL or non-UTF-8 data), and a NUMERIC/BOOL/BARE/`null` is its literal text.
 * Transparent through a resolved VarRef, same as anvil_value_get_type.
 *
 * Defined for the scalar kinds only (NULL, BOOL, NUMERIC, STRING, BLOB, BARE). An
 * ARRAY/TUPLE/OBJECT reports 0: its source span is pre-resolution text (inherited fields and
 * `$` references are not in it), which would misrepresent the value. An empty STRING or BLOB also
 * reports 0 - use anvil_value_get_type to tell the cases apart.
 * @param val The value to read. NULL, an unresolved VarRef or a non-scalar writes nothing and returns 0.
 * @param buf Destination buffer, or NULL to only query the required length.
 * @param buflen Size of buf in bytes. Unlike anvil_value_get_text no NUL terminator is written and
 * none is counted - the returned length is the contract, since a blob may contain NUL.
 * @return The full length in bytes, even when buflen is smaller (then only buflen bytes are copied).
 */
size_t anvil_value_get_bytes(anvil_value val, void *buf, size_t buflen);

/**
 * @brief A BLOB's tag - the `date` in `@date\`2026-07-07\`` - copied into a caller-supplied buffer.
 * The tag is not part of the content (anvil_value_get_bytes returns only what is between the
 * backticks), so this is the only way to read it. A tag is an identifier of at most 31 bytes, so
 * it uses the text buffer convention, like anvil_statement_get_name.
 * Transparent through a resolved VarRef, same as anvil_value_get_type.
 * @param val The value to read. NULL, an untagged blob, and every kind other than BLOB write
 * nothing and return 0 (a tag is never empty, so 0 unambiguously means "no tag").
 * @param buf Destination buffer, or NULL to only query the required length.
 * @param buflen Size of buf in bytes, including room for the NUL terminator.
 * @return The full tag length (excluding NUL), even when buflen is smaller.
 */
size_t anvil_value_get_blob_tag(anvil_value val, char *buf, size_t buflen);

/**
 * @brief A scalar value's text, copied into a caller-supplied buffer - the string view of a value.
 * Transparent through a resolved VarRef, same as anvil_value_get_type.
 *
 * Prefer anvil_value_get_bytes for anything that isn't a string: it is the exact, uninterpreted
 * span for every scalar kind. This function stays total (any kind returns something) so a C caller
 * never mistakes a misuse for an empty string; for the scalar kinds other than STRING its text is
 * just those same raw bytes plus a NUL terminator. (Unlike get_bytes it also returns the raw source
 * span of an ARRAY/TUPLE/OBJECT, which is rarely what you want.)
 *
 * For ANVIL_VALUE_STRING specifically, this resolves escape sequences
 * (\n, \t, \r, \\, \") to their real byte values first — an unrecognized
 * escape (backslash followed by anything else) passes both characters
 * through unchanged, deterministic either way. Every other kind (including
 * ARRAY/TUPLE/OBJECT) returns its raw source span as-is, unprocessed.
 * @param val The value to read. NULL writes nothing and returns 0.
 * @param buf Destination buffer, or NULL to only query the required length.
 * @param buflen Size of buf in bytes, including room for the NUL terminator.
 * @return The full text length (excluding NUL), same buffer-sizing
 * convention as anvil_statement_get_name.
 */
size_t anvil_value_get_text(anvil_value val, char *buf, size_t buflen);

/**
 * @brief A NUMERIC value as a machine number, without the precision loss of routing it through
 * a double. Alongside the raw-span readers, not instead of them: anvil_value_get_bytes is the
 * escape hatch for a value that doesn't fit.
 *
 * Integral text (no '.' and no exponent, e.g. `9007199254740993`, which a double cannot hold)
 * is read exactly as an int64_t; anything else is read with strtod as a double.
 * `overflowed` is set when the value doesn't fit: an integral literal outside int64_t, or a
 * decimal/exponent literal whose magnitude overflows a double (`1e+999`). Underflow of a tiny
 * exponent to zero is not reported. In both cases `anvil_value_get_bytes` still has the exact text
 * (ASCII) for a binding to parse as a bignum.
 *
 * Transparent through a resolved VarRef, like every other accessor.
 * @param val The value to read. NULL, an unresolved VarRef, or any kind other than NUMERIC
 * returns `{is_integral = false, overflowed = true}` - nothing valid to read.
 */
anvil_numeric_t anvil_value_get_numeric(anvil_value val);

/**
 * @brief Element count for an ARRAY/TUPLE, or statement count for an
 * OBJECT. Transparent through a resolved VarRef.
 * @param val The value to check. NULL, or anything else, returns 0.
 */
size_t anvil_value_get_count(anvil_value val);

/**
 * @brief The element at `index` of an ARRAY/TUPLE. Transparent through a
 * resolved VarRef.
 * @param val The array/tuple to index.
 * @param index Zero-based element index.
 * @return The element's value handle, or NULL if val isn't an ARRAY/TUPLE
 * or index is out of bounds.
 */
anvil_value anvil_value_get_element(anvil_value val, size_t index);

/**
 * @brief The statement at `index` of an OBJECT's nested field list.
 * Transparent through a resolved VarRef.
 * @param val The object to index.
 * @param index Zero-based statement index.
 * @return The statement handle, or NULL if val isn't an OBJECT or index is
 * out of bounds.
 */
anvil_statement anvil_value_get_statement(anvil_value val, size_t index);

/**
 * @brief The statement named `key` in an OBJECT's nested field list.
 * Transparent through a resolved VarRef. Mirrors
 * anvil_document_find_statement's by-name-lookup contract, one level down —
 * the missing sibling to anvil_value_get_statement's positional access, the
 * same get/find pairing anvil_document_get_attribute/find_attribute already
 * has. One difference: it scans an object value's own fields, so on a value taken
 * from the captured statements of a failed document it still answers for that
 * object's fields. That is deliberate: the captured content is exposed data, and
 * only the document-level name lookup is closed on a failed load.
 * @param val The object to search.
 * @param key The field's declared name.
 * @return The statement handle, or NULL if val isn't an OBJECT, val/key is
 * NULL, or no field has that name.
 */
anvil_statement anvil_value_find_statement(anvil_value val, const char *key);

/**
 * @brief Whether two value handles denote the same resolved value of the same loaded document: the
 * identity a walker needs to memoise a shared `$` target. Two references to one target are the same
 * value, and so is each of them with the target's own handle; a reference to a reference, a scalar
 * target and a field inherited from a base resolve the same way (the inherited field is one value in
 * the base and in every derived object). Transparent through a resolved VarRef, like every other
 * value reader. Equal but distinct values (`a := 5; b := 5;`) are not the same, nor are values of two
 * documents, including two loads of the same text. O(1); never fails and allocates nothing.
 * @param a First handle. NULL gives false.
 * @param b Second handle. NULL gives false.
 * @return true when both denote the same resolved value. A handle is the same as itself, even an
 * unresolved reference (which has no id); two different unresolved references are not the same.
 * Both handles must belong to documents that are still loaded, the same rule as every accessor.
 */
bool anvil_value_same_as(anvil_value a, anvil_value b);

/**
 * @brief An opaque 64-bit identity of the resolved value a handle denotes, for keying a hash table
 * in a memoising walk. Two handles of one load have equal ids exactly when anvil_value_same_as is
 * true, and ids of values of different live documents differ. Stable while the document lives.
 * The number is a keyed scramble of the value's identity, not an address: it carries no meaning, is
 * not dense or ordered, and is different on every run of the process. Never store one, compare one
 * across processes, send one back as a handle, or compute with one; use it only as a key within the
 * life of the document it came from. (A host may still pass one to an untrusted client: it reveals
 * no address.) Transparent through a resolved VarRef. Thread safe.
 * @param val The handle. NULL, or an unresolved reference (no value to identify) gives false.
 * @param out Receives the id. Written only when true is returned. NULL gives false.
 * @return true when `val` denotes a value and *out was written.
 */
bool anvil_value_get_id(anvil_value val, uint64_t *out);

/**
 * @brief The value parsed by anvil_parse_value_fragment.
 * @param doc The document to read. NULL, a document from anvil_load/
 * anvil_load_buffer (never a fragment), or a fragment that failed to parse
 * all return NULL.
 */
anvil_value anvil_document_get_fragment_value(anvil_document doc);

/**
 * @brief Module-level (`doc->header`) attribute count.
 * @param doc The document to check. NULL returns 0.
 */
size_t anvil_document_get_attribute_count(anvil_document doc);

/**
 * @brief The module-level attribute at `index`.
 * @param doc The document to index.
 * @param index Zero-based attribute index.
 * @return The attribute handle, or NULL if doc is NULL or index is out of
 * bounds.
 */
anvil_attribute anvil_document_get_attribute(anvil_document doc, size_t index);

/**
 * @brief The module-level attribute named `key`, if any.
 * @param doc The document to search.
 * @param key The attribute's key.
 * @return The attribute handle, or NULL if not found.
 */
anvil_attribute anvil_document_find_attribute(anvil_document doc, const char *key);

/**
 * @brief The path a document was loaded from, as registered with its context: the file path
 * for anvil_load (and for each resolved include), a fixed placeholder label for
 * anvil_load_buffer. Lets a consumer name the document a diagnostic came from.
 * @param doc The document to read. NULL writes nothing and returns 0.
 * @param buf Destination buffer, or NULL to only query the required length.
 * @param buflen Size of buf in bytes, including room for the NUL terminator.
 * @return The full path length (excluding NUL), regardless of buflen - same
 * snprintf-style convention as anvil_statement_get_name.
 */
size_t anvil_document_get_path(anvil_document doc, char *buf, size_t buflen);

/**
 * @brief The number of a statement's attributes: those it writes, in the order written, and, for a based statement,
 * then each attribute of its base whose key it does not write (Part I 9.1; ABI level 6). An inherited one is told
 * apart by anvil_statement_get_attribute_from.
 * @param stmt The statement to check. NULL returns 0.
 */
size_t anvil_statement_get_attribute_count(anvil_statement stmt);

/**
 * @brief The statement attribute at `index`, over the statement's own and then its inherited ones.
 * @param stmt The statement to index.
 * @param index Zero-based attribute index.
 * @return The attribute handle, or NULL if stmt is NULL or index is out of
 * bounds.
 */
anvil_attribute anvil_statement_get_attribute(anvil_statement stmt, size_t index);

/**
 * @brief The statement attribute named `key`, if any: the statement's own, else the one it inherits.
 * @param stmt The statement to search.
 * @param key The attribute's key.
 * @return The attribute handle, or NULL if not found.
 */
anvil_attribute anvil_statement_find_attribute(anvil_statement stmt, const char *key);

/**
 * @brief The provenance of a statement attribute (FR-2612-anvl-spec-007, Part I 9.1): the name of the statement
 * that writes it, when the statement inherits it from its base. For an attribute the statement writes itself the
 * result is empty. In a chain of bases the nearest statement that writes the key is named. Same buffer-sizing
 * convention as anvil_statement_get_name.
 * @param stmt The statement the attribute was read from. NULL writes an empty string and returns 0.
 * @param attr An attribute of stmt, from anvil_statement_get_attribute or anvil_statement_find_attribute. NULL,
 * or an attribute that is not one of stmt's, writes an empty string and returns 0.
 * @param buf Destination buffer, or NULL to only query the length.
 * @param buflen Size of buf in bytes, including room for the NUL terminator.
 * @return The full length of the name, excluding the NUL; 0 for an attribute the statement writes.
 */
size_t anvil_statement_get_attribute_from(anvil_statement stmt, anvil_attribute attr, char *buf, size_t buflen);

/**
 * @brief A statement's form (FR-2612-anvl-api-008): assign, block, or an AnvilScript kind. An inherited member
 * reports the form it is written in.
 * @param stmt The statement. NULL returns ANVIL_STATEMENT_NONE.
 */
anvil_statement_form anvil_statement_get_form(anvil_statement stmt);

/**
 * @brief The name of a statement's base as written (`b : a` gives "a"), empty when it has none. Same
 * buffer-sizing convention as anvil_statement_get_name. A base that no document supplies is still reported, on
 * the statements of a failed load.
 * @param stmt The statement. NULL writes an empty string and returns 0.
 * @param buf Destination buffer, or NULL to only query the length.
 * @param buflen Size of buf in bytes, including room for the NUL terminator.
 * @return The full length of the name, excluding the NUL; 0 when the statement has no base.
 */
size_t anvil_statement_get_base(anvil_statement stmt, char *buf, size_t buflen);

/**
 * @brief Where a statement's base name is written: the offset of its first byte and its length, in the source of
 * the statement (anvil_statement_get_source).
 * @param stmt The statement. NULL or a statement without a base writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the source; may be NULL.
 * @param out_length Receives the length in bytes; may be NULL.
 * @return true when the span was found.
 */
bool anvil_statement_get_base_span(anvil_statement stmt, size_t *out_offset, size_t *out_length);

/**
 * @brief Where a statement's base name starts: byte offset, line and column, as anvil_value_get_position.
 * @param stmt The statement. NULL or a statement without a base writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the source (0-based); may be NULL.
 * @param out_line Receives the 1-based line; may be NULL.
 * @param out_column Receives the 1-based column, in bytes; may be NULL.
 * @return true when the position was found.
 */
bool anvil_statement_get_base_position(anvil_statement stmt, size_t *out_offset, size_t *out_line, size_t *out_column);

/**
 * @brief An attribute's key, copied into a caller-supplied buffer. Same
 * buffer-sizing convention as anvil_statement_get_name.
 * @param attr The attribute to read. NULL writes nothing and returns 0.
 */
size_t anvil_attribute_get_key(anvil_attribute attr, char *buf, size_t buflen);

/**
 * @brief An attribute's value, copied into a caller-supplied buffer. Same
 * buffer-sizing convention as anvil_statement_get_name. A flag attribute
 * (`@[active]`, no `=value`) has no value — returns 0.
 * @param attr The attribute to read. NULL writes nothing and returns 0.
 */
size_t anvil_attribute_get_value(anvil_attribute attr, char *buf, size_t buflen);

/**
 * @brief An attribute's value read AS A VALUE, so the whole value API applies unchanged:
 * anvil_value_get_type (STRING / BARE / NUMERIC / BOOL / NULL), anvil_value_get_text (escapes
 * resolved, delimiters stripped: `@[status="done"]` reads as `done`), anvil_value_get_numeric and
 * anvil_value_get_bytes. anvil_attribute_get_value is the raw-source-text reader and stays
 * unchanged (it still returns `"done"` with its quotes).
 *
 * A value the scalar grammar does not accept as a whole (for example `@[range=1..5]` or
 * `@[x=1 2]`) is exposed as a BARE value of its raw text, trimmed: reading it never fails and the
 * document still loads. Like every string, the text may contain NUL bytes: use the returned length.
 * @param attr The attribute to read. NULL returns NULL.
 * @return The value handle, or NULL for a flag attribute (`@[active]`, no `=value`). It lives as
 * long as the document the attribute came from; never dispose it.
 */
anvil_value anvil_attribute_get_value_handle(anvil_attribute attr);

/**
 * @name Source positions (FR-2612-anvl-api-005)
 * Where a value, a statement or an attribute is written in its source text. All of them follow one
 * convention, the one the AnvilScript body positions use too:
 * - an offset is a count of bytes from the start of the document's source (0 is its first byte);
 * - a line is 1-based, and only LF (`\n`) starts a new line: a bare CR (`\r`) is an ordinary byte, the CR of
 *   a CRLF line end is the last byte of its line, and there is no UTF-8 or BOM awareness;
 * - a column is 1-based and counts bytes since the previous LF, so a tab is one column and a two-byte
 *   character is two. This is exactly how anvil_error_get_line and anvil_error_get_column count.
 *
 * A span covers the token as written, whatever the document's dialect:
 * - a string, from its opening quote through its closing quote (`"hi"`);
 * - a blob, from its `@` (the tag's own, or the `@` of an untagged counted blob) through its closing backtick;
 *   a blob with no tag and no count starts at its opening backtick. A counted blob (`@tag#3` and a backtick)
 *   spans the whole of `@tag#3`, the payload and the closing backtick;
 * - an array or tuple, from its opening bracket to its closing one, and an object (written `:= { ... }` or as a
 *   block form), from `{` through `}`;
 * - a reference, from `$` through the end of the name;
 * - every other scalar (a number, `true`, `false`, `null`, a bare word), its own text;
 * - a statement, from the first byte of its name through the end of its value, or through the `}` of a block
 *   form; the `;` is not part of it, and its base and attributes lie inside it;
 * - an attribute, from its key through the end of its value (a flag attribute: the key alone; a quoted value:
 *   through the closing quote).
 *
 * A node has one position: an inherited field is the base statement's own node, so it reports where its text is
 * written (the base, possibly in another document), never the deriving statement. The deriving statement's own
 * position is the other location.
 *
 * Nothing is paid until a position is asked for: no parse or load step records one, and a node does not grow.
 * Offsets come from the text already held; the first line or column request in a document builds that
 * document's line index (the offset of each LF), kept until the document is disposed, and later requests are a
 * binary search. Like every handle of a document, these calls are not synchronised: do not use handles of one
 * document from several threads at once (build the index with one call first, or serialise the calls).
 *
 * A fragment (anvil_parse_value_fragment) is its own source: its offsets are relative to the fragment text.
 * @{
 */

/**
 * @brief Where a value's text lies in its source: the offset of its first byte and its length in bytes. The
 * span is the token as written (see "Source positions"), so a string is reported with its quotes, a blob with
 * its tag and backticks, and a collection from bracket to bracket.
 *
 * A reference handle (`$name`) reports the reference's own site, `$` through the end of the name, never its
 * target: use anvil_value_get_target_position for the target. Unlike the other value getters it does not see
 * through a resolved reference. An element or field of a collection reports where it is written.
 * @param val The value. NULL, or a placeholder with no text, writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the value's source; may be NULL.
 * @param out_length Receives the length in bytes; may be NULL.
 * @return true when the span was found (the out parameters were written).
 */
bool anvil_value_get_span(anvil_value val, size_t *out_offset, size_t *out_length);

/**
 * @brief Where a value starts: byte offset, line and column, counted as described in "Source positions". The
 * start of the span anvil_value_get_span reports. A reference handle reports its own `$` (the reference site),
 * not its target.
 * @param val The value. NULL or a value with no text writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the value's source (0-based); may be NULL.
 * @param out_line Receives the 1-based line; may be NULL.
 * @param out_column Receives the 1-based column, in bytes; may be NULL.
 * @return true when the position was found. The first call for a document builds its line index, so it can
 * fail (returning false, with nothing written) only on an allocation failure.
 */
bool anvil_value_get_position(anvil_value val, size_t *out_offset, size_t *out_line, size_t *out_column);

/**
 * @brief The document a value is written in, as anvil_error_get_source names a document: empty for the root
 * document, otherwise the path it was opened by (the including document's directory, a `/`, and the include
 * string as written, not normalised). A value inherited from a base in another document, and a value of an
 * included document, report that document. A fragment is its own root: empty. Same buffer-sizing convention
 * as anvil_error_get_message: the full length is returned whatever the buffer size, and the text is copied
 * NUL-terminated up to buflen - 1 bytes. The offset and line of anvil_value_get_position count from the start
 * of this source.
 * @param val The value. NULL, or a value with no text, writes an empty string and returns 0.
 * @param buf Destination buffer, or NULL to only query the length.
 * @param buflen Size of buf in bytes, with room for the NUL terminator.
 * @return The full length of the source name, excluding the NUL.
 */
size_t anvil_value_get_source(anvil_value val, char *buf, size_t buflen);

/**
 * @brief Where the value a reference points at is written: for a `$name` handle that resolved, the position
 * (offset, line, column, as anvil_value_get_position) of the target statement's value, which may be in another
 * document (see anvil_value_get_target_source). A chain of references (`a := $b; b := $c;`) gives the end of
 * the chain, the value the reference denotes everywhere else in the API. For any value that is not a reference
 * it gives the same result as anvil_value_get_position.
 * @param val The value. NULL, a value with no text, or a reference with no target (the name is not declared,
 * or the reference does not end in a value) writes nothing and returns false.
 * @param out_offset Receives the byte offset in the target's source; may be NULL.
 * @param out_line Receives the 1-based line; may be NULL.
 * @param out_column Receives the 1-based column, in bytes; may be NULL.
 * @return true when the position was found.
 */
bool anvil_value_get_target_position(anvil_value val, size_t *out_offset, size_t *out_line, size_t *out_column);

/**
 * @brief The document the target of a reference is written in, with the conventions of
 * anvil_value_get_source. For a value that is not a reference it is the same as anvil_value_get_source.
 * @param val The value. NULL, a value with no text, or a reference with no target writes an empty string and
 * returns 0.
 * @param buf Destination buffer, or NULL to only query the length.
 * @param buflen Size of buf in bytes, with room for the NUL terminator.
 * @return The full length of the source name, excluding the NUL.
 */
size_t anvil_value_get_target_source(anvil_value val, char *buf, size_t buflen);

/**
 * @brief Where a statement lies in its source: the offset of the first byte of its name and the length through
 * the end of its value, or through the `}` of a block form, excluding the `;`. Its base and attributes lie
 * inside the span.
 * @param stmt The statement. NULL writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the statement's source; may be NULL.
 * @param out_length Receives the length in bytes; may be NULL.
 * @return true when the span was found.
 */
bool anvil_statement_get_span(anvil_statement stmt, size_t *out_offset, size_t *out_length);

/**
 * @brief Where a statement starts (the first byte of its name): byte offset, line and column, as
 * anvil_value_get_position.
 * @param stmt The statement. NULL writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the statement's source (0-based); may be NULL.
 * @param out_line Receives the 1-based line; may be NULL.
 * @param out_column Receives the 1-based column, in bytes; may be NULL.
 * @return true when the position was found.
 */
bool anvil_statement_get_position(anvil_statement stmt, size_t *out_offset, size_t *out_line, size_t *out_column);

/**
 * @brief The document a statement is written in, with the conventions of anvil_value_get_source: empty for the
 * root, otherwise its include path. A statement a derived object inherits is reported where it is written.
 * @param stmt The statement. NULL writes an empty string and returns 0.
 * @param buf Destination buffer, or NULL to only query the length.
 * @param buflen Size of buf in bytes, with room for the NUL terminator.
 * @return The full length of the source name, excluding the NUL.
 */
size_t anvil_statement_get_source(anvil_statement stmt, char *buf, size_t buflen);

/**
 * @brief Where an attribute lies in its source: the offset of the first byte of its key and the length through
 * the end of its value (a flag attribute: through the end of the key; a quoted value includes its closing
 * quote). Document-level attributes are reported too.
 * @param attr The attribute. NULL writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the attribute's source; may be NULL.
 * @param out_length Receives the length in bytes; may be NULL.
 * @return true when the span was found.
 */
bool anvil_attribute_get_span(anvil_attribute attr, size_t *out_offset, size_t *out_length);

/**
 * @brief Where an attribute starts (the first byte of its key): byte offset, line and column, as
 * anvil_value_get_position.
 * @param attr The attribute. NULL writes nothing and returns false.
 * @param out_offset Receives the byte offset from the start of the attribute's source (0-based); may be NULL.
 * @param out_line Receives the 1-based line; may be NULL.
 * @param out_column Receives the 1-based column, in bytes; may be NULL.
 * @return true when the position was found.
 */
bool anvil_attribute_get_position(anvil_attribute attr, size_t *out_offset, size_t *out_line, size_t *out_column);

/**
 * @brief The document an attribute is written in, with the conventions of anvil_value_get_source.
 * @param attr The attribute. NULL writes an empty string and returns 0.
 * @param buf Destination buffer, or NULL to only query the length.
 * @param buflen Size of buf in bytes, with room for the NUL terminator.
 * @return The full length of the source name, excluding the NUL.
 */
size_t anvil_attribute_get_source(anvil_attribute attr, char *buf, size_t buflen);

/** @} */

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#ifdef __cplusplus
}
#endif
