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
 * internal/source.h - Source API for Anvil                                *
 * ----------------------------------------------------------------------- *
 * Author: BadKraft                                                        *
 * Created: 2026-07-13                                                     *
 * File: include/internal/source.h                                         *
 * ----------------------------------------------------------------------- *
 * Description:                                                            *
 * This header defines the source API for Anvil.                           *
 * *********************************************************************** */
#pragma once

#include "anvil.h"
#include <assert.h>
#include <stdint.h>
#include "std.h"
#include "internal/module.h"
// -----------------------------------------------------------------
#include <sigma/list.h>
#include <sigma/types.h>
#include <system_alloc.h>
#include <sigma/strings.h>

/* ----------------------------------------------------------------- *
 * Source structure                                                        *
 * ----------------------------------------------------------------- */
struct anvl_source_t {
   // anvl_err_code err_code; (why would we have this here ... ???)

   // farray-compatible buffer structure
   struct {
      void *bucket; // pointer to first element (raw bytes)
      void *block;  // start of the allocation that holds the head and the text (FR-2612-anvl-api-005): the pointer valgrind and a leak check see
   } buffer;

   // metadata for source content
   usize length; // length of the buffer in bytes
   anvl_dialect dialect;
   usize stride; // size of each element in bytes (1 for byte arrays)
   usize pos;
   usize line;
   usize col;
   uint64_t hash;    // FNV-1a 64-bit content hash; 0 = no content loaded
   bool has_shebang; // true when the source begins with a #! dialect directive
   // The parser's nesting depth: array, tuple and object levels it is inside right now (BR-2611-anvl-parser-002).
   // 32 bits on purpose, in the padding after has_shebang: the struct keeps its size and `owner` its offset (a 64-bit
   // counter moved `owner` and made parse_mixed_refs 1.21x slower: v0.14.1-rc vs this layout, bench/compare.sh).
   uint32_t nest_depth;
   module_document owner; // the document registered with this source, NULL until
                          // mod_ctx_register_doc (and again after it is unregistered). This is
                          // how Source.* reaches its document and context: there is no global
                          // lookup (BR-2610-anvl-registry-001).
};

/* The head in front of every source's text (FR-2612-anvl-api-005). A slice's `data` is the address of the text, so
 * this is how a node reaches its source without a pointer of its own: the source (hence its document and context)
 * and the lazily built line index of the public position getters. On a 64-bit target the head is 64 bytes (52 on a
 * 32-bit one). Its size is a multiple of 16, so the text keeps the allocation's 16-byte alignment on 64-bit; text needs
 * no alignment. The padding is a layout choice for speed, not data: see notes/positions.md, "Speed".
 *
 * INVARIANT: every `anvl_slice.data` that can reach the public position getters is the text of a source made by
 * Source.from_buffer, the only allocator of a text, so the head sits right before it. A node whose text.data is some
 * other address (for example the static "1" of the AnvilScript sugar literal, src/asl/asl_body_parser.c) has no head
 * and must never be handed to a public handle. Debug builds check a magic word in the head. */
#define ANVL_SOURCE_HEAD_MAGIC 0x414e564cu /* "ANVL" */
typedef struct anvl_source_head_t {
   anvl_source src;
   usize *lf;         // byte offset of every LF in the text, ascending; NULL until a position is first asked for
   usize lf_count;    // entries in lf
   uint32_t built;    // 1 once the index is built (even for a text with no LF)
   uint32_t magic;    // ANVL_SOURCE_HEAD_MAGIC
   uint8_t pad[32];   // layout: see notes/positions.md, "Speed"
} anvl_source_head;
#define ANVL_SOURCE_HEAD_SIZE ((usize)sizeof(anvl_source_head))

static inline anvl_source_head *anvl_source_head_of(const char *data) {
   anvl_source_head *head = (anvl_source_head *)(void *)((char *)data - ANVL_SOURCE_HEAD_SIZE);
   assert(head->magic == ANVL_SOURCE_HEAD_MAGIC && "anvl_source_head_of: not the text of a source (see the invariant above)");
   return head;
}

/**
 * @brief Where a pointer into a source's text is: its byte offset and its 1-based line and column (bytes since the
 * previous LF), counted exactly as the parser counts an error position.
 * @param data The text a slice's `data` names (its first byte).
 * @param p A pointer into that text, or one past its end.
 * @details Builds the source's line index on the first call and keeps it until the source is disposed; later calls
 * are a binary search. False (nothing written) when the text is not a source's or on allocation failure.
 */
bool anvl_source_locate(const char *data, const char *p, usize *offset, usize *line, usize *column);

/**
 * @brief The name of the document a source's text belongs to, as errors report it: "" for the root document of its
 * context (and for a text with no registered document), otherwise the document's path as it was opened.
 * @param data The text a slice's `data` names. The result lives as long as the document.
 */
const char *anvl_source_name(const char *data);

/**
 * @name Source Interface
 * @brief Function pointers for source operations.
 * @details This structure defines the interface for source operations, including creation,
 * disposal, dialect detection, error handling, and position management. Each function pointer
 * corresponds to a specific operation that can be performed on an `anvl_source` object.
 */
typedef struct anvl_source_i {
   /**
    * @brief Create an empty source object.
    * @param[out] out_src Receives the created source object on success.
    * @param[out] out_err_code Receives ANVL_ERR_NONE on success, otherwise a failure code.
    * @return Anvil result indicating success or failure.
    */
   anvl_result (*create)(anvl_source *, anvl_err_code *);
   /**
    * @brief Create a source object from a file path.
    * @param[in] filepath Input source file path.
    * @param[out] out_src Receives the created source object on success.
    * @param[out] out_err_code Receives ANVL_ERR_NONE on success, otherwise a failure code.
    * @return Anvil result indicating success or failure.
    */
   anvl_result (*from_file)(anvl_source *, const char *, anvl_err_code *);
   /**
    * @brief Create a source object from a memory buffer.
    * @param[in] buffer Input source buffer.
    * @param[in] len Length of the input buffer.
    * @param[out] out_src Receives the created source object on success.
    * @param[out] out_err_code Receives ANVL_ERR_NONE on success, otherwise a failure code.
    * @return Anvil result indicating success or failure.
    */
   anvl_result (*from_buffer)(anvl_source *, const char *, size_t, anvl_err_code *);
   /**
    * @brief Dispose of a source object, releasing all associated resources.
    * @param src The source object to dispose.
    * @details This function disposes of the specified source object, releasing its buffer and any
    * other associated resources. After calling this function, the source object should not be used.
    */
   void (*dispose)(anvl_source);
   /**
    * @brief Get the source dialect (AMP, AML, ASL, or error) for the given source object.
    * @param src The source object to query.
    * @return The dialect of the source object.
    * @details This function retrieves the dialect of the specified source object. The dialect can
    * be one of the following: ANVL_DIALECT_AMP, ANVL_DIALECT_AML, ANVL_DIALECT_ASL, or
    * ANVL_DIALECT_ERROR.
    */
   anvl_dialect (*dialect)(anvl_source);
   /**
    * @brief Get the FNV-1a 64-bit content hash for the given source object.
    * @param src The source object to query.
    * @return The content hash, or 0 if no content has been loaded.
    */
   uint64_t (*hash)(anvl_source);

   // Error handling - per source object
   /**
    * @brief Check if the source object has any recorded errors.
    * @param src The source object to query.
    * @return true if the source object has errors; false otherwise.
    * @details This function checks if the specified source object has any recorded errors. It
    * returns true if there are errors, and false if there are none. If the source object is NULL,
    * it returns false.
    */
   bool (*has_errors)(anvl_source);
   /**
    * @brief Record a parser/scanner error against the source's owning document.
    * @param src The source object where the error occurred.
    * @param code The Anvil error code.
    * @param line The 1-based line number of the error.
    * @param column The 1-based column number of the error.
    * @param file The file path associated with the error (may be NULL).
    * @param[out] out_err_code Receives a failure code if the error cannot be recorded.
    * @return `ANVL_RES_OK` on success; otherwise `ANVL_RES_ERR`.
    * @details Reaches the owning document through the source's `owner` back-pointer and
    * appends the error to the owning document's context error list.
    */
   anvl_result (*set_error)(anvl_source, anvl_err_code, usize, usize, const char *,
                            anvl_err_code *);
   /**
    * @brief Look up the shared body-parse arena for the source's owning module context.
    * @param src The source object whose owning context's arena is wanted.
    * @param[out] out_err_code Receives a failure code if the arena cannot be retrieved.
    * @return The context's `bump_allocator`, or NULL if the source is unregistered or the
    * context hasn't created its arena yet (see `mod_ctx_create_arena`).
    * @details Same "the parser only ever holds a `source` handle" pattern as `has_errors`/
    * `set_error`: looks the owning document up in the global registry via the source's content
    * hash, then returns `doc->context->arena`. Pure lookup — never creates the arena itself.
    */
   bump_allocator (*get_arena)(anvl_source, anvl_err_code *);
   /**
    * @brief Allocate a new arena-backed statement or value node and index it on the owning
    * module context, in one call.
    * @param src The source object whose owning context's arena the node is allocated from.
    * @param kind Which node type to allocate — selects the allocation size
    * (`sizeof(anvl_statement_t)` or `sizeof(anvl_value_t)`) and which index list (`ctx->statements`
    * or `ctx->values`) the returned pointer is appended to.
    * @param[out] out_err_code Receives a failure code if the node cannot be allocated.
    * @return A zeroed pointer to the new node, or NULL on failure (unregistered source, or the
    * context's arena hasn't been created yet via `mod_ctx_create_arena`).
    * @details Same registry-lookup pattern as `get_arena`/`set_error`. This is the parser's one
    * entry point for building statement/value nodes — it never calls `get_arena` directly for node
    * construction, so the arena allocation and the context's node index can never drift apart. See
    * notes/document-body-parse.md "Arena node iteration".
    */
   void *(*new_node)(anvl_source, anvl_node_kind, anvl_err_code *);
   /**
    * @brief Initialize a slice from a start/end pointer pair, filling in the buffer-base `data`
    * field correctly.
    * @param src The source the slice is cut from.
    * @param[out] out_slice Receives the constructed slice. Untouched if NULL.
    * @details Pure initialization, no failure mode, no registry lookup — unlike `get_arena`/
    * `new_node`/`set_error`, this depends only on `src` itself, not its owning document. Exists
    * to stop every slice-building call site from repeating `data`/`start`/`end` by hand, which
    * has already produced one real bug (`data` set equal to `start` instead of the buffer base —
    * see notes/document-body-parse.md "Source.new_slice — centralizing slice construction").
    */
   void (*init_slice)(anvl_source src, anvl_slice *out_slice);
   /**
    * @brief Freeze a parser's finished top-level statement list into the owning document's body.
    * @param src The source whose owning document's body is being finished.
    * @param statements A list of `anvl_statement` pointers, in parse order. Ownership transfers
    * to this call regardless of outcome — the caller must not use or dispose it afterward.
    * @param[out] out_err_code Receives a failure code if the source is unregistered.
    * @return `ANVL_RES_OK` on success; otherwise `ANVL_RES_ERR`.
    * @details Converts `statements` into a frozen `farray` (dense, no further growth — the right
    * shape for a body that's done being built, unlike the growable `list` used while accumulating
    * it) and assigns it to `doc->body`, then disposes `statements`. Intended to be called once, at
    * the end of `parse_source`, on both the success and failure exit paths — a document that fails
    * partway through still has every statement parsed before the failure point preserved in
    * `doc->body`, not silently dropped. See notes/document-body-parse.md "Document body —
    * accumulate then freeze".
    */
   anvl_result (*finish_body)(anvl_source src, list statements, anvl_err_code *out_err_code);

   // Position & EOF
   /**
    * @brief Get the current position in the source object.
    * @param src The source object to query.
    * @return The current position in the source object, or 0 if the source is NULL.
    */
   usize (*position)(anvl_source);
   /**
    * @brief Get the current line number in the source object.
    * @param src The source object to query.
    * @return The current line number in the source object, or 0 if the source is NULL.
    */
   usize (*line)(anvl_source);
   /**
    * @brief Get the current column number in the source object.
    * @param src The source object to query.
    * @return The current column number in the source object, or 0 if the source is NULL.
    */
   usize (*column)(anvl_source);
   /**
    * @brief Check if the source object has reached the end of its content.
    * @param src The source object to query.
    * @return true if the source object is at EOF; false otherwise.
    * @details This function checks if the specified source object has reached the end of its
    */
   bool (*is_eof)(anvl_source);
   /**
    * @brief Check if the source object has reached the end of its content with an offset.
    * @param src The source object to query.
    * @param offset The offset to check from the current position.
    * @return true if the source object is at EOF with the given offset; false otherwise.
    * @details This function checks if the specified source object has reached the end of its
    * content when considering the given offset from the current position.
    */
   bool (*is_eof_offset)(anvl_source, usize);

   // Character peek
   /**
    * @brief Peek at the character at the current position in the source object.
    * @param src The source object to query.
    * @return The character at the current position, or '\0' if the source is NULL or at EOF.
    * @details This function retrieves the character at the current position in the specified source
    * object without advancing the position. If the source is NULL or at EOF, it returns '\0'.
    */
   char (*peek)(anvl_source);
   /**
    * @brief Peek at the character at an offset from the current position in the source object.
    * @param src The source object to query.
    * @param offset The offset from the current position to peek at.
    * @return The character at the specified offset, or '\0' if the source is NULL or at EOF.
    * @details This function retrieves the character at the specified offset from the current
    * position in the source object without advancing the position. If the source is NULL or at EOF,
    * it returns '\0'.
    */
   char (*peek_offset)(anvl_source, usize);

   // String matching (returns length if matches, 0 if not)
   /**
    * @brief Match a string against the source content at the current position.
    * @param src The source object to query.
    * @param str The string to match against the source content.
    * @param len The length of the string to match.
    * @return The length of the matched string if it matches; otherwise, 0.
    * @details This function attempts to match the specified string against the source content at
    * the current position. If the string matches, it returns the length of the matched string;
    * otherwise, it returns 0.
    */
   usize (*match_length)(anvl_source, const char *, usize);
   /**
    * @brief Match a fixed token string (operator, punctuation, keyword) against the source
    * content at the current position.
    * @param src The source object to query.
    * @param token The token string to match against the source content.
    * @param len The length of the token string to match.
    * @return The length of the matched token string if it matches; otherwise, 0.
    * @details Same match as `match_length` — kept as a separate name because callers matching a
    * grammar token (`:=`, a reserved keyword) read more clearly than a bare `match_length` call
    * at each site, even though the underlying check is identical.
    */
   usize (*match_token)(anvl_source, const char *, usize);

   // Character classification
   /**
    * @brief Check if a character is an alphabetic character (A-Z, a-z).
    * @param c The character to check.
    * @return true if the character is alphabetic; false otherwise.
    */
   bool (*is_alpha)(char);
   /**
    * @brief Check if a character is a digit (0-9).
    * @param c The character to check.
    * @return true if the character is a digit; false otherwise.
    */
   bool (*is_digit)(char);
   /**
    * @brief Check if a character is a hexadecimal digit (0-9, A-F, a-f).
    * @param c The character to check.
    * @return true if the character is a hexadecimal digit; false otherwise.
    */
   bool (*is_hex_digit)(char);
   /**
    * @brief Check if a character is a valid identifier start character (A-Z, a-z, _).
    * @param c The character to check.
    * @return true if the character is a valid identifier start character; false otherwise.
    */
   bool (*is_identifier_start)(char);
   /**
    * @brief Check if a character is a valid identifier part character (A-Z, a-z, 0-9, _).
    * @param c The character to check.
    * @return true if the character is a valid identifier part character; false otherwise.
    */
   bool (*is_identifier_part)(char);
   /**
    * @brief Check if a character may continue a bare literal (A-Z, a-z, 0-9, _, -, ., /, :, $).
    * @param c The character to check.
    * @return true if the character may continue a bare literal; false otherwise.
    * @details See notes/document-body-parse.md "Bare literal grammar" — deliberately wider than
    * is_identifier_part. Mid-token only: none of these characters trigger a different dispatch
    * mid-scan (e.g. '$' only starts a VarRef as a value's *leading* character), so it's safe to
    * allow all of them once a bare literal has already committed to being one.
    */
   bool (*is_bare_literal_part)(char);

   // Consume
   /**
    * @brief Consume a specified number of characters from the source object.
    * @param src The source object to consume from.
    * @param count The number of characters to consume.
    * @return The number of characters actually consumed.
    * @details This function advances the current position in the specified source object by the
    * specified count. It returns the number of characters actually consumed, which may be less than
    * the requested count if the end of the source is reached.
    */
   usize (*consume)(anvl_source, usize);
   /**
    * @brief Advance the cursor forward up to (but not past) the next occurrence of a delimiter
    * byte, or to EOF if the delimiter never appears.
    * @param src The source object to advance.
    * @param delim The delimiter byte to stop at.
    * @return The number of characters actually skipped.
    * @details A bulk equivalent of `while (!is_eof(src) && peek(src) != delim) consume(src, 1);`
    * — same line/column bookkeeping (every skipped newline advances the line and resets the
    * column), same end state (the cursor sits on the delimiter, or at EOF if it was never found).
    * Exists for scanning long delimited spans (blob/string literal content) in one bulk pass
    * instead of one vtable-indirect call per byte — see notes/document-body-parse.md.
    */
   usize (*consume_until)(anvl_source, char);

   // Data access (for scanning without consuming)
   /**
    * @brief Get a pointer to the source content buffer.
    * @param src The source object to query.
    * @return A pointer to the source content buffer, or NULL if the source is NULL.
    * @details This function retrieves a pointer to the raw content buffer of the specified source
    * object. The buffer contains the entire source content, and the caller should not modify it.
    */
   const char *(*data)(anvl_source);
   /**
    * @brief Get a pointer to the current position in the source content buffer.
    * @param src The source object to query.
    * @return A pointer to the current position in the source content buffer, or NULL if the source
    * is NULL.
    * @details This function is equivalent to Source.data(src) + Source.position(src).
    */
   const char *(*at)(anvl_source);
   /**
    * @brief Get the length of the source content buffer.
    * @param src The source object to query.
    * @return The length of the source content buffer in bytes, or 0 if the source is NULL.
    */
   usize (*length)(anvl_source);

   // Whitespace & comments
   /**
    * @brief Skip whitespace and comments in the source content.
    * @param src The source object to operate on.
    * @return The number of characters skipped.
    */
   usize (*skip_whitespace_and_comments)(anvl_source);

   // Shebang
   /**
    * @brief Check if the source content begins with a shebang (#!) directive.
    * @param src The source object to query.
    * @return true if the source content begins with a shebang; false otherwise.
    */
   bool (*is_shebang)(anvl_source);

   // Dialect parsing
   /**
    * @brief Parse the dialect from the source content, considering an optional shebang.
    * @param src The source object to operate on.
    * @param default_dialect The default dialect to use if no shebang is present.
    * @return The parsed dialect, or the default dialect if no shebang is present.
    * @details This function checks the source content for a shebang (#!) directive that
    * specifies the dialect. If a shebang is present, it parses the dialect from it. If no shebang
    * is present, it returns the provided default dialect. The function also updates the source's
    * dialect field accordingly.
    */
   anvl_dialect (*parse_dialect)(anvl_source, anvl_dialect);

   // Position management
   /**
    * @brief Set the current position, line, and column in the source object.
    * @param src The source object to operate on.
    * @param pos The new position to set.
    * @param line The new line number to set.
    * @param col The new column number to set.
    */
   void (*set_position)(anvl_source, usize, usize, usize);
   /**
    * @brief Reset the source object to its initial state, clearing any errors and resetting
    * position.
    * @param src The source object to reset.
    * @details This function resets the specified source object to its initial state. It clears any
    * recorded errors, resets the position to the beginning of the source content, and sets the
    * line and column numbers to 1. The source content remains unchanged.
    */
   void (*reset)(anvl_source);

   // Slice interrogation
   /**
    * @brief Get the length of a slice.
    * @param slice The slice to query.
    * @return The length of the slice in bytes, or 0 if the slice is invalid.
    */
   usize (*slice_length)(anvl_slice);
   /**
    * @brief Check if a slice is empty.
    * @param slice The slice to query.
    * @return `true` if the slice is empty; otherwise `false`.
    */
   bool (*slice_is_empty)(anvl_slice);
   /**
    * @brief Extract a substring from the source content into a caller-supplied buffer.
    * @param slice The slice representing the substring to extract.
    * @param out_buffer The caller-supplied buffer to receive the substring.
    * @return The length of the extracted substring, or 0 if the slice is invalid.
    * @details This function copies the content of the specified slice from the source content into
    * the provided output buffer. The caller is responsible for ensuring that the output buffer is
    * large enough to hold the substring. The slice should be a valid slice obtained from the
    * source content.
    */
   usize (*substring)(anvl_slice, char *);
   /**
    * @brief Compare a slice's content against a NUL-terminated string.
    * @param slice The slice to compare.
    * @param expected The NUL-terminated string to compare against.
    * @return `true` if the slice's length and content exactly match `expected`; otherwise `false`.
    * @details Zero-allocation: compares directly against `slice.start` rather than copying into
    * an intermediate buffer (contrast with `substring`).
    */
   bool (*slice_equals)(anvl_slice, const char *);
   /**
    * @brief Check whether a slice's content is one of Anvil's reserved keywords.
    * @param slice The slice to check (e.g. a scanned identifier).
    * @return `true` if the slice matches a reserved keyword exactly; otherwise `false`.
    * @details Checks against the full reserved set (`include`, `import`, `vars`, `true`, `false`,
    * `null`) — callers needing only the value-position subset (`true`/`false`/`null`) match those
    * directly via `match_token` instead, since that check runs against the live cursor before a
    * candidate token is consumed, not against an already-scanned slice.
    */
   bool (*is_keyword)(anvl_slice);
} anvl_source_i;
/**
 * @defgroup Global Source Interface Instance
 * @brief Source interface instance provides access to the source interface functions for creating,
 * disposing, and manipulating source objects. It is used throughout the Anvil project to interact
 * with source content.
 * @{
 */
extern const anvl_source_i Source;
/** @} */
