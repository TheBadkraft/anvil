/* *********************************************************************** *
 * Copyright (c) 2025 Quantum Override. All rights reserved.               *
 *                                                                         *
 * This software is proprietary and confidential. Unauthorized copying,    *
 * distribution, modification, or use of this software, via any medium,    *
 * is strictly prohibited without express written permission from the      *
 * copyright holder.                                                       *
 *                                                                         *
 * SPDX-License-Identifier: Proprietary                                    *
 * ----------------------------------------------------------------------- *
 * errors.c - Error handling implementation for Anvil                      *
 * ----------------------------------------------------------------------- *
 * Author: BadKraft                                                        *
 * Created: 2025-12-14                                                     *
 * File: src/core/errors.c                                                 *
 * *********************************************************************** */

#include "errors.h"
#include "std.h"
#include "types.h"
#include "anvil_builder.h" // ANVIL_BUILDER_MAX_DEPTH, the reader's nesting limit as well
// -------------------------
#include <sigma/list.h>

#define NESTING_LIMIT_STR(x) #x
#define NESTING_LIMIT_XSTR(x) NESTING_LIMIT_STR(x)
#define NESTING_LIMIT_TEXT NESTING_LIMIT_XSTR(ANVIL_BUILDER_MAX_DEPTH)

static ssize_t err_state_size = sizeof(struct anvl_err_state_t);

/* ----------------------------------------------------------------------- *
 * Error Code Utilities                                                    *
 * ----------------------------------------------------------------------- */
static const char *error_messages[] = {
   [ANVL_ERR_NONE] = "No error",

   // File Errors (100x)
   [ANVL_ERR_IO_FILE_READ] = "IO error reading source file",
   [ANVL_ERR_IO_FILE_NOT_FOUND] = "IO file not found",
   [ANVL_ERR_IO_INVALID_PATH] = "IO invalid file path",

   // Parser Errors (200x-400x)
   [ANVL_ERR_PARSER_INITIALIZATION_FAILED] = "Parser initialization failed",
   [ANVL_ERR_PARSER_EXPECTED_IDENTIFIER] = "Expected identifier",
   [ANVL_ERR_PARSER_EXPECTED_ASSIGN] = "Expected ':=' after identifier",
   [ANVL_ERR_PARSER_EXPECTED_VALUE] = "Expected content",
   [ANVL_ERR_PARSER_MULTIPLE_SHEBANG] = "Multiple shebangs not allowed",
   [ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS] = "Shebang must come first; put comments after it",
   [ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE] =
      "Attribute values must be scalars (bare or quoted), not an array, tuple, object or blob",
   [ANVL_ERR_PARSER_INVALID_IDENTIFIER] = "Invalid identifier format",
   [ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK] = "Attribute blocks cannot be empty",
   [ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_ATTRIBUTE] = "'$' VarRef sigil is not allowed in an attribute value",
   [ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_FRAGMENT] = "'$' VarRef sigil is not allowed in a Value Fragment, at any nesting depth",
   [ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT] = "Shebang dialect not recognized (must be #!aml, #!amp, or #!asl)",
   [ANVL_ERR_HEADER_ASL_NOT_SUPPORTED] =
      "Document declares '#!asl' but this build of Anvil Native was compiled without "
      "AnvilScript support (WITH_ASL=0)",

   [ANVL_ERR_PARSER_EXPECTED_OBJECT_FIELD] = "Expected object key",
   [ANVL_ERR_PARSER_EXPECTED_OBJECT_VALUE] = "Expected object content after ':='",
   [ANVL_ERR_PARSER_EXPECTED_OBJECT_CLOSE] = "Expected '}' to close object",
   [ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT] = "Trailing comma in object",
   [ANVL_ERR_PARSER_MISSING_COMMA_IN_ARRAY] = "Missing ',' in array",
   [ANVL_ERR_PARSER_EXPECTED_ARRAY_CLOSE] = "Expected ']' to close array",
   [ANVL_ERR_PARSER_EXPECTED_TUPLE_CLOSE] = "Expected ')' to close tuple content",
   [ANVL_ERR_PARSER_EMPTY_OBJECT_NOT_ALLOWED] = "Empty objects are not allowed",
   [ANVL_ERR_PARSER_EMPTY_ARRAY_NOT_ALLOWED] = "Empty arrays are not allowed",
   [ANVL_ERR_PARSER_EMPTY_TUPLE_NOT_ALLOWED] = "Empty tuples are not allowed",
   [ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS] = "Tuples must have at least 2 elements",
   [ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES] = "Missing ',' in attribute block",
   [ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES] = "Module attributes must be prior to statements",
   [ANVL_ERR_PARSER_UNEXPECTED_TOKEN] = "Unexpected token",

   [ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT] = "Duplicate identifier in document or object",
   [ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT] = "Invalid key as identifier",
   [ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD] = "Identifier cannot be a keyword",
   [ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD] = "Attribute name cannot be a keyword",
   [ANVL_ERR_PARSER_VALUE_IS_KEYWORD] = "Reserved keyword cannot be used as a bare value",
   [ANVL_ERR_PARSER_INVALID_BLOB_TAG] = "Invalid blob tag",
   [ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT] =
      "Inheritance requires an object value — scalars, arrays, tuples, and blobs are not inheritable",
   [ANVL_ERR_PARSER_INVALID_BARE_LITERAL] = "'@'/'`' are not valid inside a bare literal",
   [ANVL_ERR_PARSER_NESTED_BASE] = "Only a top-level statement can have a base",
   [ANVL_ERR_PARSER_NESTING_TOO_DEEP] =
      "Nesting is too deep: arrays, tuples and objects may nest at most " NESTING_LIMIT_TEXT " levels",
   [ANVL_ERR_PARSER_TUPLE_TOO_SHORT] = "Tuple requires minimum 2 values",
   [ANVL_ERR_PARSER_EXPECTED_COMMA_IN_TUPLE] = "Missing ',' in tuple",
   [ANVL_ERR_PARSER_EMPTY_TUPLE_ELEMENT] = "Missing element in tuple",
   [ANVL_ERR_PARSER_ROCKET_OP_NOT_VALID] = "Rocket operator '=>' is not valid",
   [ANVL_ERR_PARSER_ARRAY_CANNOT_BE_EMPTY] = "Arrays cannot be empty",
   [ANVL_ERR_PARSER_ASSIGNMENT_NOT_ALLOWED_HERE] = "Assignment not valid here",
   [ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK] = "Invalid attribute block; must be `@[...]`",
   [ANVL_ERR_PARSER_INVALID_ATTRIBUTE] = "The attribute identifier is invalid",
   [ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY] = "Duplicate attribute identifier",
   [ANVL_ERR_PARSER_ATTRIBUTES_NOT_ALLOWED_ON_TYPE] =
      "Attributes are not allowed on scalar, array, or tuple types",
   [ANVL_ERR_ANON_BLOCK_REDECLARATION] =
      "Anonymous block name conflicts with an existing declaration",
   [ANVL_ERR_PARSER_UNTERMINATED_COMMENT] = "Unterminated block comment",

   [ANVL_ERR_RESOLVER_CYCLE_DETECTED] = "Cycle detected in inheritance chain",
   [ANVL_ERR_RESOLVER_MISSING_BASE] = "Base identifier not found in document",
   [ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS] =
      "Cannot inherit from anonymous object (use ':=' for inheritable "
      "declarations)",
   [ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER] = "Duplicate top-level identifier",
   [ANVL_ERR_RESOLVER_REFERENCE_CYCLE] = "A reference leads back to a value that contains it",
   [ANVL_ERR_RESOLVER_EXPANSION_LIMIT] = "The document expands to more values than the load option allows",

   [ANVL_ERR_VARS_BLOCK_ALREADY_DEFINED] = "vars block is already defined",
   [ANVL_ERR_VARS_NOT_FIRST] = "vars block must appear before all statements",
   [ANVL_ERR_VARS_DUPLICATE_KEY] = "Duplicate key in vars block",
   [ANVL_ERR_VARS_CIRCULAR_REF] = "Circular reference detected in vars block",
   [ANVL_ERR_VARS_KEY_NOT_FOUND] = "vars key not found",
   [ANVL_ERR_VARS_UNTERMINATED_INTERP] =
      "Unterminated interpolated string: missing closing quote or '}'",
   [ANVL_ERR_VARS_UNTERMINATED_BRACED_VARREF] =
      "Unterminated braced VarRef: '${' missing closing '}'",
   [ANVL_ERR_PARSER_INVALID_BLOB_COUNT] =
      "Invalid blob count: '#' must be followed by a decimal count without leading zeros",
   [ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE] = "Blob count is too large: the maximum is 2147483647",
   [ANVL_ERR_PARSER_BLOB_COUNT_PAST_END] = "Blob count runs past the end of the input",
   [ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH] =
      "Blob count does not match: a closing backtick must follow the counted bytes",

   [ANVL_ERR_INCLUDE_NOT_FIRST] = "include declarations must precede statements",
   [ANVL_ERR_INCLUDE_AMP_FORBIDDEN] = "include is not allowed in AMP dialect",
   [ANVL_ERR_INCLUDE_DUPLICATE_ALIAS] = "Duplicate include alias",
   [ANVL_ERR_INCLUDE_FILE_NOT_FOUND] = "Included file not found",
   [ANVL_ERR_INCLUDE_CYCLIC] = "Cyclic include detected",
   [ANVL_ERR_INCLUDE_REFUSED] = "Includes are refused by the load options",

   [ANVL_ERR_IMPORT_MODULE_NOT_FOUND] = "import: module not found",
   [ANVL_ERR_IMPORT_IN_AMP] = "import is not allowed in AMP dialect",
   [ANVL_ERR_IMPORT_AFTER_STATEMENTS] = "import declarations must precede statements",

   [ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR] =
      "AMP array/tuple elements must be scalar or blob values",

   [ANVL_ERR_SCHEMA_ATTR_MISSING] =
      "Schema document is missing the required @[schema] module attribute",
   [ANVL_ERR_SCHEMA_TYPE_UNRESOLVED] =
      "Schema field references a type name that is not defined in the schema",
   [ANVL_ERR_SCHEMA_BASE_UNKNOWN] =
      "Schema statement base is not a virtual base ('enum', 'flags') or a "
      "known schema type",
   [ANVL_ERR_SCHEMA_VALIDATION_REQUIRED] = "Required field is missing in the data document",
   [ANVL_ERR_SCHEMA_VALIDATION_TYPE_MISMATCH] =
      "Data field value type does not match the declared schema field type",
   [ANVL_ERR_SCHEMA_VALIDATION_UNKNOWN_FIELD] =
      "Data document contains a field not declared in the schema type",

   [ANVL_ERR_ASL_DUPLICATE_PARAMETER] =
      "Two parameters in the same function declaration share a name",
   [ANVL_ERR_ASL_VARARG_NOT_LAST] =
      "A '[]' parameter-array marker may only appear on the last parameter",
   [ANVL_ERR_ASL_UNTERMINATED_BODY] =
      "Function body has no matching '}'",

   [ANVL_ERR_PARSER_UNEXPECTED_CHAR] = "Unexpected character",
   [ANVL_ERR_PARSER_UNTERMINATED_STRING] = "Unterminated string literal",
   [ANVL_ERR_PARSER_UNTERMINATED_BLOB] = "Unterminated blob literal",
   [ANVL_ERR_PARSER_IO_ERROR] = "I/O error during file reading",
   [ANVL_ERR_PARSER_EXPECTED_BACKTICK] = "Expected freeform literal enclosure",
   [ANVL_ERR_PARSER_UNTERMINATED_FREEFORM] = "Unterminated freeform literal",
   [ANVL_ERR_PARSER_INVALID_HEX_LITERAL] = "Invalid hex number format",
   [ANVL_ERR_PARSER_INVALID_EXPONENT] = "Invalid exponent format",
   [ANVL_ERR_PARSER_INVALID_NUMBER] = "Invalid number format",

   [ANVL_ERR_ASL_PARSE_ERROR] = "ASL parse error",
   [ANVL_ERR_ASL_RUNTIME_ERROR] = "ASL runtime error",
   [ANVL_ERR_ASL_CALL_DEPTH_EXCEEDED] = "ASL call depth exceeded",
   [ANVL_ERR_ASL_BREAK_OUTSIDE_LOOP] = "break outside loop",
   [ANVL_ERR_ASL_CONTINUE_OUTSIDE_LOOP] = "continue outside loop",
   [ANVL_ERR_ASL_NESTING_TOO_DEEP] = "ASL expression nesting too deep",

   [ANVL_ERR_MEMORY_ALLOC_FAILED] = "Memory allocation failed",

   [ANVL_ERR_INVALID_OPERATION] = "Invalid operation",
   [ANVL_ERR_INVALID_ARGUMENT] = "Invalid argument",
   [ANVL_ERR_SOURCE_NOT_FOUND] = "The document's source could not be found",
   [ANVL_ERR_CONTEXT_INVALID] = "The document has no valid context",
   [ANVL_ERR_NOT_IMPLEMENTED] = "Not implemented",
   [ANVL_ERR_ARENA_NOT_INITIALIZED] = "The node arena has not been initialized",
   [ANVL_ERR_PARSER_EXPECTED_COLON] = "Expected ':'",
   [ANVL_ERR_PARSER_UNTERMINATED_STATEMENT] = "Expected ';' to end the statement",
   [ANVL_ERR_SERIALIZER_AMP_OBJECT_NOT_ALLOWED] = "Objects are not allowed in AMP",
   [ANVL_ERR_VARS_INVALID_VARREF] = "Invalid '$' variable reference",
   [ANVL_ERR_SOURCE_ALREADY_LOADED] = "A document with identical content is already loaded",
};
static const char *error_names[] = {
   [ANVL_ERR_NONE] = "ANVL_ERR_NONE",

   [ANVL_ERR_IO_FILE_READ] = "ANVL_ERR_IO_FILE_READ",
   [ANVL_ERR_IO_FILE_NOT_FOUND] = "ANVL_ERR_IO_FILE_NOT_FOUND",
   [ANVL_ERR_IO_INVALID_PATH] = "ANVL_ERR_IO_INVALID_PATH",

   [ANVL_ERR_PARSER_EXPECTED_IDENTIFIER] = "ANVL_ERR_PARSER_EXPECTED_IDENTIFIER",
   [ANVL_ERR_PARSER_EXPECTED_ASSIGN] = "ANVL_ERR_PARSER_EXPECTED_ASSIGN",
   [ANVL_ERR_PARSER_EXPECTED_VALUE] = "ANVL_ERR_PARSER_EXPECTED_VALUE",
   [ANVL_ERR_PARSER_MULTIPLE_SHEBANG] = "ANVL_ERR_PARSER_MULTIPLE_SHEBANG",
   [ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS] = "ANVL_ERR_PARSER_SHEBANG_AFTER_STATEMENTS",
   [ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE] = "ANVL_ERR_PARSER_INVALID_VALUE_IN_ATTRIBUTE",
   [ANVL_ERR_PARSER_INVALID_IDENTIFIER] = "ANVL_ERR_PARSER_INVALID_IDENTIFIER",
   [ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK] = "ANVL_ERR_PARSER_EMPTY_ATTRIBUTE_BLOCK",
   [ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_ATTRIBUTE] = "ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_ATTRIBUTE",
   [ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_FRAGMENT] = "ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_FRAGMENT",
   [ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT] = "ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT",
   [ANVL_ERR_HEADER_ASL_NOT_SUPPORTED] = "ANVL_ERR_HEADER_ASL_NOT_SUPPORTED",

   [ANVL_ERR_PARSER_EXPECTED_OBJECT_FIELD] = "ANVL_ERR_PARSER_EXPECTED_OBJECT_FIELD",
   [ANVL_ERR_PARSER_EXPECTED_OBJECT_VALUE] = "ANVL_ERR_PARSER_EXPECTED_OBJECT_VALUE",
   [ANVL_ERR_PARSER_EXPECTED_OBJECT_CLOSE] = "ANVL_ERR_PARSER_EXPECTED_OBJECT_CLOSE",
   [ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT] = "ANVL_ERR_PARSER_TRAILING_COMMA_IN_OBJECT",
   [ANVL_ERR_PARSER_MISSING_COMMA_IN_ARRAY] = "ANVL_ERR_PARSER_MISSING_COMMA_IN_ARRAY",
   [ANVL_ERR_PARSER_EXPECTED_ARRAY_CLOSE] = "ANVL_ERR_PARSER_EXPECTED_ARRAY_CLOSE",
   [ANVL_ERR_PARSER_EXPECTED_TUPLE_CLOSE] = "ANVL_ERR_PARSER_EXPECTED_TUPLE_CLOSE",
   [ANVL_ERR_PARSER_EMPTY_OBJECT_NOT_ALLOWED] = "ANVL_ERR_PARSER_EMPTY_OBJECT_NOT_ALLOWED",
   [ANVL_ERR_PARSER_EMPTY_ARRAY_NOT_ALLOWED] = "ANVL_ERR_PARSER_EMPTY_ARRAY_NOT_ALLOWED",
   [ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES] = "ANVL_ERR_PARSER_MISSING_COMMA_IN_ATTRIBUTES",
   [ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES] = "ANVL_ERR_PARSER_UNEXPECTED_MODULE_ATTRIBUTES",
   [ANVL_ERR_PARSER_UNEXPECTED_TOKEN] = "ANVL_ERR_PARSER_UNEXPECTED_TOKEN",

   [ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT] = "ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT",
   [ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT] = "ANVL_ERR_PARSER_INVALID_KEY_IN_OBJECT",
   [ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD] = "ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD",
   [ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD] = "ANVL_ERR_PARSER_ATTRIBUTE_IS_KEYWORD",
   [ANVL_ERR_PARSER_VALUE_IS_KEYWORD] = "ANVL_ERR_PARSER_VALUE_IS_KEYWORD",
   [ANVL_ERR_PARSER_INVALID_BLOB_TAG] = "ANVL_ERR_PARSER_INVALID_BLOB_TAG",
   [ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT] = "ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT",
   [ANVL_ERR_PARSER_INVALID_BARE_LITERAL] = "ANVL_ERR_PARSER_INVALID_BARE_LITERAL",
   [ANVL_ERR_PARSER_NESTED_BASE] = "ANVL_ERR_PARSER_NESTED_BASE",
   [ANVL_ERR_PARSER_NESTING_TOO_DEEP] = "ANVL_ERR_PARSER_NESTING_TOO_DEEP",
   [ANVL_ERR_PARSER_TUPLE_TOO_SHORT] = "ANVL_ERR_PARSER_TUPLE_TOO_SHORT",
   [ANVL_ERR_PARSER_EXPECTED_COMMA_IN_TUPLE] = "ANVL_ERR_PARSER_EXPECTED_COMMA_IN_TUPLE",
   [ANVL_ERR_PARSER_EMPTY_TUPLE_ELEMENT] = "ANVL_ERR_PARSER_EMPTY_TUPLE_ELEMENT",
   [ANVL_ERR_PARSER_ROCKET_OP_NOT_VALID] = "ANVL_ERR_PARSER_ROCKET_OP_NOT_VALID",
   [ANVL_ERR_PARSER_ARRAY_CANNOT_BE_EMPTY] = "ANVL_ERR_PARSER_ARRAY_CANNOT_BE_EMPTY",
   [ANVL_ERR_PARSER_ASSIGNMENT_NOT_ALLOWED_HERE] = "ANVL_ERR_PARSER_ASSIGNMENT_NOT_ALLOWED_HERE",
   [ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK] = "ANVL_ERR_PARSER_INVALID_ATTRIBUTE_BLOCK",
   [ANVL_ERR_PARSER_INVALID_ATTRIBUTE] = "ANVL_ERR_PARSER_INVALID_ATTRIBUTE",
   [ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY] = "ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY",
   [ANVL_ERR_PARSER_ATTRIBUTES_NOT_ALLOWED_ON_TYPE] =
      "ANVL_ERR_PARSER_ATTRIBUTES_NOT_ALLOWED_ON_TYPE",
   [ANVL_ERR_ANON_BLOCK_REDECLARATION] = "ANVL_ERR_ANON_BLOCK_REDECLARATION",

   [ANVL_ERR_RESOLVER_CYCLE_DETECTED] = "ANVL_ERR_RESOLVER_CYCLE_DETECTED",
   [ANVL_ERR_RESOLVER_MISSING_BASE] = "ANVL_ERR_RESOLVER_MISSING_BASE",
   [ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS] = "ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS",
   [ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER] = "ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER",
   [ANVL_ERR_RESOLVER_REFERENCE_CYCLE] = "ANVL_ERR_RESOLVER_REFERENCE_CYCLE",
   [ANVL_ERR_RESOLVER_EXPANSION_LIMIT] = "ANVL_ERR_RESOLVER_EXPANSION_LIMIT",

   [ANVL_ERR_VARS_BLOCK_ALREADY_DEFINED] = "ANVL_ERR_VARS_BLOCK_ALREADY_DEFINED",
   [ANVL_ERR_VARS_NOT_FIRST] = "ANVL_ERR_VARS_NOT_FIRST",
   [ANVL_ERR_VARS_DUPLICATE_KEY] = "ANVL_ERR_VARS_DUPLICATE_KEY",
   [ANVL_ERR_VARS_CIRCULAR_REF] = "ANVL_ERR_VARS_CIRCULAR_REF",
   [ANVL_ERR_VARS_KEY_NOT_FOUND] = "ANVL_ERR_VARS_KEY_NOT_FOUND",
   [ANVL_ERR_VARS_UNTERMINATED_INTERP] = "ANVL_ERR_VARS_UNTERMINATED_INTERP",
   [ANVL_ERR_VARS_UNTERMINATED_BRACED_VARREF] = "ANVL_ERR_VARS_UNTERMINATED_BRACED_VARREF",
   [ANVL_ERR_PARSER_INVALID_BLOB_COUNT] = "ANVL_ERR_PARSER_INVALID_BLOB_COUNT",
   [ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE] = "ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE",
   [ANVL_ERR_PARSER_BLOB_COUNT_PAST_END] = "ANVL_ERR_PARSER_BLOB_COUNT_PAST_END",
   [ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH] = "ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH",

   [ANVL_ERR_INCLUDE_NOT_FIRST] = "ANVL_ERR_INCLUDE_NOT_FIRST",
   [ANVL_ERR_INCLUDE_AMP_FORBIDDEN] = "ANVL_ERR_INCLUDE_AMP_FORBIDDEN",
   [ANVL_ERR_INCLUDE_DUPLICATE_ALIAS] = "ANVL_ERR_INCLUDE_DUPLICATE_ALIAS",
   [ANVL_ERR_INCLUDE_FILE_NOT_FOUND] = "ANVL_ERR_INCLUDE_FILE_NOT_FOUND",
   [ANVL_ERR_INCLUDE_CYCLIC] = "ANVL_ERR_INCLUDE_CYCLIC",
   [ANVL_ERR_INCLUDE_REFUSED] = "ANVL_ERR_INCLUDE_REFUSED",

   [ANVL_ERR_IMPORT_MODULE_NOT_FOUND] = "ANVL_ERR_IMPORT_MODULE_NOT_FOUND",
   [ANVL_ERR_IMPORT_IN_AMP] = "ANVL_ERR_IMPORT_IN_AMP",
   [ANVL_ERR_IMPORT_AFTER_STATEMENTS] = "ANVL_ERR_IMPORT_AFTER_STATEMENTS",

   [ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR] = "ANVL_ERR_AMP_ARRAY_ELEMENT_NOT_SCALAR",

   [ANVL_ERR_SCHEMA_ATTR_MISSING] = "ANVL_ERR_SCHEMA_ATTR_MISSING",
   [ANVL_ERR_SCHEMA_TYPE_UNRESOLVED] = "ANVL_ERR_SCHEMA_TYPE_UNRESOLVED",
   [ANVL_ERR_SCHEMA_BASE_UNKNOWN] = "ANVL_ERR_SCHEMA_BASE_UNKNOWN",
   [ANVL_ERR_SCHEMA_VALIDATION_REQUIRED] = "ANVL_ERR_SCHEMA_VALIDATION_REQUIRED",
   [ANVL_ERR_SCHEMA_VALIDATION_TYPE_MISMATCH] = "ANVL_ERR_SCHEMA_VALIDATION_TYPE_MISMATCH",
   [ANVL_ERR_SCHEMA_VALIDATION_UNKNOWN_FIELD] = "ANVL_ERR_SCHEMA_VALIDATION_UNKNOWN_FIELD",
   [ANVL_ERR_ASL_DUPLICATE_PARAMETER] = "ANVL_ERR_ASL_DUPLICATE_PARAMETER",
   [ANVL_ERR_ASL_VARARG_NOT_LAST] = "ANVL_ERR_ASL_VARARG_NOT_LAST",
   [ANVL_ERR_ASL_UNTERMINATED_BODY] = "ANVL_ERR_ASL_UNTERMINATED_BODY",

   [ANVL_ERR_PARSER_UNEXPECTED_CHAR] = "ANVL_ERR_PARSER_UNEXPECTED_CHAR",
   [ANVL_ERR_PARSER_UNTERMINATED_STRING] = "ANVL_ERR_PARSER_UNTERMINATED_STRING",
   [ANVL_ERR_PARSER_UNTERMINATED_BLOB] = "ANVL_ERR_PARSER_UNTERMINATED_BLOB",
   [ANVL_ERR_PARSER_IO_ERROR] = "ANVL_ERR_PARSER_IO_ERROR",
   [ANVL_ERR_PARSER_EXPECTED_BACKTICK] = "ANVL_ERR_PARSER_EXPECTED_BACKTICK",
   [ANVL_ERR_PARSER_UNTERMINATED_FREEFORM] = "ANVL_ERR_PARSER_UNTERMINATED_FREEFORM",
   [ANVL_ERR_PARSER_INVALID_HEX_LITERAL] = "ANVL_ERR_PARSER_INVALID_HEX_LITERAL",
   [ANVL_ERR_PARSER_INVALID_EXPONENT] = "ANVL_ERR_PARSER_INVALID_EXPONENT",
   [ANVL_ERR_PARSER_INVALID_NUMBER] = "ANVL_ERR_PARSER_INVALID_NUMBER",

   [ANVL_ERR_ASL_PARSE_ERROR] = "ANVL_ERR_ASL_PARSE_ERROR",
   [ANVL_ERR_ASL_RUNTIME_ERROR] = "ANVL_ERR_ASL_RUNTIME_ERROR",
   [ANVL_ERR_ASL_CALL_DEPTH_EXCEEDED] = "ANVL_ERR_ASL_CALL_DEPTH_EXCEEDED",
   [ANVL_ERR_ASL_BREAK_OUTSIDE_LOOP] = "ANVL_ERR_ASL_BREAK_OUTSIDE_LOOP",
   [ANVL_ERR_ASL_CONTINUE_OUTSIDE_LOOP] = "ANVL_ERR_ASL_CONTINUE_OUTSIDE_LOOP",
   [ANVL_ERR_ASL_NESTING_TOO_DEEP] = "ANVL_ERR_ASL_NESTING_TOO_DEEP",
   [ANVL_ERR_MEMORY_ALLOC_FAILED] = "ANVL_ERR_MEMORY_ALLOC_FAILED",

   [ANVL_ERR_INVALID_OPERATION] = "ANVL_ERR_INVALID_OPERATION",
   [ANVL_ERR_INVALID_ARGUMENT] = "ANVL_ERR_INVALID_ARGUMENT",
   [ANVL_ERR_SOURCE_NOT_FOUND] = "ANVL_ERR_SOURCE_NOT_FOUND",
   [ANVL_ERR_CONTEXT_INVALID] = "ANVL_ERR_CONTEXT_INVALID",
   [ANVL_ERR_NOT_IMPLEMENTED] = "ANVL_ERR_NOT_IMPLEMENTED",
   [ANVL_ERR_ARENA_NOT_INITIALIZED] = "ANVL_ERR_ARENA_NOT_INITIALIZED",
   [ANVL_ERR_PARSER_INITIALIZATION_FAILED] = "ANVL_ERR_PARSER_INITIALIZATION_FAILED",
   [ANVL_ERR_PARSER_EMPTY_TUPLE_NOT_ALLOWED] = "ANVL_ERR_PARSER_EMPTY_TUPLE_NOT_ALLOWED",
   [ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS] = "ANVL_ERR_PARSER_TUPLE_TOO_FEW_ELEMENTS",
   [ANVL_ERR_PARSER_EXPECTED_COLON] = "ANVL_ERR_PARSER_EXPECTED_COLON",
   [ANVL_ERR_PARSER_UNTERMINATED_COMMENT] = "ANVL_ERR_PARSER_UNTERMINATED_COMMENT",
   [ANVL_ERR_PARSER_UNTERMINATED_STATEMENT] = "ANVL_ERR_PARSER_UNTERMINATED_STATEMENT",
   [ANVL_ERR_SERIALIZER_AMP_OBJECT_NOT_ALLOWED] = "ANVL_ERR_SERIALIZER_AMP_OBJECT_NOT_ALLOWED",
   [ANVL_ERR_VARS_INVALID_VARREF] = "ANVL_ERR_VARS_INVALID_VARREF",
   [ANVL_ERR_SOURCE_ALREADY_LOADED] = "ANVL_ERR_SOURCE_ALREADY_LOADED",
};

/* ----------------------------------------------------------------------- *
 * Error State Management                                                  *
 * ----------------------------------------------------------------------- */
static anvl_result error_set_impl(list target, anvl_err_code code, usize line, usize column,
                                  const char *file, const char *message,
                                  anvl_err_code *out_err_code) {
   anvl_err_code err_code = code;
   anvl_error new_error = NULL;

   if (out_err_code) {
      *out_err_code = ANVL_ERR_NONE;
   }
   if (!target) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      goto error;
   }
   // First-error-wins: once a target already holds an error, later calls up the call
   // stack (a caller's own generic fallback after a callee already recorded the real,
   // more specific cause) are no-ops rather than overwriting it. Without this, e.g.
   // parse_identifier's ANVL_ERR_PARSER_IDENTIFIER_IS_KEYWORD gets silently buried by
   // parse_statement's ANVL_ERR_PARSER_EXPECTED_IDENTIFIER fallback a moment later.
   if (List.size(target) > 0) {
      return ANVL_RES_OK;
   }

   new_error = Allocator.alloc(err_state_size);
   if (!new_error) {
      // If memory allocation fails, set global error state
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }
   memset(new_error, 0, err_state_size);

   new_error->code = code;
   new_error->message = anvl_error_code_message(code);
   if (message) {
      size_t len = strlen(message);
      new_error->detail = Allocator.alloc(len + 1);
      if (!new_error->detail) {
         err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
         goto error;
      }
      memcpy(new_error->detail, message, len + 1);
      new_error->message = new_error->detail;
   }
   new_error->line = line;
   new_error->column = column;
   if (file) {
      // The path of the document the error is in, copied: the document may be disposed before
      // the error is read (a failed child is), and `file` is only borrowed for this call.
      size_t flen = strlen(file);
      char *copy = Allocator.alloc(flen + 1);
      if (!copy) {
         err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
         goto error;
      }
      memcpy(copy, file, flen + 1);
      new_error->file = copy;
   }

   if (List.append(target, new_error) != 0) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      goto error;
   }
   return ANVL_RES_OK;

error:
   anvl_error_dispose(new_error);
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}

anvl_result anvl_error_set(list target, anvl_err_code code, usize line, usize column,
                           const char *file, anvl_err_code *out_err_code) {
   return error_set_impl(target, code, line, column, file, NULL, out_err_code);
}

anvl_result anvl_error_set_message(list target, anvl_err_code code, usize line, usize column,
                                   const char *file, const char *message,
                                   anvl_err_code *out_err_code) {
   return error_set_impl(target, code, line, column, file, message, out_err_code);
}

void anvl_error_dispose(anvl_error err) {
   if (err) {
      Allocator.dispose(err->detail);
      Allocator.dispose((char *)err->file);
      Allocator.dispose(err);
   }
}

bool anvl_error_is_set(list target) { return List.size(target) > 0; }

anvl_error anvl_error_get(list target, usize index) {
   if (index >= List.size(target)) {
      return NULL;
   }

   // get the error state at the specified index
   anvl_error err_state = NULL;
   List.get(target, index, (object *)&err_state);

   return err_state;
}

/* ----------------------------------------------------------------------- *
 * Error Code Utilities                                                    *
 * ----------------------------------------------------------------------- */
const char *anvl_error_code_message(anvl_err_code code) {
   if (code >= sizeof(error_messages) / sizeof(error_messages[0])) {
      return "Unknown error";
   }
   return error_messages[code] ? error_messages[code] : "Unknown error";
}

const char *anvl_error_code_name(anvl_err_code code) {
   if (code >= sizeof(error_names) / sizeof(error_names[0])) {
      return "ANVL_ERR_UNKNOWN";
   }
   return error_names[code] ? error_names[code] : "ANVL_ERR_UNKNOWN";
}