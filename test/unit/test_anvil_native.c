#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700 /* realpath, symlink: the canonical-path tests of BR-2611-anvl-include-001 */
#endif
/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_anvil_native.c - Unit tests for the public ABI (Anvil Native)     *
 * ---------------------------------------------------------------------- *
 * Author: BadKraft                                                       *
 * File: test/unit/test_anvil_native.c                                    *
 * ---------------------------------------------------------------------- *
 * anvil_load / anvil_dispose / anvil_has_errors / anvil_get_error — the  *
 * minimal Anvil lifecycle slice. See notes/public-api.md.                *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_types.h"
#include "internal/source_registry.h"
#include "errors.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <sigma.core/allocator.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static void th(void) {
   (void)reset_context_spec_defaults(NULL);
}

/* ---------------------------------------------------------------------- *
 * ANV01 — a clean, error-free document loads with no errors
 * ---------------------------------------------------------------------- */
static void test_anv01_load_clean_document(void) {
   anvil_document doc = anvil_load(fixture_path("f01_bare_literal.anvl"));
   TestBit.is_not_null(doc, "ANV01: document handle returned");
   if (!doc) {
      return;
   }
   TestBit.is_false(anvil_has_errors(doc), "ANV01: no errors recorded");
   TestBit.is_equal_int(ANVIL_OK, anvil_get_error(doc), "ANV01: error category is ANVIL_OK");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV02 — a body syntax error reports ANVIL_ERR_SYNTAX
 * ---------------------------------------------------------------------- */
static void test_anv02_body_syntax_error(void) {
   anvil_document doc = anvil_load(fixture_path("body_err_unterminated_block.anvl"));
   TestBit.is_not_null(doc, "ANV02: document handle still returned despite the error");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV02: errors recorded");
   TestBit.is_equal_int(ANVIL_ERR_SYNTAX, anvil_get_error(doc),
                        "ANV02: error category is ANVIL_ERR_SYNTAX");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV03 — a nonexistent file reports ANVIL_ERR_IO
 * ---------------------------------------------------------------------- */
static void test_anv03_file_not_found(void) {
   anvil_document doc = anvil_load(fixture_path("anvil_nonexistent_file_xyz.anvl"));
   TestBit.is_not_null(doc, "ANV03: document handle still returned despite the error");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV03: errors recorded");
   TestBit.is_equal_int(ANVIL_ERR_IO, anvil_get_error(doc), "ANV03: error category is ANVIL_ERR_IO");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV04 — a missing include target reports ANVIL_ERR_INCLUDE
 * ---------------------------------------------------------------------- */
static void test_anv04_include_error(void) {
   anvil_document doc = anvil_load(fixture_path("hdr_include_missing.anvl"));
   TestBit.is_not_null(doc, "ANV04: document handle still returned despite the error");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV04: errors recorded");
   TestBit.is_equal_int(ANVIL_ERR_INCLUDE, anvil_get_error(doc),
                        "ANV04: error category is ANVIL_ERR_INCLUDE");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV05 — a resolver-phase duplicate identifier reports ANVIL_ERR_RESOLVE
 * ---------------------------------------------------------------------- */
static void test_anv05_resolve_error(void) {
   anvil_document doc = anvil_load(fixture_path("anvil_err_resolve_duplicate.anvl"));
   TestBit.is_not_null(doc, "ANV05: document handle still returned despite the error");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV05: errors recorded");
   TestBit.is_equal_int(ANVIL_ERR_RESOLVE, anvil_get_error(doc),
                        "ANV05: error category is ANVIL_ERR_RESOLVE");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV06 — a duplicate shebang (header-scan failure) reports ANVIL_ERR_HEADER
 * ---------------------------------------------------------------------- */
static void test_anv06_header_error(void) {
   anvil_document doc = anvil_load(fixture_path("anvil_err_header_dup_shebang.anvl"));
   TestBit.is_not_null(doc, "ANV06: document handle still returned despite the error");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV06: errors recorded");
   TestBit.is_equal_int(ANVIL_ERR_HEADER, anvil_get_error(doc),
                        "ANV06: error category is ANVIL_ERR_HEADER");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV07 — dispose(NULL) and the accessors are safe on a NULL handle
 * ---------------------------------------------------------------------- */
static void test_anv07_null_handle_safety(void) {
   anvil_dispose(NULL); // must not crash
   TestBit.is_false(anvil_has_errors(NULL), "ANV07: has_errors(NULL) is false");
   TestBit.is_equal_int(ANVIL_ERR_INVALID_ARGUMENT, anvil_get_error(NULL),
                        "ANV07: get_error(NULL) is ANVIL_ERR_INVALID_ARGUMENT");
}
/* ---------------------------------------------------------------------- *
 * ANV08 — get_version reports a non-empty string
 * ---------------------------------------------------------------------- */
static void test_anv08_get_version(void) {
   const char *version = anvil_get_version();
   TestBit.is_not_null(version, "ANV08: version string returned");
   if (version) {
      TestBit.is_true(version[0] != '\0', "ANV08: version string is non-empty");
   }
}

/* Loads anvil_accessors.anvl — every scalar/collection kind, plus a VarRef to
 * a scalar and a VarRef to an object, for the Statement/Value accessor tests
 * below. */
static anvil_document load_accessors_doc(void) {
   return anvil_load(fixture_path("anvil_accessors.anvl"));
}

/* ---------------------------------------------------------------------- *
 * ANV09 — scalar accessors: BOOL, NUMERIC, BARE text round-trips
 * ---------------------------------------------------------------------- */
static void test_anv09_scalar_accessors(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV09: document loaded");
   if (!doc) {
      return;
   }
   TestBit.is_false(anvil_has_errors(doc), "ANV09: no errors");

   anvil_statement flag = anvil_document_find_statement(doc, "flag");
   TestBit.is_not_null(flag, "ANV09: 'flag' statement found");
   anvil_value flag_val = anvil_statement_get_value(flag);
   TestBit.is_equal_int(ANVIL_VALUE_BOOL, anvil_value_get_type(flag_val),
                        "ANV09: 'flag' is ANVIL_VALUE_BOOL");
   char buf[64] = {0};
   size_t len = anvil_value_get_text(flag_val, buf, sizeof(buf));
   TestBit.is_equal_int(4, (long long)len, "ANV09: 'flag' text length is 4");
   TestBit.is_true(0 == strcmp("true", buf), "ANV09: 'flag' text is 'true'");

   anvil_statement count = anvil_document_find_statement(doc, "count");
   anvil_value count_val = anvil_statement_get_value(count);
   TestBit.is_equal_int(ANVIL_VALUE_NUMERIC, anvil_value_get_type(count_val),
                        "ANV09: 'count' is ANVIL_VALUE_NUMERIC");
   anvil_value_get_text(count_val, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("42", buf), "ANV09: 'count' text is '42'");

   anvil_statement word = anvil_document_find_statement(doc, "word");
   anvil_value word_val = anvil_statement_get_value(word);
   TestBit.is_equal_int(ANVIL_VALUE_BARE, anvil_value_get_type(word_val),
                        "ANV09: 'word' is ANVIL_VALUE_BARE");
   anvil_value_get_text(word_val, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("bareword", buf), "ANV09: 'word' text is 'bareword'");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV10 — STRING accessor resolves escape sequences (real bytes, not the
 * literal backslash-n the source contains)
 * ---------------------------------------------------------------------- */
static void test_anv10_string_escape_resolution(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV10: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement greeting = anvil_document_find_statement(doc, "greeting");
   anvil_value greeting_val = anvil_statement_get_value(greeting);
   TestBit.is_equal_int(ANVIL_VALUE_STRING, anvil_value_get_type(greeting_val),
                        "ANV10: 'greeting' is ANVIL_VALUE_STRING");

   char buf[64] = {0};
   size_t len = anvil_value_get_text(greeting_val, buf, sizeof(buf));
   TestBit.is_equal_int(11, (long long)len, "ANV10: resolved length is 11 (one byte for '\\n')");
   TestBit.is_true(0 == strcmp("hello\nworld", buf),
                   "ANV10: text has a real newline byte, not a literal backslash-n");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV11 — BLOB text is the raw content span, untouched
 * ---------------------------------------------------------------------- */
static void test_anv11_blob_accessor(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV11: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement tag = anvil_document_find_statement(doc, "tag");
   anvil_value tag_val = anvil_statement_get_value(tag);
   TestBit.is_equal_int(ANVIL_VALUE_BLOB, anvil_value_get_type(tag_val),
                        "ANV11: 'tag' is ANVIL_VALUE_BLOB");
   char buf[64] = {0};
   anvil_value_get_text(tag_val, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("2026-01-01", buf), "ANV11: blob text is '2026-01-01'");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV12 — ARRAY/TUPLE: count and indexed element access
 * ---------------------------------------------------------------------- */
static void test_anv12_array_tuple_accessors(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV12: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement items = anvil_document_find_statement(doc, "items");
   anvil_value items_val = anvil_statement_get_value(items);
   TestBit.is_equal_int(ANVIL_VALUE_ARRAY, anvil_value_get_type(items_val),
                        "ANV12: 'items' is ANVIL_VALUE_ARRAY");
   TestBit.is_equal_int(3, (long long)anvil_value_get_count(items_val),
                        "ANV12: 'items' has 3 elements");

   char buf[16] = {0};
   anvil_value first = anvil_value_get_element(items_val, 0);
   anvil_value_get_text(first, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("1", buf), "ANV12: items[0] text is '1'");

   anvil_value third = anvil_value_get_element(items_val, 2);
   anvil_value_get_text(third, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("3", buf), "ANV12: items[2] text is '3'");

   TestBit.is_null(anvil_value_get_element(items_val, 3), "ANV12: items[3] is out of bounds");

   anvil_statement pair = anvil_document_find_statement(doc, "pair");
   anvil_value pair_val = anvil_statement_get_value(pair);
   TestBit.is_equal_int(ANVIL_VALUE_TUPLE, anvil_value_get_type(pair_val),
                        "ANV12: 'pair' is ANVIL_VALUE_TUPLE");
   TestBit.is_equal_int(2, (long long)anvil_value_get_count(pair_val),
                        "ANV12: 'pair' has 2 elements");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV13 — OBJECT: count, nested statement access, nested name/value
 * ---------------------------------------------------------------------- */
static void test_anv13_object_accessors(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV13: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement config = anvil_document_find_statement(doc, "config");
   anvil_value config_val = anvil_statement_get_value(config);
   TestBit.is_equal_int(ANVIL_VALUE_OBJECT, anvil_value_get_type(config_val),
                        "ANV13: 'config' is ANVIL_VALUE_OBJECT");
   TestBit.is_equal_int(2, (long long)anvil_value_get_count(config_val),
                        "ANV13: 'config' has 2 fields");

   anvil_statement host_stmt = anvil_value_get_statement(config_val, 0);
   TestBit.is_not_null(host_stmt, "ANV13: config's first field retrieved");
   char name_buf[32] = {0};
   anvil_statement_get_name(host_stmt, name_buf, sizeof(name_buf));
   TestBit.is_true(0 == strcmp("host", name_buf), "ANV13: first field is named 'host'");

   char text_buf[32] = {0};
   anvil_value_get_text(anvil_statement_get_value(host_stmt), text_buf, sizeof(text_buf));
   TestBit.is_true(0 == strcmp("localhost", text_buf), "ANV13: 'host' value is 'localhost'");

   TestBit.is_null(anvil_value_get_statement(config_val, 2),
                   "ANV13: config's field index 2 is out of bounds");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV14 — a resolved VarRef is transparent: get_type/get_text report the
 * target's own kind and content, never a distinct "reference" type
 * ---------------------------------------------------------------------- */
static void test_anv14_varref_transparency_scalar(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV14: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement alias = anvil_document_find_statement(doc, "alias_count");
   anvil_value alias_val = anvil_statement_get_value(alias);
   TestBit.is_equal_int(ANVIL_VALUE_NUMERIC, anvil_value_get_type(alias_val),
                        "ANV14: alias reports NUMERIC, not a VARREF-shaped type");
   char buf[16] = {0};
   anvil_value_get_text(alias_val, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("42", buf), "ANV14: alias text is the target's '42'");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV15 — VarRef transparency extends to a non-scalar target (OBJECT):
 * count/get_statement walk straight through to the target's own fields
 * ---------------------------------------------------------------------- */
static void test_anv15_varref_transparency_object(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV15: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement alias = anvil_document_find_statement(doc, "alias_config");
   anvil_value alias_val = anvil_statement_get_value(alias);
   TestBit.is_equal_int(ANVIL_VALUE_OBJECT, anvil_value_get_type(alias_val),
                        "ANV15: alias reports OBJECT, transparently");
   TestBit.is_equal_int(2, (long long)anvil_value_get_count(alias_val),
                        "ANV15: alias has the target's 2 fields");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV16 — buffer-sizing convention: buf=NULL/buflen=0 returns the required
 * length without writing anything; a correctly-sized second call matches
 * ---------------------------------------------------------------------- */
static void test_anv16_buffer_sizing_convention(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV16: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement word = anvil_document_find_statement(doc, "word");
   anvil_value word_val = anvil_statement_get_value(word);

   size_t needed = anvil_value_get_text(word_val, NULL, 0);
   TestBit.is_equal_int(8, (long long)needed, "ANV16: 'bareword' needs 8 bytes");

   char *buf = Allocator.alloc(needed + 1);
   TestBit.is_not_null(buf, "ANV16: buffer allocated");
   if (buf) {
      size_t len = anvil_value_get_text(word_val, buf, needed + 1);
      TestBit.is_equal_int((long long)needed, (long long)len,
                           "ANV16: second call returns the same length");
      TestBit.is_true(0 == strcmp("bareword", buf), "ANV16: second call fills the buffer correctly");
      Allocator.dispose(buf);
   }

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV17 — NULL safety across every Statement/Value accessor
 * ---------------------------------------------------------------------- */
static void test_anv17_accessor_null_safety(void) {
   TestBit.is_null(anvil_document_find_statement(NULL, "x"), "ANV17: find_statement(NULL, ...) is NULL");

   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV17: document loaded (for the valid-doc/NULL-name case)");
   if (doc) {
      TestBit.is_null(anvil_document_find_statement(doc, NULL), "ANV17: find_statement(doc, NULL) is NULL");
      anvil_dispose(doc);
   }

   TestBit.is_null(anvil_statement_get_value(NULL), "ANV17: statement_get_value(NULL) is NULL");
   TestBit.is_equal_int(0, (long long)anvil_statement_get_name(NULL, NULL, 0),
                        "ANV17: statement_get_name(NULL, ...) is 0");
   TestBit.is_equal_int(ANVIL_VALUE_NULL, anvil_value_get_type(NULL),
                        "ANV17: value_get_type(NULL) is ANVIL_VALUE_NULL");
   TestBit.is_equal_int(0, (long long)anvil_value_get_text(NULL, NULL, 0),
                        "ANV17: value_get_text(NULL, ...) is 0");
   TestBit.is_equal_int(0, (long long)anvil_value_get_count(NULL),
                        "ANV17: value_get_count(NULL) is 0");
   TestBit.is_null(anvil_value_get_element(NULL, 0), "ANV17: value_get_element(NULL, ...) is NULL");
   TestBit.is_null(anvil_value_get_statement(NULL, 0),
                   "ANV17: value_get_statement(NULL, ...) is NULL");
}
/* ---------------------------------------------------------------------- *
 * ANV18 — anvil_load_buffer parses a clean in-memory document identically
 * to a file load
 * ---------------------------------------------------------------------- */
static void test_anv18_load_buffer_clean(void) {
   const char *src = "#!aml\n\nname := David;\n";
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   TestBit.is_not_null(doc, "ANV18: document loaded from a buffer");
   if (!doc) {
      return;
   }
   TestBit.is_false(anvil_has_errors(doc), "ANV18: no errors");

   anvil_statement name = anvil_document_find_statement(doc, "name");
   TestBit.is_not_null(name, "ANV18: 'name' statement found");
   anvil_value name_val = anvil_statement_get_value(name);
   TestBit.is_equal_int(ANVIL_VALUE_BARE, anvil_value_get_type(name_val),
                        "ANV18: 'name' is ANVIL_VALUE_BARE");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV19 — anvil_load_buffer reports ANVIL_ERR_SYNTAX for a body syntax
 * error, same categorization as the file-based path
 * ---------------------------------------------------------------------- */
static void test_anv19_load_buffer_syntax_error(void) {
   const char *src = "#!aml\n\nlabel {\n   field := 1;\n";
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   TestBit.is_not_null(doc, "ANV19: document handle still returned despite the error");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV19: errors recorded");
   TestBit.is_equal_int(ANVIL_ERR_SYNTAX, anvil_get_error(doc),
                        "ANV19: error category is ANVIL_ERR_SYNTAX");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV20 — anvil_load_buffer(NULL, 0) is safe and reports an error, not a
 * crash
 * ---------------------------------------------------------------------- */
static void test_anv20_load_buffer_null_source(void) {
   anvil_document doc = anvil_load_buffer(NULL, 0);
   TestBit.is_not_null(doc, "ANV20: document handle still returned for a NULL buffer");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV20: errors recorded");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV21 — anvil_load_buffer honors `length` exactly, not a NUL terminator
 * ---------------------------------------------------------------------- */
static void test_anv21_load_buffer_respects_length(void) {
   const char *src = "#!aml\n\nname := David;\nJUNK JUNK JUNK THIS IS NOT VALID {{{";
   size_t valid_len = strlen("#!aml\n\nname := David;\n");
   anvil_document doc = anvil_load_buffer(src, valid_len);
   TestBit.is_not_null(doc, "ANV21: document loaded");
   if (!doc) {
      return;
   }
   TestBit.is_false(anvil_has_errors(doc),
                    "ANV21: no errors — the trailing junk past `length` was never read");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV22 — module-level attribute enumeration (anvil_doc_attributes.anvl:
 * @[doc_level] @[is_mixed=true] @[has_var_refs] — 3 attributes, first a
 * flag, second key=value, across 3 separate @[...] blocks)
 * ---------------------------------------------------------------------- */
static void test_anv22_document_attribute_enumeration(void) {
   anvil_document doc = anvil_load(fixture_path("anvil_doc_attributes.anvl"));
   TestBit.is_not_null(doc, "ANV22: document loaded");
   if (!doc) {
      return;
   }
   TestBit.is_false(anvil_has_errors(doc), "ANV22: no errors");
   TestBit.is_equal_int(3, (long long)anvil_document_get_attribute_count(doc),
                        "ANV22: 3 module-level attributes");

   anvil_attribute first = anvil_document_get_attribute(doc, 0);
   TestBit.is_not_null(first, "ANV22: first attribute retrieved");
   char buf[64] = {0};
   anvil_attribute_get_key(first, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("doc_level", buf), "ANV22: first attribute key is 'doc_level'");
   TestBit.is_equal_int(0, (long long)anvil_attribute_get_value(first, buf, sizeof(buf)),
                        "ANV22: first attribute is a flag (no value)");

   anvil_attribute second = anvil_document_get_attribute(doc, 1);
   TestBit.is_not_null(second, "ANV22: second attribute retrieved");
   anvil_attribute_get_key(second, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("is_mixed", buf), "ANV22: second attribute key is 'is_mixed'");
   anvil_attribute_get_value(second, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("true", buf), "ANV22: second attribute value is 'true'");

   TestBit.is_null(anvil_document_get_attribute(doc, 3),
                   "ANV22: index 3 is out of bounds (only 3 attributes, 0-2)");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV23 — module-level attribute lookup by key
 * ---------------------------------------------------------------------- */
static void test_anv23_document_find_attribute(void) {
   anvil_document doc = anvil_load(fixture_path("anvil_doc_attributes.anvl"));
   TestBit.is_not_null(doc, "ANV23: document loaded");
   if (!doc) {
      return;
   }

   anvil_attribute found = anvil_document_find_attribute(doc, "is_mixed");
   TestBit.is_not_null(found, "ANV23: 'is_mixed' found by key");
   char buf[64] = {0};
   anvil_attribute_get_value(found, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("true", buf), "ANV23: 'is_mixed' value is 'true'");

   TestBit.is_null(anvil_document_find_attribute(doc, "nonexistent"),
                   "ANV23: a nonexistent key is not found");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV24 — a document with no module-level attributes reports 0
 * ---------------------------------------------------------------------- */
static void test_anv24_document_no_attributes(void) {
   anvil_document doc = anvil_load(fixture_path("f01_bare_literal.anvl"));
   TestBit.is_not_null(doc, "ANV24: document loaded");
   if (!doc) {
      return;
   }
   TestBit.is_equal_int(0, (long long)anvil_document_get_attribute_count(doc),
                        "ANV24: 0 module-level attributes");
   TestBit.is_null(anvil_document_find_attribute(doc, "anything"),
                   "ANV24: find_attribute on an attribute-less document is NULL");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV25 — statement-level attribute enumeration and lookup
 * (body_assign_attrs.anvl: server @[active, env=production] := "prod-1";)
 * ---------------------------------------------------------------------- */
static void test_anv25_statement_attribute_enumeration(void) {
   anvil_document doc = anvil_load(fixture_path("body_assign_attrs.anvl"));
   TestBit.is_not_null(doc, "ANV25: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement server = anvil_document_find_statement(doc, "server");
   TestBit.is_not_null(server, "ANV25: 'server' statement found");
   TestBit.is_equal_int(2, (long long)anvil_statement_get_attribute_count(server),
                        "ANV25: 2 statement-level attributes");

   anvil_attribute first = anvil_statement_get_attribute(server, 0);
   char buf[64] = {0};
   anvil_attribute_get_key(first, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("active", buf), "ANV25: first attribute key is 'active'");
   TestBit.is_equal_int(0, (long long)anvil_attribute_get_value(first, buf, sizeof(buf)),
                        "ANV25: 'active' is a flag (no value)");

   anvil_attribute env = anvil_statement_find_attribute(server, "env");
   TestBit.is_not_null(env, "ANV25: 'env' found by key");
   anvil_attribute_get_value(env, buf, sizeof(buf));
   TestBit.is_true(0 == strcmp("production", buf), "ANV25: 'env' value is 'production'");

   TestBit.is_null(anvil_statement_find_attribute(server, "nonexistent"),
                   "ANV25: a nonexistent key is not found");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV26 — NULL safety across every attribute accessor
 * ---------------------------------------------------------------------- */
static void test_anv26_attribute_null_safety(void) {
   TestBit.is_equal_int(0, (long long)anvil_document_get_attribute_count(NULL),
                        "ANV26: document_get_attribute_count(NULL) is 0");
   TestBit.is_null(anvil_document_get_attribute(NULL, 0),
                   "ANV26: document_get_attribute(NULL, ...) is NULL");
   TestBit.is_null(anvil_document_find_attribute(NULL, "x"),
                   "ANV26: document_find_attribute(NULL, ...) is NULL");
   TestBit.is_equal_int(0, (long long)anvil_statement_get_attribute_count(NULL),
                        "ANV26: statement_get_attribute_count(NULL) is 0");
   TestBit.is_null(anvil_statement_get_attribute(NULL, 0),
                   "ANV26: statement_get_attribute(NULL, ...) is NULL");
   TestBit.is_null(anvil_statement_find_attribute(NULL, "x"),
                   "ANV26: statement_find_attribute(NULL, ...) is NULL");
   TestBit.is_equal_int(0, (long long)anvil_attribute_get_key(NULL, NULL, 0),
                        "ANV26: attribute_get_key(NULL, ...) is 0");
   TestBit.is_equal_int(0, (long long)anvil_attribute_get_value(NULL, NULL, 0),
                        "ANV26: attribute_get_value(NULL, ...) is 0");
}
/* ---------------------------------------------------------------------- *
 * ANV27 — a document's top-level statements are visitable, in order, via
 * a heapless iterator (f01_bare_literal.anvl: 'val' then 'name')
 * ---------------------------------------------------------------------- */
static void test_anv27_document_statement_iteration(void) {
   anvil_document doc = anvil_load(fixture_path("f01_bare_literal.anvl"));
   TestBit.is_not_null(doc, "ANV27: document loaded");
   if (!doc) {
      return;
   }
   anvil_statement_iterator it = anvil_document_get_statements(doc);
   TestBit.is_not_null(it, "ANV27: iterator created");
   if (it) {
      anvil_statement stmt = NULL;

      TestBit.is_true(anvil_statement_iterator_next(it, &stmt), "ANV27: first next succeeds");
      if (stmt) {
         char name[8] = {0};
         anvil_statement_get_name(stmt, name, sizeof(name));
         TestBit.is_true(strcmp(name, "val") == 0, "ANV27: first statement is 'val'");
      }

      stmt = NULL;
      TestBit.is_true(anvil_statement_iterator_next(it, &stmt), "ANV27: second next succeeds");
      if (stmt) {
         char name[8] = {0};
         anvil_statement_get_name(stmt, name, sizeof(name));
         TestBit.is_true(strcmp(name, "name") == 0, "ANV27: second statement is 'name'");
      }

      TestBit.is_false(anvil_statement_iterator_next(it, &stmt),
                       "ANV27: third next exhausts the iterator");

      anvil_statement_iterator_dispose(it);
   }
   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV28 — statement iteration is safe on NULL/failed documents, and
 * dispose(NULL) is a no-op
 * ---------------------------------------------------------------------- */
static void test_anv28_statement_iteration_null_safety(void) {
   TestBit.is_null(anvil_document_get_statements(NULL), "ANV28: get_statements(NULL) is NULL");
   TestBit.is_false(anvil_statement_iterator_next(NULL, NULL),
                    "ANV28: iterator_next(NULL, NULL) is false");
   anvil_statement_iterator_dispose(NULL); // must not crash

   // doc->body is frozen on both success AND failure (partial results stay inspectable —
   // see source_finish_body/parse_source's own design) — so a failed parse still gets a real,
   // usable iterator here, just one that immediately exhausts if nothing was captured before
   // the failure, matching that same "partial results, not silently dropped" philosophy rather
   // than reporting NULL for an entirely different reason (NULL is reserved for "no document" /
   // "never reached a successful body parse at all", e.g. a document that never got as far as
   // doc_parse_body).
   anvil_document failed = anvil_load(fixture_path("body_err_unterminated_block.anvl"));
   TestBit.is_not_null(failed, "ANV28: failed-parse document handle still returned");
   if (failed) {
      anvil_statement_iterator it = anvil_document_get_statements(failed);
      TestBit.is_not_null(it, "ANV28: a failed parse still yields a usable (empty) iterator");
      if (it) {
         anvil_statement stmt = NULL;
         TestBit.is_false(anvil_statement_iterator_next(it, &stmt),
                          "ANV28: the failed document's body captured no statements");
         anvil_statement_iterator_dispose(it);
      }
      anvil_dispose(failed);
   }
}
/* ---------------------------------------------------------------------- *
 * ANV29 — a syntax error's diagnostic detail carries a real message and a
 * real (non-zero) source position, beyond the stable ANVIL_ERR_SYNTAX
 * category alone
 * ---------------------------------------------------------------------- */
static void test_anv29_error_detail_syntax(void) {
   anvil_document doc = anvil_load(fixture_path("body_err_unterminated_block.anvl"));
   TestBit.is_not_null(doc, "ANV29: document handle returned despite the error");
   if (!doc) {
      return;
   }
   anvil_error err = anvil_document_get_error(doc);
   TestBit.is_not_null(err, "ANV29: error detail present");
   if (err) {
      TestBit.is_equal_int(ANVIL_ERR_SYNTAX, anvil_error_get_category(err),
                           "ANV29: error category matches anvil_get_error(doc)");
      char msg[128] = {0};
      size_t len = anvil_error_get_message(err, msg, sizeof(msg));
      TestBit.is_true(len > 0, "ANV29: message is non-empty");
      TestBit.is_true(anvil_error_get_line(err) > 0, "ANV29: line is a real (non-zero) position");
      TestBit.is_true(anvil_error_get_column(err) > 0,
                      "ANV29: column is a real (non-zero) position");
   }
   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV30 — an I/O failure has no meaningful source position: the error
 * detail is either absent, or reports 0/0 rather than a stale/bogus value
 * ---------------------------------------------------------------------- */
static void test_anv30_error_detail_io_has_no_position(void) {
   anvil_document doc = anvil_load(fixture_path("anvil_nonexistent_file_xyz.anvl"));
   TestBit.is_not_null(doc, "ANV30: document handle returned despite the error");
   if (!doc) {
      return;
   }
   anvil_error err = anvil_document_get_error(doc);
   if (err) {
      TestBit.is_equal_int(0, (long long)anvil_error_get_line(err),
                           "ANV30: I/O failure has no meaningful line");
      TestBit.is_equal_int(0, (long long)anvil_error_get_column(err),
                           "ANV30: I/O failure has no meaningful column");
   } else {
      TestBit.is_true(true, "ANV30: no error detail at all is also an acceptable outcome for I/O");
   }
   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV31 — a clean document has no error detail; NULL handles are safe
 * ---------------------------------------------------------------------- */
static void test_anv31_error_detail_null_safety(void) {
   anvil_document doc = anvil_load(fixture_path("f01_bare_literal.anvl"));
   TestBit.is_not_null(doc, "ANV31: document loaded");
   if (doc) {
      TestBit.is_null(anvil_document_get_error(doc), "ANV31: clean document has no error detail");
      anvil_dispose(doc);
   }

   TestBit.is_null(anvil_document_get_error(NULL), "ANV31: get_error(NULL) is NULL");
   TestBit.is_equal_int(ANVIL_OK, anvil_error_get_category(NULL),
                        "ANV31: get_category(NULL) is ANVIL_OK");
   TestBit.is_equal_int(0, (long long)anvil_error_get_message(NULL, NULL, 0),
                        "ANV31: get_message(NULL, ...) is 0");
   TestBit.is_equal_int(0, (long long)anvil_error_get_line(NULL), "ANV31: get_line(NULL) is 0");
   TestBit.is_equal_int(0, (long long)anvil_error_get_column(NULL), "ANV31: get_column(NULL) is 0");
}

/* ---------------------------------------------------------------------- *
 * ANV32 — a document's direct includes are visitable via a heapless
 * iterator (f13_include.anvl includes f01_bare_literal.anvl), and the
 * yielded handle is a fully usable anvil_document in its own right
 * ---------------------------------------------------------------------- */
static void test_anv32_document_include_iteration(void) {
   anvil_document doc = anvil_load(fixture_path("f13_include.anvl"));
   TestBit.is_not_null(doc, "ANV32: document loaded");
   if (!doc) {
      return;
   }

   anvil_document_iterator it = anvil_document_get_includes(doc);
   TestBit.is_not_null(it, "ANV32: include iterator created");
   if (it) {
      anvil_document includeed = NULL;
      TestBit.is_true(anvil_document_iterator_next(it, &includeed), "ANV32: first next succeeds");
      if (includeed) {
         anvil_statement_iterator sit = anvil_document_get_statements(includeed);
         TestBit.is_not_null(sit, "ANV32: includeed document's own statements are visitable");
         if (sit) {
            anvil_statement stmt = NULL;
            TestBit.is_true(anvil_statement_iterator_next(sit, &stmt),
                            "ANV32: includeed doc's first statement");
            if (stmt) {
               char name[8] = {0};
               anvil_statement_get_name(stmt, name, sizeof(name));
               TestBit.is_true(strcmp(name, "val") == 0,
                               "ANV32: includeed doc's first statement is 'val'");
            }
            stmt = NULL;
            TestBit.is_true(anvil_statement_iterator_next(sit, &stmt),
                            "ANV32: includeed doc's second statement");
            if (stmt) {
               char name[8] = {0};
               anvil_statement_get_name(stmt, name, sizeof(name));
               TestBit.is_true(strcmp(name, "name") == 0,
                               "ANV32: includeed doc's second statement is 'name'");
            }
            anvil_statement_iterator_dispose(sit);
         }
         anvil_dispose(includeed); // caller's own responsibility — safe, shares owner's context
      }

      includeed = NULL;
      TestBit.is_false(anvil_document_iterator_next(it, &includeed),
                       "ANV32: second next exhausts the iterator (one direct include)");

      anvil_document_iterator_dispose(it);
   }

   // The includeing document's own top-level statements are unaffected — still just 'alias'.
   anvil_statement_iterator root_it = anvil_document_get_statements(doc);
   TestBit.is_not_null(root_it, "ANV32: root document's own statements still visitable");
   if (root_it) {
      anvil_statement stmt = NULL;
      TestBit.is_true(anvil_statement_iterator_next(root_it, &stmt), "ANV32: root's first statement");
      if (stmt) {
         char name[8] = {0};
         anvil_statement_get_name(stmt, name, sizeof(name));
         TestBit.is_true(strcmp(name, "alias") == 0, "ANV32: root's own statement is 'alias'");
      }
      anvil_statement_iterator_dispose(root_it);
   }

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV33 — include iteration is safe on NULL, a document with zero direct
 * includes still yields a real (immediately-exhausted) iterator, and
 * disposing an includeed-document handle is a harmless no-op
 * ---------------------------------------------------------------------- */
static void test_anv33_include_iteration_null_safety(void) {
   TestBit.is_null(anvil_document_get_includes(NULL), "ANV33: get_includes(NULL) is NULL");
   TestBit.is_false(anvil_document_iterator_next(NULL, NULL),
                    "ANV33: iterator_next(NULL, NULL) is false");
   anvil_document_iterator_dispose(NULL); // must not crash

   anvil_document doc = anvil_load(fixture_path("f01_bare_literal.anvl")); // has zero includes
   TestBit.is_not_null(doc, "ANV33: document with no includes loaded");
   if (doc) {
      anvil_document_iterator it = anvil_document_get_includes(doc);
      TestBit.is_not_null(it, "ANV33: a document with zero includes still yields a usable iterator");
      if (it) {
         anvil_document includeed = NULL;
         TestBit.is_false(anvil_document_iterator_next(it, &includeed),
                          "ANV33: zero direct includes means immediate exhaustion");
         anvil_document_iterator_dispose(it);
      }
      anvil_dispose(doc);
   }

   // Disposing a yielded includeed-document handle directly must be a harmless no-op — it must
   // never tear down the shared context the owning document (still in use below) depends on.
   anvil_document owner = anvil_load(fixture_path("f13_include.anvl"));
   TestBit.is_not_null(owner, "ANV33: owning document loaded");
   if (owner) {
      anvil_document_iterator it = anvil_document_get_includes(owner);
      if (it) {
         anvil_document includeed = NULL;
         if (anvil_document_iterator_next(it, &includeed) && includeed) {
            anvil_dispose(includeed); // must not corrupt owner's shared context
         }
         anvil_document_iterator_dispose(it);
      }
      TestBit.is_false(anvil_has_errors(owner),
                       "ANV33: owner's context survives disposing an includeed handle directly");
      anvil_dispose(owner);
   }
}

/* ---------------------------------------------------------------------- *
 * ANV34 — anvil_statement_get_value now works for a bare OBJECT_BLOCK
 * statement ('label { ... };'), not just ASSIGN-with-object-value
 * ('label := { ... };') — the two forms are indistinguishable through
 * this accessor, matching their already-equal internal treatment
 * everywhere else (base/attributes/inheritance)
 * ---------------------------------------------------------------------- */
static void test_anv34_object_block_get_value(void) {
   anvil_document doc = anvil_load(fixture_path("body_block_namespace.anvl"));
   TestBit.is_not_null(doc, "ANV34: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement label = anvil_document_find_statement(doc, "label");
   TestBit.is_not_null(label, "ANV34: 'label' statement found");
   if (label) {
      anvil_value val = anvil_statement_get_value(label);
      TestBit.is_not_null(val, "ANV34: OBJECT_BLOCK statement now has a value");
      if (val) {
         TestBit.is_equal_int(ANVIL_VALUE_OBJECT, anvil_value_get_type(val),
                              "ANV34: value kind is OBJECT");
         TestBit.is_equal_int(2, (long long)anvil_value_get_count(val),
                              "ANV34: two nested fields");

         anvil_statement field0 = anvil_value_get_statement(val, 0);
         TestBit.is_not_null(field0, "ANV34: first nested field retrieved");
         if (field0) {
            char name[8] = {0};
            anvil_statement_get_name(field0, name, sizeof(name));
            TestBit.is_true(strcmp(name, "field") == 0, "ANV34: first field is 'field'");
         }

         anvil_statement field1 = anvil_value_get_statement(val, 1);
         TestBit.is_not_null(field1, "ANV34: second nested field retrieved");
         if (field1) {
            char name[8] = {0};
            anvil_statement_get_name(field1, name, sizeof(name));
            TestBit.is_true(strcmp(name, "other") == 0, "ANV34: second field is 'other'");
         }
      }
   }

   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * ANV35 — STRING accessor on a string with zero backslash escapes: text
 * and length match the raw source exactly (the escape-free fast path must
 * behave identically to the general per-byte loop it replaces)
 * ---------------------------------------------------------------------- */
static void test_anv35_string_no_escapes(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV35: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement plain = anvil_document_find_statement(doc, "plain_string");
   TestBit.is_not_null(plain, "ANV35: 'plain_string' statement found");
   anvil_value plain_val = anvil_statement_get_value(plain);
   TestBit.is_equal_int(ANVIL_VALUE_STRING, anvil_value_get_type(plain_val),
                        "ANV35: 'plain_string' is ANVIL_VALUE_STRING");

   size_t needed = anvil_value_get_text(plain_val, NULL, 0);
   TestBit.is_equal_int(15, (long long)needed,
                        "ANV35: escape-free string needs exactly its raw length");

   char buf[32] = {0};
   size_t len = anvil_value_get_text(plain_val, buf, sizeof(buf));
   TestBit.is_equal_int(15, (long long)len, "ANV35: returned length matches raw length");
   TestBit.is_true(0 == strcmp("no escapes here", buf),
                   "ANV35: text is byte-for-byte the raw source, untouched");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV36 — STRING accessor with a buffer too small for the resolved text:
 * the returned length is still the full resolved length (never the
 * truncated amount actually written), and the buffer holds a correctly
 * truncated, NUL-terminated prefix
 * ---------------------------------------------------------------------- */
static void test_anv36_string_truncated_buffer(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV36: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement greeting = anvil_document_find_statement(doc, "greeting");
   anvil_value greeting_val = anvil_statement_get_value(greeting);

   // resolved text is "hello\nworld" (11 bytes); a 5-byte buffer only has
   // room for 4 real characters plus the NUL terminator.
   char buf[5] = {0};
   size_t len = anvil_value_get_text(greeting_val, buf, sizeof(buf));
   TestBit.is_equal_int(11, (long long)len,
                        "ANV36: returned length is the full resolved length, not the truncated one");
   TestBit.is_true(0 == strcmp("hell", buf), "ANV36: buffer holds a truncated, NUL-terminated prefix");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * ANV37 — anvil_value_find_statement: by-key lookup into an OBJECT's
 * nested fields, the missing sibling to anvil_value_get_statement's
 * positional access (see FR-2609-anvl-public-api-001.md's "Document.find_statement /
 * Value.find_statement" entry)
 * ---------------------------------------------------------------------- */
static void test_anv37_value_find_statement(void) {
   anvil_document doc = load_accessors_doc();
   TestBit.is_not_null(doc, "ANV37: document loaded");
   if (!doc) {
      return;
   }

   anvil_statement config = anvil_document_find_statement(doc, "config");
   anvil_value config_val = anvil_statement_get_value(config);

   anvil_statement port_stmt = anvil_value_find_statement(config_val, "port");
   TestBit.is_not_null(port_stmt, "ANV37: 'port' field found by key");
   char text_buf[32] = {0};
   anvil_value_get_text(anvil_statement_get_value(port_stmt), text_buf, sizeof(text_buf));
   TestBit.is_true(0 == strcmp("8080", text_buf), "ANV37: 'port' value is 8080");

   anvil_statement host_stmt = anvil_value_find_statement(config_val, "host");
   TestBit.is_not_null(host_stmt, "ANV37: 'host' field found by key too, not just the first match");

   TestBit.is_null(anvil_value_find_statement(config_val, "nonexistent"),
                   "ANV37: an absent key returns NULL");
   TestBit.is_null(anvil_value_find_statement(NULL, "port"),
                   "ANV37: find_statement(NULL, ...) is NULL");
   TestBit.is_null(anvil_value_find_statement(config_val, NULL),
                   "ANV37: find_statement(val, NULL) is NULL");

   // A non-OBJECT value (an ARRAY here) has no fields to find by key.
   anvil_statement items = anvil_document_find_statement(doc, "items");
   anvil_value items_val = anvil_statement_get_value(items);
   TestBit.is_null(anvil_value_find_statement(items_val, "anything"),
                   "ANV37: find_statement on a non-OBJECT value is NULL");

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * Test runner
 * ---------------------------------------------------------------------- */
/* ---------------------------------------------------------------------- *
 * ANV38 — anvil_value_get_numeric: exact int64 for integral text (incl.
 * beyond a double's 53-bit mantissa), double otherwise, overflowed as the
 * fall-back-to-get_text signal
 * ---------------------------------------------------------------------- */
static anvil_numeric_t numeric_of(const char *literal) {
   char source[512];
   int n = snprintf(source, sizeof source, "#!aml\n\nx := %s;\n", literal);
   anvil_document doc = anvil_load_buffer(source, (size_t)n);
   anvil_numeric_t result = {.is_integral = false, .overflowed = true};
   if (doc) {
      anvil_statement stmt = anvil_document_find_statement(doc, "x");
      if (stmt && !anvil_has_errors(doc)) {
         result = anvil_value_get_numeric(anvil_statement_get_value(stmt));
      }
      anvil_dispose(doc);
   }
   return result;
}

static void expect_int(const char *literal, int64_t expected) {
   anvil_numeric_t n = numeric_of(literal);
   TestBit.is_true(n.is_integral, literal);
   TestBit.is_false(n.overflowed, literal);
   TestBit.is_true(n.as_int64 == expected, literal);
}

static void expect_double(const char *literal, double expected) {
   anvil_numeric_t n = numeric_of(literal);
   TestBit.is_false(n.is_integral, literal);
   TestBit.is_false(n.overflowed, literal);
   TestBit.is_true(n.as_double == expected, literal);
}

static void expect_overflow(const char *literal, bool integral) {
   anvil_numeric_t n = numeric_of(literal);
   TestBit.is_true(n.overflowed, literal);
   TestBit.is_equal_int(integral, n.is_integral, literal);
}

static void test_anv38_value_get_numeric(void) {
   expect_int("0", 0);
   expect_int("-0", 0);
   expect_int("42", 42);
   expect_int("-1285", -1285);
   expect_int("007", 7); // base 10, never octal
   expect_int("9007199254740993", 9007199254740993LL); // 2^53 + 1: not representable as a double
   expect_int("-9007199254740993", -9007199254740993LL);
   expect_int("9223372036854775807", INT64_MAX);
   expect_int("-9223372036854775808", INT64_MIN);
   expect_int("00000000000000000000000000000000000000000000000000000000000000000000001", 1);

   expect_double("3.14", 3.14);
   expect_double("-2.5", -2.5);
   expect_double("1e+3", 1000.0);
   expect_double("5E-1", 0.5);
   expect_double("1.7976931348623157e+308", 1.7976931348623157e308);
   expect_double("0.0", 0.0);

   expect_overflow("9223372036854775808", true);
   expect_overflow("-9223372036854775809", true);
   expect_overflow("18446744073709551615", true); // UINT64_MAX
   expect_overflow("123456789012345678901234567890123456789012345678901234567890", true);
   expect_overflow("1e+999", false);
   expect_overflow("-1e+999", false);
   expect_overflow("1.7976931348623159e+308", false); // rounds past DBL_MAX
}

/* ANV38b - the double of a float literal is exactly strtod's (the correctly rounded value), across
 * the spellings a fast decimal path would take (<= 15 digits, small exponent) and the ones it must
 * leave to strtod (17+ digits, large exponent, subnormal). BR-2610-anvl-parser-004. */
static void test_anv38b_get_numeric_matches_strtod(void) {
   const char *lits[] = {
      "0.0", "-0.0", "0.5", "2000.5e0", "2000.5e+0", "4.25e-0", "1e3", "5E-1", "123456789012345.5",
      "9007199254740992.0", "9007199254740993.0", "0.1", "0.3", "1.0000000000000002", "1e22",
      "1e23", "8.5e-22", "8.5e-23", "123456.789e-15", "1.5e+300", "4.9e-324", "2.2250738585072014e-308",
      "-3.14159", "00012.50", "1e0", "100000000000000000000.0", "0.000001e22", "7.0e+10", "-1.5E+22",
      /* x87 double-rounding counterexamples (FLT_EVAL_METHOD != 0 builds got these wrong) */
      "927846616642e-19", "432629749728e-15", "975150067171e19", "173813510944452e21",
   };
   for (size_t i = 0; i < sizeof lits / sizeof *lits; i++) {
      anvil_numeric_t n = numeric_of(lits[i]);
      double want = strtod(lits[i], NULL);
      TestBit.is_false(n.overflowed, lits[i]);
      TestBit.is_false(n.is_integral, lits[i]);
      TestBit.is_true(memcmp(&n.as_double, &want, sizeof want) == 0, lits[i]);
   }
   /* A few hundred generated literals around the fast path's limits (15 digits, |e10| <= 22),
    * deterministic. test/infra/numeric_fastpath holds the 20M-literal fuzz and the x87 harness. */
   uint64_t st = 88172645463325252ULL;
   int mismatches = 0;
   for (int i = 0; i < 600; i++) {
      st ^= st << 13; st ^= st >> 7; st ^= st << 17;
      char lit[48];
      snprintf(lit, sizeof lit, "%llue%d", (unsigned long long)(st % 1000000000000000ULL),
               (int)((st >> 50) % 45) - 22);
      anvil_numeric_t n = numeric_of(lit);
      double want = strtod(lit, NULL);
      if (n.overflowed || n.is_integral || memcmp(&n.as_double, &want, sizeof want) != 0) {
         mismatches++;
      }
   }
   TestBit.is_equal_int(0, mismatches, "ANV38b: 600 generated literals match strtod bit for bit");
}

/* ---------------------------------------------------------------------- *
 * ANV39 — anvil_value_get_numeric on anything that isn't NUMERIC reports
 * "nothing valid to read" (is_integral=false, overflowed=true); NULL-safe;
 * transparent through a resolved VarRef
 * ---------------------------------------------------------------------- */
static void test_anv39_value_get_numeric_non_numeric(void) {
   const char source[] =
      "#!aml\n\nn := 5;\nalias := $n;\ns := \"7\";\nw := seven;\nb := true;\nz := null;\n"
      "a := [1, 2];\no := { k := 1; };\n";
   anvil_document doc = anvil_load_buffer(source, sizeof source - 1);
   TestBit.is_not_null(doc, "ANV39: document loaded");
   if (!doc) {
      return;
   }
   const char *non_numeric[] = {"s", "w", "b", "z", "a", "o"};
   for (size_t i = 0; i < sizeof non_numeric / sizeof *non_numeric; i++) {
      anvil_value v = anvil_statement_get_value(anvil_document_find_statement(doc, non_numeric[i]));
      anvil_numeric_t r = anvil_value_get_numeric(v);
      TestBit.is_false(r.is_integral, non_numeric[i]);
      TestBit.is_true(r.overflowed, non_numeric[i]);
   }
   anvil_numeric_t viaref = anvil_value_get_numeric(
      anvil_statement_get_value(anvil_document_find_statement(doc, "alias")));
   TestBit.is_true(viaref.is_integral && !viaref.overflowed && viaref.as_int64 == 5,
                   "ANV39: a resolved VarRef reads through to its target's number");
   anvil_numeric_t none = anvil_value_get_numeric(NULL);
   TestBit.is_false(none.is_integral, "ANV39: NULL value is not integral");
   TestBit.is_true(none.overflowed, "ANV39: NULL value reports overflowed");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * ANV40 — anvil_value_get_bytes: the exact source span of every scalar
 * kind, uninterpreted. A STRING's escapes stay unresolved (unlike get_text),
 * a BLOB's bytes survive intact (embedded NUL, 0xFF), through a VarRef.
 * ---------------------------------------------------------------------- */
#define BYTES_DOC_HEAD "#!aml\n\nn := 007;\nb := true;\nz := null;\ns := \"a\\\"b\\n\";\nw := bare-word;\n"
#define BYTES_DOC_TAIL "\ne := \"\";\na := [1, 2];\no := { k := 1; };\nalias := $n;\n"

// Loads BYTES_DOC with a binary blob (`bin`, containing NUL and 0xFF) in the middle.
static anvil_document load_bytes_doc(void) {
   static const unsigned char blob[] = {'x', 0x00, 'y', 0xFF, 0x80, '\n', 'z'};
   char source[512];
   size_t n = 0;
   memcpy(source + n, BYTES_DOC_HEAD, sizeof BYTES_DOC_HEAD - 1);
   n += sizeof BYTES_DOC_HEAD - 1;
   memcpy(source + n, "bin := @bin`", 12);
   n += 12;
   memcpy(source + n, blob, sizeof blob);
   n += sizeof blob;
   memcpy(source + n, "`;", 2);
   n += 2;
   memcpy(source + n, BYTES_DOC_TAIL, sizeof BYTES_DOC_TAIL - 1);
   n += sizeof BYTES_DOC_TAIL - 1;
   return anvil_load_buffer(source, n);
}

static anvil_value named(anvil_document doc, const char *name) {
   return anvil_statement_get_value(anvil_document_find_statement(doc, name));
}

static void expect_bytes(anvil_document doc, const char *name, const void *expected, size_t len) {
   anvil_value v = named(doc, name);
   size_t need = anvil_value_get_bytes(v, NULL, 0);
   TestBit.is_equal_int((long long)len, (long long)need, name);
   unsigned char buf[64] = {0};
   size_t got = anvil_value_get_bytes(v, buf, sizeof buf);
   TestBit.is_equal_int((long long)len, (long long)got, name);
   TestBit.is_true(len <= sizeof buf && memcmp(buf, expected, len) == 0, name);
}

static void test_anv40_value_get_bytes_scalars(void) {
   anvil_document doc = load_bytes_doc();
   TestBit.is_not_null(doc, "ANV40: document loaded");
   if (!doc) {
      return;
   }
   TestBit.is_false(anvil_has_errors(doc), "ANV40: no errors");
   expect_bytes(doc, "n", "007", 3);
   expect_bytes(doc, "b", "true", 4);
   expect_bytes(doc, "z", "null", 4);
   expect_bytes(doc, "w", "bare-word", 9);
   expect_bytes(doc, "alias", "007", 3); // transparent through the resolved VarRef
   expect_bytes(doc, "e", "", 0);
   // the raw span: backslashes are still there, nothing resolved
   expect_bytes(doc, "s", "a\\\"b\\n", 6);
   // arbitrary bytes, including an embedded NUL, come back exactly
   static const unsigned char blob[] = {'x', 0x00, 'y', 0xFF, 0x80, '\n', 'z'};
   expect_bytes(doc, "bin", blob, sizeof blob);

   // get_text resolves the STRING's escapes; get_bytes must not
   char text[16] = {0};
   size_t text_len = anvil_value_get_text(named(doc, "s"), text, sizeof text);
   TestBit.is_equal_int(4, (long long)text_len, "ANV40: get_text resolves escapes (a\"b\\n = 4 bytes)");
   TestBit.is_true(anvil_value_get_bytes(named(doc, "s"), NULL, 0) != text_len,
                   "ANV40: get_bytes and get_text differ for a STRING with escapes");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * ANV41 — get_bytes buffer convention: NULL buf sizes, a short buffer
 * truncates but still reports the full length, and no NUL terminator is
 * written (a blob can contain NUL; the length is the contract)
 * ---------------------------------------------------------------------- */
static void test_anv41_value_get_bytes_buffer_convention(void) {
   anvil_document doc = load_bytes_doc();
   TestBit.is_not_null(doc, "ANV41: document loaded");
   if (!doc) {
      return;
   }
   anvil_value w = named(doc, "w"); // "bare-word", 9 bytes

   unsigned char guard[16];
   memset(guard, 0x7F, sizeof guard);
   size_t got = anvil_value_get_bytes(w, guard, sizeof guard);
   TestBit.is_equal_int(9, (long long)got, "ANV41: full length reported");
   TestBit.is_true(memcmp(guard, "bare-word", 9) == 0, "ANV41: bytes copied");
   TestBit.is_equal_int(0x7F, guard[9], "ANV41: no NUL terminator written after the data");

   memset(guard, 0x7F, sizeof guard);
   got = anvil_value_get_bytes(w, guard, 4);
   TestBit.is_equal_int(9, (long long)got, "ANV41: a short buffer still reports the full length");
   TestBit.is_true(memcmp(guard, "bare", 4) == 0, "ANV41: a short buffer is filled to its size");
   TestBit.is_equal_int(0x7F, guard[4], "ANV41: nothing written past buflen");

   memset(guard, 0x7F, sizeof guard);
   got = anvil_value_get_bytes(w, guard, 0);
   TestBit.is_equal_int(9, (long long)got, "ANV41: buflen 0 reports the length");
   TestBit.is_equal_int(0x7F, guard[0], "ANV41: buflen 0 writes nothing");

   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * ANV42 — get_bytes is scalar-only: collections, NULL, and anything that
 * isn't a readable value report 0 and write nothing
 * ---------------------------------------------------------------------- */
static void test_anv42_value_get_bytes_not_scalar(void) {
   anvil_document doc = load_bytes_doc();
   TestBit.is_not_null(doc, "ANV42: document loaded");
   if (!doc) {
      return;
   }
   unsigned char guard[8];
   const char *collections[] = {"a", "o"};
   for (size_t i = 0; i < 2; i++) {
      memset(guard, 0x7F, sizeof guard);
      TestBit.is_equal_int(0, (long long)anvil_value_get_bytes(named(doc, collections[i]), guard, sizeof guard),
                           collections[i]);
      TestBit.is_equal_int(0x7F, guard[0], collections[i]);
   }
   memset(guard, 0x7F, sizeof guard);
   TestBit.is_equal_int(0, (long long)anvil_value_get_bytes(NULL, guard, sizeof guard),
                        "ANV42: NULL value reports 0");
   TestBit.is_equal_int(0x7F, guard[0], "ANV42: NULL value writes nothing");
   TestBit.is_equal_int(0, (long long)anvil_value_get_bytes(NULL, NULL, 0), "ANV42: NULL value, NULL buf");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * ANV43 — anvil_value_get_blob_tag: a blob's `@tag`, which get_bytes /
 * get_text never carry. 0 for an untagged blob and for every other kind;
 * text buffer convention (NUL-terminated, like anvil_statement_get_name);
 * transparent through a VarRef
 * ---------------------------------------------------------------------- */
static void test_anv43_value_get_blob_tag(void) {
   const char source[] =
      "#!aml\n\n"
      "dated := @date`2026-07-07`;\n"
      "sel := @sel`#input-date`;\n"
      "raw := `no tag here`;\n"
      "longest := @abcdefghijklmnopqrstuvwxyz01234`x`;\n" // 31 chars, the grammar's maximum
      "under := @_t9`x`;\n"
      "alias := $dated;\n"
      "s := \"@date\";\n"
      "n := 5;\n"
      "a := [1, 2];\n";
   anvil_document doc = anvil_load_buffer(source, sizeof source - 1);
   TestBit.is_not_null(doc, "ANV43: document loaded");
   if (!doc) {
      return;
   }
   TestBit.is_false(anvil_has_errors(doc), "ANV43: no errors");

   struct {
      const char *name;
      const char *tag;
   } tagged[] = {{"dated", "date"}, {"sel", "sel"}, {"longest", "abcdefghijklmnopqrstuvwxyz01234"},
                 {"under", "_t9"}, {"alias", "date"}};
   for (size_t i = 0; i < sizeof tagged / sizeof *tagged; i++) {
      anvil_value v = anvil_statement_get_value(anvil_document_find_statement(doc, tagged[i].name));
      size_t want = strlen(tagged[i].tag);
      TestBit.is_equal_int((long long)want, (long long)anvil_value_get_blob_tag(v, NULL, 0), tagged[i].name);
      char buf[64];
      memset(buf, 0x7F, sizeof buf);
      size_t got = anvil_value_get_blob_tag(v, buf, sizeof buf);
      TestBit.is_equal_int((long long)want, (long long)got, tagged[i].name);
      TestBit.is_equal_str(tagged[i].tag, buf, tagged[i].name);
   }
   TestBit.is_true(anvil_value_get_type(anvil_statement_get_value(
                      anvil_document_find_statement(doc, "alias"))) == ANVIL_VALUE_BLOB,
                   "ANV43: the alias really is a blob");

   // untagged blob and every other kind: 0, nothing written
   const char *no_tag[] = {"raw", "s", "n", "a"};
   for (size_t i = 0; i < sizeof no_tag / sizeof *no_tag; i++) {
      anvil_value v = anvil_statement_get_value(anvil_document_find_statement(doc, no_tag[i]));
      char buf[8];
      memset(buf, 0x7F, sizeof buf);
      TestBit.is_equal_int(0, (long long)anvil_value_get_blob_tag(v, buf, sizeof buf), no_tag[i]);
      TestBit.is_equal_int(0x7F, (unsigned char)buf[0], no_tag[i]);
   }

   // buffer convention: a short buffer truncates but reports the full length, always NUL-terminated
   anvil_value dated = anvil_statement_get_value(anvil_document_find_statement(doc, "dated"));
   char small[3];
   memset(small, 0x7F, sizeof small);
   TestBit.is_equal_int(4, (long long)anvil_value_get_blob_tag(dated, small, sizeof small),
                        "ANV43: short buffer reports the full length");
   TestBit.is_equal_str("da", small, "ANV43: short buffer is truncated and NUL-terminated");

   TestBit.is_equal_int(0, (long long)anvil_value_get_blob_tag(NULL, NULL, 0), "ANV43: NULL value");
   anvil_dispose(doc);
}


/* ANV44 (BR-2610-anvl-registry-001 part 1) asserted that loading text identical to a live document
 * reported a specific message. Part 2 made that failure unreachable through the public API (an
 * independent load has its own context), so the assertion became ANV45: both loads succeed. The
 * dedicated code and message remain covered at the registry level (REG03, REG08). */

/* ---------------------------------------------------------------------- *
 * ANV45 (BR-2610-anvl-registry-001, part 2) - independent loads of identical text, all alive at
 * once, all succeed and are independent of each other
 * ---------------------------------------------------------------------- */
static void test_anv45_identical_loads_are_independent(void) {
   const char *src = "#!aml\nanv45_marker := 7;\nname := \"same\";\n";
   anvil_document a = anvil_load_buffer(src, strlen(src));
   anvil_document b = anvil_load_buffer(src, strlen(src));
   anvil_document c = anvil_load_buffer(src, strlen(src));
   TestBit.is_true(a && !anvil_has_errors(a), "ANV45: first load");
   TestBit.is_true(b && !anvil_has_errors(b), "ANV45: identical second load, first still alive");
   TestBit.is_true(c && !anvil_has_errors(c), "ANV45: identical third load");
   TestBit.is_true(a != b && b != c, "ANV45: distinct handles");
   // Dispose the middle one: the others stay fully usable (no shared bookkeeping evicted).
   if (b) {
      anvil_dispose(b);
   }
   anvil_statement sa = a ? anvil_document_find_statement(a, "anv45_marker") : NULL;
   anvil_statement sc = c ? anvil_document_find_statement(c, "anv45_marker") : NULL;
   TestBit.is_true(sa && sc && anvil_value_get_numeric(anvil_statement_get_value(sa)).as_int64 == 7 &&
                      anvil_value_get_numeric(anvil_statement_get_value(sc)).as_int64 == 7,
                   "ANV45: the survivors read correctly after a sibling is disposed");
   if (a) {
      anvil_dispose(a);
   }
   // Disposing one must not evict the other's identity: c still loads includes, errors, etc.
   TestBit.is_true(c && !anvil_has_errors(c), "ANV45: the last one is still clean");
   if (c) {
      anvil_dispose(c);
   }
}

/* ---------------------------------------------------------------------- *
 * ANV46 - the same, through a diamond include graph: each independent load of the same file gets
 * its own graph, and within one graph the shared document still loads once
 * ---------------------------------------------------------------------- */
static void test_anv46_diamond_per_graph(void) {
   const char *path = fixture_path("reg_diamond_root.anvl");
   anvil_document a = anvil_load(path);
   anvil_document b = anvil_load(path);
   TestBit.is_true(a && !anvil_has_errors(a), "ANV46: first diamond load");
   TestBit.is_true(b && !anvil_has_errors(b), "ANV46: the same file again, first alive");
   size_t includes_a = 0, includes_b = 0;
   anvil_document_iterator it = a ? anvil_document_get_includes(a) : NULL;
   anvil_document inc = NULL;
   while (it && anvil_document_iterator_next(it, &inc)) {
      includes_a++;
      anvil_dispose(inc);
   }
   if (it) {
      anvil_document_iterator_dispose(it);
   }
   it = b ? anvil_document_get_includes(b) : NULL;
   while (it && anvil_document_iterator_next(it, &inc)) {
      includes_b++;
      anvil_dispose(inc);
   }
   if (it) {
      anvil_document_iterator_dispose(it);
   }
   TestBit.is_true(includes_a == 2 && includes_b == 2,
                   "ANV46: both graphs resolve the root's two direct includes");
   if (a) {
      anvil_dispose(a);
   }
   if (b) {
      anvil_dispose(b);
   }
}

/* ---------------------------------------------------------------------- *
 * ANV47 - value fragments are documents too: two live fragments of identical text both parse
 * (they register with their own context like any other load)
 * ---------------------------------------------------------------------- */
static void test_anv47_identical_fragments(void) {
   const char *text = "[ 1, 2, 3 ]";
   anvil_document f1 = anvil_parse_value_fragment(text, strlen(text));
   anvil_document f2 = anvil_parse_value_fragment(text, strlen(text));
   TestBit.is_true(f1 && !anvil_has_errors(f1), "ANV47: first fragment");
   TestBit.is_true(f2 && !anvil_has_errors(f2), "ANV47: identical second fragment, first alive");
   anvil_value v1 = f1 ? anvil_document_get_fragment_value(f1) : NULL;
   anvil_value v2 = f2 ? anvil_document_get_fragment_value(f2) : NULL;
   TestBit.is_true(v1 && v2 && anvil_value_get_count(v1) == 3 && anvil_value_get_count(v2) == 3,
                   "ANV47: both readable");
   // A document with the same text as a live fragment is also fine: different graphs.
   anvil_document d = anvil_load_buffer(text, strlen(text));
   TestBit.is_true(d != NULL, "ANV47: a document load with the fragment's text returns a handle");
   if (d) {
      anvil_dispose(d);
   }
   if (f1) {
      anvil_dispose(f1);
   }
   if (f2) {
      anvil_dispose(f2);
   }
}

/* ---------------------------------------------------------------------- *
 * FR-2610-anvl-public-api-004 - an attribute's value read as a value
 * ---------------------------------------------------------------------- */
#define ATTR_LOAD(lit) anvil_load_buffer((lit), sizeof(lit) - 1)

// The statement `name`'s attribute `key`, or NULL.
static anvil_attribute stmt_attr(anvil_document doc, const char *name, const char *key) {
   anvil_statement st = anvil_document_find_statement(doc, name);
   return st ? anvil_statement_find_attribute(st, key) : NULL;
}

static bool text_is(anvil_value v, const char *want, size_t want_len) {
   char buf[64];
   size_t n = v ? anvil_value_get_text(v, buf, sizeof(buf)) : 999;
   return v && n == want_len && memcmp(buf, want, want_len) == 0;
}

static void test_anv48_attribute_value_handle_scalars(void) {
   anvil_document doc = ATTR_LOAD(
      "#!aml\nx @[status=\"done\", note=\"a\\\"b\", type=bug, n=42, f=1.5, on=true, off=false, none=null] := 1;\n");
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV48: document with attributes loads");
   if (doc) {
      anvil_value v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "status"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_STRING && text_is(v, "done", 4),
                      "ANV48: status=\"done\" is a STRING with text done (quotes stripped)");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "note"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_STRING && text_is(v, "a\"b", 3),
                      "ANV48: note=\"a\\\"b\" is a STRING with text a\"b (escape resolved)");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "type"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_BARE && text_is(v, "bug", 3),
                      "ANV48: type=bug is BARE with text bug");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "n"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_NUMERIC &&
                         anvil_value_get_numeric(v).is_integral && anvil_value_get_numeric(v).as_int64 == 42,
                      "ANV48: n=42 is NUMERIC and get_numeric gives 42");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "f"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_NUMERIC &&
                         anvil_value_get_numeric(v).as_double == 1.5, "ANV48: f=1.5 is NUMERIC 1.5");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "on"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_BOOL && text_is(v, "true", 4),
                      "ANV48: on=true is BOOL");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "none"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_NULL, "ANV48: none=null is NULL");
      anvil_dispose(doc);
   }
}

static void test_anv48b_attribute_exponent_and_trailing_dot(void) {
   // FR-2610-anvl-parser-002: the attribute decoder reuses the scalar parser, so 1e3 is NUMERIC;
   // a malformed number (`5.`) is not a scalar as a whole, so it stays BARE raw text.
   anvil_document doc = ATTR_LOAD("#!aml\nx @[a=1e3, b=1E-2, c=5., d=1e] := 1;\n");
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV48b: document loads without errors");
   if (doc) {
      anvil_value v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "a"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_NUMERIC &&
                         anvil_value_get_numeric(v).as_double == 1000.0,
                      "ANV48b: a=1e3 is NUMERIC 1000");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "b"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_NUMERIC &&
                         anvil_value_get_numeric(v).as_double == 0.01,
                      "ANV48b: b=1E-2 is NUMERIC 0.01");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "c"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_BARE && text_is(v, "5.", 2),
                      "ANV48b: c=5. stays BARE raw text");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "d"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_BARE && text_is(v, "1e", 2),
                      "ANV48b: d=1e stays BARE raw text");
      anvil_dispose(doc);
   }
}

static void aml_number_error(const char *src, const char *want_msg, size_t line, size_t col,
                             const char *label) {
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   TestBit.is_not_null(doc, label);
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), label);
   TestBit.is_equal_int(ANVIL_ERR_SYNTAX, anvil_get_error(doc), label);
   anvil_error err = anvil_document_get_error(doc);
   char msg[128] = {0};
   anvil_error_get_message(err, msg, sizeof msg);
   TestBit.is_true(strstr(msg, want_msg) != NULL, label);
   TestBit.is_true(err && anvil_error_get_line(err) == line && anvil_error_get_column(err) == col,
                   label);
   anvil_dispose(doc);
}

static void test_anv48c_malformed_number_errors_with_position(void) {
   // FR-2610-anvl-parser-002 case 2: a clear message and the position of the number's start.
   aml_number_error("#!aml\nn := 5.;\n", "Invalid number", 2, 6, "ANV48c: AML 5.");
   aml_number_error("#!aml\nn := -5.;\n", "Invalid number", 2, 6, "ANV48c: AML -5.");
   aml_number_error("#!aml\nn := 5.e3;\n", "Invalid number", 2, 6, "ANV48c: AML 5.e3");
   aml_number_error("#!aml\nn := 1e;\n", "Invalid exponent", 2, 6, "ANV48c: AML 1e");
   aml_number_error("#!aml\nn := 1e+;\n", "Invalid exponent", 2, 6, "ANV48c: AML 1e+");
   aml_number_error("#!aml\nn := [1e3, 5.];\n", "Invalid number", 2, 12,
                    "ANV48c: array [1e3, 5.]");
   aml_number_error("#!aml\nn := (1e3, 5.);\n", "Invalid number", 2, 12,
                    "ANV48c: tuple (1e3, 5.)");
   aml_number_error("#!aml\nn := { a := 1e3; b := 5.; };\n", "Invalid number", 2, 23,
                    "ANV48c: object member 5.");
}

static void test_anv49_flag_attribute_has_no_value_handle(void) {
   anvil_document doc = ATTR_LOAD("#!aml\n@[schema, table=assets, active]\nx @[hot, k=v] := 1;\n");
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV49: loads");
   if (doc) {
      TestBit.is_true(anvil_attribute_get_value_handle(anvil_document_find_attribute(doc, "schema")) == NULL,
                      "ANV49: a module flag attribute has a NULL handle");
      TestBit.is_true(anvil_attribute_get_value_handle(anvil_document_find_attribute(doc, "active")) == NULL,
                      "ANV49: so does a flag after valued ones");
      TestBit.is_true(anvil_attribute_get_value_handle(stmt_attr(doc, "x", "hot")) == NULL,
                      "ANV49: a statement flag attribute has a NULL handle");
      anvil_value v = anvil_attribute_get_value_handle(anvil_document_find_attribute(doc, "table"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_BARE && text_is(v, "assets", 6),
                      "ANV49: a module attribute with a value has a handle");
      TestBit.is_true(anvil_attribute_get_value_handle(NULL) == NULL, "ANV49: NULL attribute");
      anvil_dispose(doc);
   }
}

static void test_anv50_raw_value_reader_is_unchanged(void) {
   anvil_document doc = ATTR_LOAD("#!aml\nx @[status=\"done\", note=\"a\\\"b\", type=bug, n=42] := 1;\n");
   if (doc) {
      const struct { const char *key, *raw; } want[] = {
         {"status", "\"done\""}, {"note", "\"a\\\"b\""}, {"type", "bug"}, {"n", "42"}};
      for (size_t i = 0; i < 4; i++) {
         char buf[32] = {0};
         anvil_attribute a = stmt_attr(doc, "x", want[i].key);
         size_t n = a ? anvil_attribute_get_value(a, buf, sizeof(buf)) : 0;
         TestBit.is_true(n == strlen(want[i].raw) && strcmp(buf, want[i].raw) == 0,
                         "ANV50: anvil_attribute_get_value still returns the raw source text");
      }
      anvil_dispose(doc);
   } else {
      TestBit.is_not_null(doc, "ANV50: loaded");
   }
}

static void test_anv51_nul_in_attribute_value(void) {
   anvil_document doc = ATTR_LOAD("#!aml\n@[m=\"p\0q\"]\nx @[s=\"a\0b\", t=after] := 1;\n");
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV51: a NUL inside a quoted attribute value loads");
   if (doc) {
      anvil_value v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "s"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_STRING && text_is(v, "a\0b", 3),
                      "ANV51: statement attribute text is 61 00 62");
      char buf[8] = {0};
      TestBit.is_equal_int(3, (long long)(v ? anvil_value_get_bytes(v, buf, sizeof(buf)) : 0),
                           "ANV51: and get_bytes reports 3");
      anvil_value after = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "t"));
      TestBit.is_true(after && text_is(after, "after", 5), "ANV51: the attribute after it is intact");
      v = anvil_attribute_get_value_handle(anvil_document_find_attribute(doc, "m"));
      TestBit.is_true(v && text_is(v, "p\0q", 3), "ANV51: module attribute text is 70 00 71");
      anvil_dispose(doc);
   }
}

static void test_anv52_undecodable_value_falls_back_to_bare(void) {
   anvil_document doc = ATTR_LOAD("#!aml\nx @[range=1..5, pair=1 2, ok=\"fine\"] := 1;\ny := 2;\n");
   TestBit.is_true(doc && !anvil_has_errors(doc),
                   "ANV52: values the scalar grammar rejects do not fail the load");
   if (doc) {
      anvil_value v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "range"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_BARE && text_is(v, "1..5", 4),
                      "ANV52: 1..5 is a BARE value of its raw text");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "pair"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_BARE && text_is(v, "1 2", 3),
                      "ANV52: so is `1 2` (a prefix that parses is not the whole value)");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "ok"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_STRING && text_is(v, "fine", 4),
                      "ANV52: and the next attribute is unaffected");
      TestBit.is_equal_int(0, (long long)(anvil_has_errors(doc)), "ANV52: no recorded errors");
      TestBit.is_true(anvil_document_find_statement(doc, "y") != NULL, "ANV52: later statements load");
      anvil_dispose(doc);
   }
}

static void test_anv53_whitespace_and_escaped_quote_scanning(void) {
   // Attribute values are scanned up to the next ',' or ']' outside a string; an escaped quote must
   // not flip that state (it used to swallow the closing ']' and everything after it).
   anvil_document doc = ATTR_LOAD("#!aml\nx @[ a = \"p,]q\" , b = \"c\\\"d]\" , e = 7 ] := 1;\ny := 2;\n");
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV53: loads");
   if (doc) {
      anvil_value v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "a"));
      TestBit.is_true(v && text_is(v, "p,]q", 4), "ANV53: ',' and ']' inside a string are content");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "b"));
      TestBit.is_true(v && text_is(v, "c\"d]", 4), "ANV53: an escaped quote does not end the string");
      v = anvil_attribute_get_value_handle(stmt_attr(doc, "x", "e"));
      TestBit.is_true(v && anvil_value_get_type(v) == ANVIL_VALUE_NUMERIC &&
                         anvil_value_get_numeric(v).as_int64 == 7, "ANV53: and later attributes parse");
      TestBit.is_true(anvil_document_find_statement(doc, "y") != NULL, "ANV53: as do later statements");
      anvil_dispose(doc);
   }
}

/* ---------------------------------------------------------------------- *
 * BR-2610-anvl-parser-001 - null / true / false are recognized only as WHOLE tokens
 * ---------------------------------------------------------------------- */
static anvil_value value_at(anvil_document doc, const char *name) {
   anvil_statement st = doc ? anvil_document_find_statement(doc, name) : NULL;
   return st ? anvil_statement_get_value(st) : NULL;
}

static void test_anv54_bare_values_starting_with_a_literal(void) {
   const char *words[] = {"nullable", "nulls", "truely", "falsey", "nullx", "true_", "false1",
                          "null-ish", "true/x", "null.v", "falsehood"};
   for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++) {
      char src[96];
      snprintf(src, sizeof(src), "#!aml\nx := %s;\ny := 1;\n", words[i]);
      anvil_document doc = anvil_load_buffer(src, strlen(src));
      anvil_value v = value_at(doc, "x");
      char text[32] = {0};
      size_t n = v ? anvil_value_get_text(v, text, sizeof(text)) : 0;
      TestBit.is_true(doc && !anvil_has_errors(doc) && v && anvil_value_get_type(v) == ANVIL_VALUE_BARE &&
                         n == strlen(words[i]) && strcmp(text, words[i]) == 0 && value_at(doc, "y"),
                      words[i]);
      if (doc) {
         anvil_dispose(doc);
      }
   }
   anvil_document q = ATTR_LOAD("#!aml\nx := \"nullable\";\nz := includes;\n");
   TestBit.is_true(q && !anvil_has_errors(q), "ANV54: the quoted and keyword-prefix rows still load");
   if (q) {
      anvil_dispose(q);
   }
}

static void test_anv55_exact_literals_are_unchanged(void) {
   // Followed by every terminator the grammar allows.
   const struct { const char *src; anvil_value_type type; } cases[] = {
      {"#!aml\nx := null;\n", ANVIL_VALUE_NULL},   {"#!aml\nx := true;\n", ANVIL_VALUE_BOOL},
      {"#!aml\nx := false;\n", ANVIL_VALUE_BOOL},  {"#!aml\nx := null ;\n", ANVIL_VALUE_NULL},
      {"#!aml\nx := true ;\n", ANVIL_VALUE_BOOL}, {"#!aml\nx := [ null, true, false ];\n", ANVIL_VALUE_ARRAY},
      {"#!aml\nx := [null,true,false];\n", ANVIL_VALUE_ARRAY}, {"#!aml\nx := ( true, null );\n", ANVIL_VALUE_TUPLE},
      {"#!aml\nx := {a := true;b := null;};\n", ANVIL_VALUE_OBJECT},
      {"#!aml\nx := { a := false; };\n", ANVIL_VALUE_OBJECT},
   };
   for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
      anvil_document doc = anvil_load_buffer(cases[i].src, strlen(cases[i].src));
      anvil_value v = value_at(doc, "x");
      TestBit.is_true(doc && !anvil_has_errors(doc) && v && anvil_value_get_type(v) == cases[i].type,
                      cases[i].src);
      if (doc) {
         anvil_dispose(doc);
      }
   }
   anvil_document doc = ATTR_LOAD("#!aml\nx := [ null, true, false ];\n");
   anvil_value arr = value_at(doc, "x");
   TestBit.is_true(arr && anvil_value_get_type(anvil_value_get_element(arr, 0)) == ANVIL_VALUE_NULL &&
                      anvil_value_get_type(anvil_value_get_element(arr, 1)) == ANVIL_VALUE_BOOL &&
                      anvil_value_get_type(anvil_value_get_element(arr, 2)) == ANVIL_VALUE_BOOL,
                   "ANV55: array elements keep their literal types");
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_anv56_whole_token_in_collections_and_objects(void) {
   anvil_document doc = ATTR_LOAD(
      "#!aml\narr := [ nullable, true, nulls ];\ntup := ( falsey, false );\nobj := { a := truely; b := null; };\n");
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV56: collections of literal-prefixed words load");
   if (doc) {
      anvil_value arr = value_at(doc, "arr");
      TestBit.is_true(arr && anvil_value_get_count(arr) == 3 &&
                         anvil_value_get_type(anvil_value_get_element(arr, 0)) == ANVIL_VALUE_BARE &&
                         anvil_value_get_type(anvil_value_get_element(arr, 1)) == ANVIL_VALUE_BOOL &&
                         anvil_value_get_type(anvil_value_get_element(arr, 2)) == ANVIL_VALUE_BARE,
                      "ANV56: array: BARE, BOOL, BARE");
      anvil_value tup = value_at(doc, "tup");
      TestBit.is_true(tup && anvil_value_get_type(anvil_value_get_element(tup, 0)) == ANVIL_VALUE_BARE &&
                         anvil_value_get_type(anvil_value_get_element(tup, 1)) == ANVIL_VALUE_BOOL,
                      "ANV56: tuple: BARE, BOOL");
      anvil_value obj = value_at(doc, "obj");
      anvil_statement a = obj ? anvil_value_find_statement(obj, "a") : NULL;
      anvil_statement b = obj ? anvil_value_find_statement(obj, "b") : NULL;
      TestBit.is_true(a && b && anvil_value_get_type(anvil_statement_get_value(a)) == ANVIL_VALUE_BARE &&
                         anvil_value_get_type(anvil_statement_get_value(b)) == ANVIL_VALUE_NULL,
                      "ANV56: object fields: BARE, NULL");
      anvil_dispose(doc);
   }
   // AMP uses the same scalar grammar.
   anvil_document amp = ATTR_LOAD("#!amp\nx := nullable;\ny := true;\n");
   TestBit.is_true(amp && !anvil_has_errors(amp), "ANV56: AMP loads `nullable` too");
   if (amp) {
      TestBit.is_true(anvil_value_get_type(value_at(amp, "x")) == ANVIL_VALUE_BARE &&
                         anvil_value_get_type(value_at(amp, "y")) == ANVIL_VALUE_BOOL, "ANV56: AMP types");
      anvil_dispose(amp);
   }
}

static void test_anv57_whole_token_in_attribute_values(void) {
   anvil_document doc = ATTR_LOAD(
      "#!aml\n@[a=nullable, b=true, c=null, d=falsey]\nx @[e=nulls, f=false, g=truely, h=null] := 1;\n");
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV57: attributes with literal-prefixed values load");
   if (doc) {
      const struct { const char *key; bool module; anvil_value_type type; const char *text; } want[] = {
         {"a", true, ANVIL_VALUE_BARE, "nullable"}, {"b", true, ANVIL_VALUE_BOOL, "true"},
         {"c", true, ANVIL_VALUE_NULL, "null"},     {"d", true, ANVIL_VALUE_BARE, "falsey"},
         {"e", false, ANVIL_VALUE_BARE, "nulls"},   {"f", false, ANVIL_VALUE_BOOL, "false"},
         {"g", false, ANVIL_VALUE_BARE, "truely"},  {"h", false, ANVIL_VALUE_NULL, "null"},
      };
      for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
         anvil_attribute a = want[i].module ? anvil_document_find_attribute(doc, want[i].key)
                                            : stmt_attr(doc, "x", want[i].key);
         anvil_value v = anvil_attribute_get_value_handle(a);
         TestBit.is_true(v && anvil_value_get_type(v) == want[i].type &&
                            text_is(v, want[i].text, strlen(want[i].text)), want[i].key);
      }
      anvil_dispose(doc);
   }
}

/* ---------------------------------------------------------------------- *
 * BR-2610-anvl-errors-001 - specific messages and real positions
 * ---------------------------------------------------------------------- */
static bool detail_of(anvil_document doc, char *msg, size_t cap, size_t *line, size_t *col) {
   anvil_error e = doc ? anvil_document_get_error(doc) : NULL;
   if (!e) {
      return false;
   }
   anvil_error_get_message(e, msg, cap);
   *line = anvil_error_get_line(e);
   *col = anvil_error_get_column(e);
   return true;
}

static void test_anv58_missing_semicolon_has_a_message(void) {
   anvil_document doc = ATTR_LOAD("#!aml\nx := 1\ny := 2;\n");
   char msg[160] = {0};
   size_t line = 0, col = 0;
   TestBit.is_true(doc && anvil_has_errors(doc) && detail_of(doc, msg, sizeof(msg), &line, &col),
                   "ANV58: a missing ';' is an error with a detail");
   TestBit.is_true(strcmp(msg, "Unknown error") != 0 && strstr(msg, "';'") != NULL,
                   "ANV58: whose message names the missing ';' (not \"Unknown error\")");
   TestBit.is_true(line == 2 && col == 7, "ANV58: and the position is unchanged (line 2, col 7)");
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_anv59_duplicate_top_level_name_has_a_position(void) {
   anvil_document doc = ATTR_LOAD("#!aml\nx := 1;\ny := 2;\n  x := 3;\n");
   char msg[200] = {0};
   size_t line = 0, col = 0;
   TestBit.is_true(doc && anvil_has_errors(doc) && detail_of(doc, msg, sizeof(msg), &line, &col),
                   "ANV59: a repeated top-level name is an error with a detail");
   TestBit.is_true(line == 4 && col == 3,
                   "ANV59: at the SECOND occurrence (line 4, col 3), not line 0 / col 0");
   TestBit.is_true(strstr(msg, "'x'") != NULL, "ANV59: the message names the identifier");
   TestBit.is_true(strstr(msg, "line 2") != NULL, "ANV59: and the line of the first occurrence");
   TestBit.is_true(strstr(msg, "Duplicate") != NULL, "ANV59: and still says it is a duplicate");
   if (doc) {
      anvil_dispose(doc);
   }
   // The first occurrence on line 2 of a shebang-less-looking file, and a duplicate in a later position.
   anvil_document d2 = ATTR_LOAD("#!aml\na := 1;\nb := { c := 1; };\nb := 2;\n");
   TestBit.is_true(d2 && anvil_has_errors(d2) && detail_of(d2, msg, sizeof(msg), &line, &col) &&
                      line == 4 && col == 1 && strstr(msg, "'b'") != NULL && strstr(msg, "line 3") != NULL,
                   "ANV59: another position (line 4, col 1, first at line 3)");
   if (d2) {
      anvil_dispose(d2);
   }
}

// One input per parser failure that is reachable from the public API: every one must report a specific
// message (never "Unknown error") at a real position.
static void test_anv60_parser_errors_have_specific_messages(void) {
   const char *bad[] = {
      "#!aml\nx := 1\ny := 2;\n",            // missing ';'
      "#!aml\nx := 1; ]\n",                  // stray token
      "#!aml\nx := \"open;\n",               // unterminated string
      "#!aml\nx := [];\n",                   // empty array
      "#!aml\nx := ( 1 );\n",                // one-element tuple
      "#!aml\nx := ();\n",                   // empty tuple
      "#!aml\nx := { };\n",                  // empty object
      "#!aml\n1x := 1;\n",                   // bad identifier
      "#!aml\ninclude := 1;\n",              // keyword as an identifier
      "#!aml\nx := include;\n",              // keyword as a value
      "#!aml\n/* never closed\nx := 1;\n",    // unterminated block comment (header)
      "#!aml\nx := $;\n",                    // bare '$'
      "#!amp\nx := { a := 1; };\n",          // object in AMP
      "#!aml\nx @[ := 1;\n",                 // broken attribute list
      "#!aml\nx := `open\n",                 // unterminated blob
      "#!aml\nx := 1;\nx := 2;\n",           // duplicate top-level name
   };
   for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
      anvil_document doc = anvil_load_buffer(bad[i], strlen(bad[i]));
      char msg[200] = {0};
      size_t line = 0, col = 0;
      bool have = doc && anvil_has_errors(doc) && detail_of(doc, msg, sizeof(msg), &line, &col);
      if (!have || strcmp(msg, "Unknown error") == 0 || !*msg || line == 0) {
         printf("    ANV60: input %zu (%.30s...): have=%d line=%zu col=%zu msg=\"%s\"\n", i, bad[i] + 6,
                (int)have, line, col, msg);
      }
      TestBit.is_true(have && strcmp(msg, "Unknown error") != 0 && *msg && line > 0, bad[i]);
      if (doc) {
         anvil_dispose(doc);
      }
   }
}

/* ---------------------------------------------------------------------- *
 * BR-2610-anvl-parser-002 - an unterminated block comment is an error, wherever it opens
 * ---------------------------------------------------------------------- */
// Line/column (1-based, from the start of the text) of the first occurrence of `needle` in `src`.
static void pos_of(const char *src, const char *needle, size_t *line, size_t *col) {
   const char *at = strstr(src, needle);
   *line = 1;
   *col = 1;
   for (const char *p = src; at && p < at; p++) {
      if (*p == '\n') {
         (*line)++;
         *col = 1;
      } else {
         (*col)++;
      }
   }
}

static void test_anv61_unterminated_block_comment_is_an_error(void) {
   const char *bad[] = {
      "#!aml\nx := 1; /* never closed",                       // after the first statement, at EOF
      "#!aml\nx := 1; /* never closed\ny := 2;\n",            // swallows the later statement
      "#!aml\nx := {\n  a := 1; /* never closed\n  b := 2;\n};\n", // inside an object
      "#!aml\nx := [ 1, /* never closed\n 2 ];\n",            // inside an array
      "#!aml\nx := ( 1, /* never closed\n 2 );\n",            // inside a tuple
      "#!aml\nx @[a=1, /* never closed\n b=2] := 1;\n",       // inside an attribute list
      "#!aml\nx := 1;\n/* never closed\n",                    // on its own line
      "#!amp\nx := 1; /* never closed\ny := 2;\n",            // AMP
      "#!aml\nx := 1; /*",                                    // just the opener
   };
   for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
      anvil_document doc = anvil_load_buffer(bad[i], strlen(bad[i]));
      char msg[160] = {0};
      size_t line = 0, col = 0, want_line = 0, want_col = 0;
      bool have = doc && anvil_has_errors(doc) && detail_of(doc, msg, sizeof(msg), &line, &col);
      pos_of(bad[i], "/*", &want_line, &want_col);
      if (!have || strstr(msg, "Unterminated") == NULL || line != want_line || col != want_col) {
         printf("    ANV61: input %zu: have=%d msg=\"%s\" at %zu:%zu, want %zu:%zu\n", i, (int)have, msg,
                line, col, want_line, want_col);
      }
      TestBit.is_true(have && strstr(msg, "Unterminated block comment") != NULL && line == want_line &&
                         col == want_col, bad[i]);
      if (doc) {
         anvil_dispose(doc);
      }
   }
}

static void test_anv62_terminated_comments_still_load(void) {
   const char *good[] = {
      "#!aml\nx := 1; /* closed */",                  // closed comment ending exactly at EOF
      "#!aml\n/* header-only, closed */",             // a document that is only a comment
      "#!aml\nx := 1; /* closed */ y := 2;\n",        // between statements
      "#!aml\nx := [ 1, /* c */ 2 ];\n",              // inside an array
      "#!aml\nx := {\n /* c */ a := 1;\n};\n",        // inside an object
      "#!aml\nx @[a=1, /* c */ b=2] := 1;\n",         // inside an attribute list
      "#!aml\nx := 1; // line comment at EOF",        // a line comment is never 'unterminated'
      "#!aml\nx := 1; /* multi\nline */ y := 2;\n",
   };
   for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++) {
      anvil_document doc = anvil_load_buffer(good[i], strlen(good[i]));
      TestBit.is_true(doc && !anvil_has_errors(doc), good[i]);
      if (doc) {
         anvil_dispose(doc);
      }
   }
}

/* The terminator must stay on the same line as its value - deliberate, documented in
 * notes/document-body-parse.md ("Resolved questions" #1), pinned here for every value kind. */
static void test_anv63_terminator_must_share_the_values_line(void) {
   const char *values[] = {"1", "1.5", "\"s\"", "bare", "true", "null", "`blob`", "[ 1, 2 ]", "( 1, 2 )",
                           "{ a := 1; }"};
   for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
      char same[96], split[96], tab[96];
      snprintf(same, sizeof(same), "#!aml\nx := %s ;\ny := 2;\n", values[i]);
      snprintf(tab, sizeof(tab), "#!aml\nx := %s\t;\ny := 2;\n", values[i]);
      snprintf(split, sizeof(split), "#!aml\nx := %s\n;\ny := 2;\n", values[i]);
      anvil_document ok = anvil_load_buffer(same, strlen(same));
      anvil_document ok2 = anvil_load_buffer(tab, strlen(tab));
      anvil_document bad = anvil_load_buffer(split, strlen(split));
      char msg[120] = {0};
      size_t line = 0, col = 0;
      TestBit.is_true(ok && !anvil_has_errors(ok) && ok2 && !anvil_has_errors(ok2),
                      values[i]);
      TestBit.is_true(bad && anvil_has_errors(bad) && detail_of(bad, msg, sizeof(msg), &line, &col) &&
                         strstr(msg, "';'") != NULL,
                      "a newline before ';' is an error with the missing-';' message");
      if (ok) anvil_dispose(ok);
      if (ok2) anvil_dispose(ok2);
      if (bad) anvil_dispose(bad);
   }
   anvil_document c = ATTR_LOAD("#!aml\nx := 1; // trailing comment after the ';'\ny := 2;\n");
   TestBit.is_true(c && !anvil_has_errors(c), "a comment AFTER the ';' is fine");
   if (c) anvil_dispose(c);
   anvil_document cb = ATTR_LOAD("#!aml\nx := 1 // comment before the ';'\n;\n");
   TestBit.is_true(cb && anvil_has_errors(cb), "a comment before the ';' is an error");
   if (cb) anvil_dispose(cb);
}

/* ---------------------------------------------------------------------- *
 * BR-2610-anvl-attr-001 - an attribute value's span ends at the TOKEN, not at the next delimiter
 * ---------------------------------------------------------------------- */
static bool raw_is(anvil_attribute a, const char *want) {
   char buf[64] = {0};
   size_t n = a ? anvil_attribute_get_value(a, buf, sizeof(buf)) : 999;
   return a && n == strlen(want) && memcmp(buf, want, n) == 0;
}

// Checks one attribute (module or statement level): raw text is exactly `raw`, decoded is `type`/`text`.
static void check_attr(anvil_document doc, bool module, const char *key, const char *raw,
                       anvil_value_type type, const char *text, const char *label) {
   anvil_attribute a = module ? anvil_document_find_attribute(doc, key) : stmt_attr(doc, "x", key);
   anvil_value v = anvil_attribute_get_value_handle(a);
   TestBit.is_true(raw_is(a, raw) && v && anvil_value_get_type(v) == type &&
                      text_is(v, text, strlen(text)), label);
}

static void test_anv64_attribute_span_ends_at_the_token(void) {
   // Statement attributes, the layouts from the ticket.
   anvil_document d1 = ATTR_LOAD("#!aml\nx @[a=\"1\", b=\"2\"\n] := 1;\n");
   anvil_document d2 = ATTR_LOAD("#!aml\nx @[\n  b=\"2\"\n] := 1;\n");
   anvil_document d3 = ATTR_LOAD("#!aml\nx @[b=\"2\" ] := 1;\n");
   anvil_document d4 = ATTR_LOAD("#!aml\nx @[b=bug\t] := 1;\n");
   anvil_document d5 = ATTR_LOAD("#!aml\nx @[a=\"1\" , b=\"2\"] := 1;\n");
   if (d1) {
      check_attr(d1, false, "a", "\"1\"", ANVIL_VALUE_STRING, "1", "ANV64: @[a=\"1\", b=\"2\"<NL>]: a");
      check_attr(d1, false, "b", "\"2\"", ANVIL_VALUE_STRING, "2", "ANV64: ... b is STRING 2, raw has no newline");
   }
   if (d2) check_attr(d2, false, "b", "\"2\"", ANVIL_VALUE_STRING, "2", "ANV64: @[<NL>  b=\"2\"<NL>]");
   if (d3) check_attr(d3, false, "b", "\"2\"", ANVIL_VALUE_STRING, "2", "ANV64: a trailing space is not in the raw value");
   if (d4) check_attr(d4, false, "b", "bug", ANVIL_VALUE_BARE, "bug", "ANV64: a trailing tab is not in the raw value");
   if (d5) {
      check_attr(d5, false, "a", "\"1\"", ANVIL_VALUE_STRING, "1", "ANV64: `\"1\" ,` - not only the last attribute");
      check_attr(d5, false, "b", "\"2\"", ANVIL_VALUE_STRING, "2", "ANV64: and the one after the comma");
   }
   TestBit.is_true(d1 && d2 && d3 && d4 && d5, "ANV64: all of them load");
   anvil_document all[] = {d1, d2, d3, d4, d5};
   for (size_t i = 0; i < 5; i++) {
      if (all[i]) anvil_dispose(all[i]);
   }

   // CRLF line endings inside the list.
   anvil_document crlf = ATTR_LOAD("#!aml\r\nx @[a=\"1\",\r\n b=\"2\"\r\n] := 1;\r\n");
   TestBit.is_true(crlf && !anvil_has_errors(crlf), "ANV64: a CRLF attribute list loads");
   if (crlf) {
      check_attr(crlf, false, "a", "\"1\"", ANVIL_VALUE_STRING, "1", "ANV64: CRLF: a");
      check_attr(crlf, false, "b", "\"2\"", ANVIL_VALUE_STRING, "2", "ANV64: CRLF: b, newline before ']'");
      anvil_dispose(crlf);
   }

   // Whitespace after '=' (a newline included) was never a problem; pinned.
   anvil_document lead = ATTR_LOAD("#!aml\nx @[a =\n  \"1\" , b =\t\"2\"] := 1;\n");
   if (lead) {
      check_attr(lead, false, "a", "\"1\"", ANVIL_VALUE_STRING, "1", "ANV64: a newline after '=' is skipped");
      check_attr(lead, false, "b", "\"2\"", ANVIL_VALUE_STRING, "2", "ANV64: and so is a tab");
      anvil_dispose(lead);
   } else {
      TestBit.is_not_null(lead, "ANV64: whitespace after '=' loads");
   }

   // Unchanged: a bare value with internal non-whitespace characters, numbers, an escaped quote and
   // a ']' inside a string.
   anvil_document keep = ATTR_LOAD(
      "#!aml\nx @[range=1..5\n, n=42 , s=\"c\\\"d]\"\n, t=\"a b\" ,\n u=1.5\n] := 1;\n");
   TestBit.is_true(keep && !anvil_has_errors(keep), "ANV64: mixed layouts load");
   if (keep) {
      check_attr(keep, false, "range", "1..5", ANVIL_VALUE_BARE, "1..5", "ANV64: range=1..5 is unchanged");
      check_attr(keep, false, "n", "42", ANVIL_VALUE_NUMERIC, "42", "ANV64: n=42");
      check_attr(keep, false, "s", "\"c\\\"d]\"", ANVIL_VALUE_STRING, "c\"d]", "ANV64: escaped quote and ']' in a string");
      check_attr(keep, false, "t", "\"a b\"", ANVIL_VALUE_STRING, "a b", "ANV64: internal space is kept");
      check_attr(keep, false, "u", "1.5", ANVIL_VALUE_NUMERIC, "1.5", "ANV64: u=1.5");
      anvil_dispose(keep);
   }
}

static void test_anv65_module_attribute_span_ends_at_the_token(void) {
   const char *layouts[] = {
      "#!aml\n@[a=\"1\", b=\"2\"\n]\nx := 1;\n",
      "#!aml\n@[\n  a=\"1\",\n  b=\"2\"\n]\nx := 1;\n",
      "#!aml\n@[a=\"1\" , b=\"2\" ]\nx := 1;\n",
      "#!aml\r\n@[a=\"1\",\r\n b=\"2\"\r\n]\r\nx := 1;\r\n",
   };
   for (size_t i = 0; i < sizeof(layouts) / sizeof(layouts[0]); i++) {
      anvil_document doc = anvil_load_buffer(layouts[i], strlen(layouts[i]));
      TestBit.is_true(doc && !anvil_has_errors(doc), "ANV65: module attributes load");
      if (doc) {
         check_attr(doc, true, "a", "\"1\"", ANVIL_VALUE_STRING, "1", "ANV65: module a");
         check_attr(doc, true, "b", "\"2\"", ANVIL_VALUE_STRING, "2", "ANV65: module b");
         anvil_dispose(doc);
      }
   }
   anvil_document bare = ATTR_LOAD("#!aml\n@[kind=bug\t,\n  range=1..5\n]\nx := 1;\n");
   if (bare) {
      check_attr(bare, true, "kind", "bug", ANVIL_VALUE_BARE, "bug", "ANV65: module bare value, tab before ','");
      check_attr(bare, true, "range", "1..5", ANVIL_VALUE_BARE, "1..5", "ANV65: module range=1..5 unchanged");
      anvil_dispose(bare);
   } else {
      TestBit.is_not_null(bare, "ANV65: loads");
   }
}

/* ---------------------------------------------------------------------- *
 * ANV66 — this build's WITH_ASL setting is reported correctly. Default
 * test build is WITH_ASL=0 (see test/unit/Makefile); building this suite
 * with WITH_ASL=1 should flip the expectation accordingly.
 * ---------------------------------------------------------------------- */
static void test_anv66_script_enabled_reports_build_flag(void) {
#if WITH_ASL
   TestBit.is_true(anvil_is_script_enabled(), "ANV66: script support reported enabled (WITH_ASL=1)");
#else
   TestBit.is_false(anvil_is_script_enabled(),
                     "ANV66: script support reported disabled (WITH_ASL=0)");
#endif
}

/* ---------------------------------------------------------------------- *
 * ANV67 — a '#!asl' document is rejected loudly, at header-scan time,
 * when this build has no AnvlScript support (WITH_ASL=0) — regardless of
 * whether the document contains a function declaration at all.
 * ---------------------------------------------------------------------- */
static void test_anv67_asl_rejected_without_with_asl(void) {
#if !WITH_ASL
   anvil_document doc = anvil_load(fixture_path("anvil_err_header_asl_not_supported.anvl"));
   TestBit.is_not_null(doc, "ANV67: document handle still returned despite the error");
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), "ANV67: errors recorded");
   TestBit.is_equal_int(ANVIL_ERR_HEADER, anvil_get_error(doc),
                        "ANV67: error category is ANVIL_ERR_HEADER");
   anvil_dispose(doc);
#else
   TestBit.skip("ANV67: this build has WITH_ASL=1, nothing to reject");
#endif
}

/* ---------------------------------------------------------------------- *
 * ANV68-71 (BR-2610-anvl-io-001) - a root file that cannot be read reports the
 * specific IO code's message through the public error API, not an empty one.
 * The messages are unique per code, so equality with anvl_error_code_message
 * identifies the code.
 * ---------------------------------------------------------------------- */
static void expect_io_message(anvil_document doc, anvl_err_code code, const char *tag) {
   TestBit.is_not_null(doc, tag);
   if (!doc) {
      return;
   }
   TestBit.is_equal_int(ANVIL_ERR_IO, anvil_get_error(doc), tag);
   anvil_error err = anvil_document_get_error(doc);
   TestBit.is_not_null(err, tag);
   if (err) {
      char buf[128];
      size_t n = anvil_error_get_message(err, buf, sizeof buf);
      const char *want = anvl_error_code_message(code);
      TestBit.is_equal_int((long long)strlen(want), (long long)n, tag);
      TestBit.is_equal_int(0, strcmp(want, buf), tag);
   }
   anvil_dispose(doc);
}

static void test_anv68_missing_root_file_code(void) {
   expect_io_message(anvil_load(fixture_path("anvil_nonexistent_file_xyz.anvl")),
                     ANVL_ERR_IO_FILE_NOT_FOUND, "ANV68: a missing root reports FILE_NOT_FOUND");
   expect_io_message(anvil_load("../../test/fixtures/no_such_dir/x.anvl"),
                     ANVL_ERR_IO_FILE_NOT_FOUND, "ANV68: a missing directory reports FILE_NOT_FOUND");
}

static void test_anv69_directory_root_code(void) {
   expect_io_message(anvil_load("../../test/fixtures"), ANVL_ERR_IO_FILE_READ,
                     "ANV69: a directory as the root reports FILE_READ");
}

static void test_anv70_unreadable_root_code(void) {
   if (geteuid() == 0) {
      TestBit.is_true(true, "ANV70: skipped as root (permissions are not enforced)");
      return;
   }
   char path[] = "/tmp/anvl_io001_XXXXXX";
   int fd = mkstemp(path);
   TestBit.is_true(fd >= 0, "ANV70: temp file created");
   if (fd < 0) {
      return;
   }
   close(fd);
   chmod(path, 0);
   expect_io_message(anvil_load(path), ANVL_ERR_IO_FILE_READ,
                     "ANV70: a file without read permission reports FILE_READ");
   unlink(path);
}

static void test_anv71_invalid_path_code(void) {
   expect_io_message(anvil_load(NULL), ANVL_ERR_IO_INVALID_PATH,
                     "ANV71: a NULL path reports INVALID_PATH");
   expect_io_message(anvil_load(""), ANVL_ERR_IO_INVALID_PATH,
                     "ANV71: an empty path reports INVALID_PATH");
}
/* ---------------------------------------------------------------------- *
 * ANV72-75 (BR-2610-anvl-004) - document identity for include-cycle detection is
 * the normalised path: a bare root name, "./name", "dir/../name" and "dir//name"
 * spellings of one file are one document.
 * ---------------------------------------------------------------------- */
static void put_file(const char *dir, const char *name, const char *text) {
   char path[512];
   snprintf(path, sizeof path, "%s/%s", dir, name);
   FILE *f = fopen(path, "wb");
   if (f) {
      fputs(text, f);
      fclose(f);
   }
}

// Loads `root` with the working directory set to a fresh temp directory holding `files`
// (name, text pairs, NULL-terminated); returns the document, and restores the directory.
typedef struct { const char *name; const char *text; } tmp_file;
static anvil_document load_in_tmpdir(const tmp_file *files, const char *root, char *dir_out) {
   char cwd[512];
   if (!getcwd(cwd, sizeof cwd)) {
      return NULL;
   }
   char dir[] = "/tmp/anvl_bare_XXXXXX";
   if (!mkdtemp(dir)) {
      return NULL;
   }
   char sub[600];
   snprintf(sub, sizeof sub, "%s/sub", dir);
   mkdir(sub, 0755);
   for (const tmp_file *f = files; f->name; f++) {
      put_file(dir, f->name, f->text);
   }
   if (chdir(dir) != 0) {
      return NULL;
   }
   anvil_document doc = anvil_load(root);
   (void)chdir(cwd);
   strcpy(dir_out, dir);
   return doc;
}

static void rm_tmpdir(const tmp_file *files, const char *dir) {
   char path[640];
   for (const tmp_file *f = files; f->name; f++) {
      snprintf(path, sizeof path, "%s/%s", dir, f->name);
      unlink(path);
   }
   snprintf(path, sizeof path, "%s/sub", dir);
   rmdir(path);
   rmdir(dir);
}

static void expect_cycle(const tmp_file *files, const char *root, const char *tag) {
   char dir[64];
   anvil_document doc = load_in_tmpdir(files, root, dir);
   TestBit.is_not_null(doc, tag);
   if (doc) {
      TestBit.is_equal_int(ANVIL_ERR_INCLUDE, anvil_get_error(doc), tag);
      anvil_error err = anvil_document_get_error(doc);
      char buf[128] = "";
      if (err) {
         anvil_error_get_message(err, buf, sizeof buf);
      }
      TestBit.is_equal_int(0, strcmp(anvl_error_code_message(ANVL_ERR_INCLUDE_CYCLIC), buf), tag);
      anvil_dispose(doc);
   }
   rm_tmpdir(files, dir);
}

static void test_anv72_bare_root_include_cycles(void) {
   const tmp_file self[] = {{"s.anvl", "include \"s.anvl\";\nx := 1;\n"}, {NULL, NULL}};
   expect_cycle(self, "s.anvl", "ANV72: a bare root that includes itself is a cycle");
   const tmp_file mutual[] = {{"a.anvl", "include \"b.anvl\";\na := 1;\n"},
                              {"b.anvl", "include \"a.anvl\";\nb := 1;\n"}, {NULL, NULL}};
   expect_cycle(mutual, "a.anvl", "ANV72: a bare root in a mutual cycle");
   expect_cycle(mutual, "./a.anvl", "ANV72: the same cycle from ./a.anvl");
   const tmp_file three[] = {{"a.anvl", "include \"b.anvl\";\na := 1;\n"},
                             {"b.anvl", "include \"c.anvl\";\nb := 1;\n"},
                             {"c.anvl", "include \"a.anvl\";\nc := 1;\n"}, {NULL, NULL}};
   expect_cycle(three, "a.anvl", "ANV72: a bare root in a three-document cycle");
}

static void test_anv73_other_spellings_are_the_same_document(void) {
   const tmp_file dot_self[] = {{"s.anvl", "include \"./s.anvl\";\nx := 1;\n"}, {NULL, NULL}};
   expect_cycle(dot_self, "s.anvl", "ANV73: bare root including ./itself");
   const tmp_file dot_mutual[] = {{"a.anvl", "include \"./b.anvl\";\na := 1;\n"},
                                  {"b.anvl", "include \"./a.anvl\";\nb := 1;\n"}, {NULL, NULL}};
   expect_cycle(dot_mutual, "a.anvl", "ANV73: ./ spelling in a mutual cycle, bare root");
   expect_cycle(dot_mutual, "sub/../a.anvl", "ANV73: a root spelled sub/../a.anvl");
   const tmp_file up[] = {{"a.anvl", "include \"sub/../a.anvl\";\na := 1;\n"}, {NULL, NULL}};
   expect_cycle(up, "a.anvl", "ANV73: include spelled sub/../a.anvl");
   const tmp_file slashes[] = {{"a.anvl", "include \".//a.anvl\";\na := 1;\n"}, {NULL, NULL}};
   expect_cycle(slashes, "a.anvl", "ANV73: include spelled .//a.anvl");
}

static void test_anv74_no_false_cycles(void) {
   char dir[64];
   // a diamond: root -> b, c; b -> d; c -> d
   const tmp_file diamond[] = {{"r.anvl", "include \"b.anvl\";\ninclude \"c.anvl\";\nr := 1;\n"},
                               {"b.anvl", "include \"d.anvl\";\nb := 1;\n"},
                               {"c.anvl", "include \"d.anvl\";\nc := 1;\n"},
                               {"d.anvl", "d := 1;\n"}, {NULL, NULL}};
   anvil_document doc = load_in_tmpdir(diamond, "r.anvl", dir);
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV74: a diamond under a bare root is no cycle");
   anvil_dispose(doc);
   rm_tmpdir(diamond, dir);
   // the same file name in two directories is two documents
   const tmp_file samename[] = {{"a.anvl", "include \"sub/a.anvl\";\nx := 1;\n"},
                                {"sub/a.anvl", "y := 2;\n"}, {NULL, NULL}};
   // (sub/a.anvl cannot be written by put_file's flat names, so build it here)
   char cwd[512];
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV74: cwd");
   char d2[] = "/tmp/anvl_bare_XXXXXX";
   TestBit.is_true(mkdtemp(d2) != NULL, "ANV74: temp dir");
   char sub[600];
   snprintf(sub, sizeof sub, "%s/sub", d2);
   mkdir(sub, 0755);
   put_file(d2, "a.anvl", samename[0].text);
   put_file(d2, "sub/a.anvl", samename[1].text);
   TestBit.is_equal_int(0, chdir(d2), "ANV74: chdir");
   doc = anvil_load("a.anvl");
   (void)chdir(cwd);
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV74: ./a.anvl and sub/a.anvl are two documents");
   anvil_dispose(doc);
   char p[640];
   snprintf(p, sizeof p, "%s/sub/a.anvl", d2);
   unlink(p);
   snprintf(p, sizeof p, "%s/a.anvl", d2);
   unlink(p);
   // a parent-relative include of a different file is no cycle either: sub/a.anvl -> ../a.anvl
   put_file(d2, "sub/a.anvl", "include \"../a.anvl\";\ny := 2;\n");
   put_file(d2, "a.anvl", "x := 1;\n");
   TestBit.is_equal_int(0, chdir(d2), "ANV74: chdir again");
   doc = anvil_load("sub/a.anvl");
   (void)chdir(cwd);
   TestBit.is_true(doc && !anvil_has_errors(doc), "ANV74: sub/a.anvl including ../a.anvl is no cycle");
   anvil_dispose(doc);
   snprintf(p, sizeof p, "%s/sub/a.anvl", d2);
   unlink(p);
   snprintf(p, sizeof p, "%s/a.anvl", d2);
   unlink(p);
   rmdir(sub);
   rmdir(d2);
}

static void test_anv75_directory_part_cycles_unchanged(void) {
   // with a directory part the cycle was already found; it still is
   char cwd[512];
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV75: cwd");
   char d[] = "/tmp/anvl_bare_XXXXXX";
   TestBit.is_true(mkdtemp(d) != NULL, "ANV75: temp dir");
   put_file(d, "a.anvl", "include \"b.anvl\";\na := 1;\n");
   put_file(d, "b.anvl", "include \"a.anvl\";\nb := 1;\n");
   char root[640];
   snprintf(root, sizeof root, "%s/a.anvl", d);
   anvil_document doc = anvil_load(root);
   TestBit.is_true(doc != NULL, "ANV75: loaded");
   if (doc) {
      TestBit.is_equal_int(ANVIL_ERR_INCLUDE, anvil_get_error(doc), "ANV75: absolute root still a cycle");
      anvil_dispose(doc);
   }
   unlink(root);
   snprintf(root, sizeof root, "%s/b.anvl", d);
   unlink(root);
   rmdir(d);
}

/* ---------------------------------------------------------------------- *
 * ANV76-79 (BR-2611-anvl-errors-001) - an include error is reported at the `include` keyword of the
 * statement that caused it, in the document that holds that statement, not at 1:1 of the root.
 * ---------------------------------------------------------------------- */
static void expect_include_error_at(const tmp_file *files, const char *root, int code, size_t line,
                                    size_t col, const char *tag) {
   char dir[64];
   anvil_document doc = load_in_tmpdir(files, root, dir);
   TestBit.is_not_null(doc, tag);
   if (doc) {
      TestBit.is_equal_int(ANVIL_ERR_INCLUDE, anvil_get_error(doc), tag);
      anvil_error err = doc ? anvil_document_get_error(doc) : NULL;
      char buf[128] = "";
      anvil_error_get_message(err, buf, sizeof buf);
      TestBit.is_equal_int(0, strcmp(anvl_error_code_message((anvl_err_code)code), buf), tag);
      TestBit.is_equal_int((long long)line, (long long)anvil_error_get_line(err), tag);
      TestBit.is_equal_int((long long)col, (long long)anvil_error_get_column(err), tag);
      anvil_dispose(doc);
   }
   rm_tmpdir(files, dir);
}

static void test_anv76_include_not_found_is_at_the_include_keyword(void) {
   const tmp_file second_line[] = {{"r.anvl", "// c\ninclude \"nope.anvl\";\n"}, {NULL, NULL}};
   expect_include_error_at(second_line, "r.anvl", ANVL_ERR_INCLUDE_FILE_NOT_FOUND, 2, 1,
                           "ANV76: second line, column 1");
   const tmp_file after_comment[] = {{"r.anvl", "// c\n  include \"nope.anvl\";\nx := 1;\n"}, {NULL, NULL}};
   expect_include_error_at(after_comment, "r.anvl", ANVL_ERR_INCLUDE_FILE_NOT_FOUND, 2, 3,
                           "ANV76: after a comment, indented");
   const tmp_file same_line[] = {{"r.anvl", "include \"a.anvl\"; include \"nope.anvl\";\n"},
                                 {"a.anvl", "a := 1;\n"}, {NULL, NULL}};
   expect_include_error_at(same_line, "r.anvl", ANVL_ERR_INCLUDE_FILE_NOT_FOUND, 1, 19,
                           "ANV76: two includes on one line, the second one fails");
   const tmp_file tab[] = {{"r.anvl", "include \"a.anvl\";\n\tinclude \"nope.anvl\";\n"},
                           {"a.anvl", "a := 1;\n"}, {NULL, NULL}};
   expect_include_error_at(tab, "r.anvl", ANVL_ERR_INCLUDE_FILE_NOT_FOUND, 2, 2,
                           "ANV76: a tab counts as one byte");
   // "/* \xc3\xa9 */ " is nine bytes: the column counts bytes, not characters
   const tmp_file bytes[] = {{"r.anvl", "/* \xc3\xa9 */ include \"nope.anvl\";\n"}, {NULL, NULL}};
   expect_include_error_at(bytes, "r.anvl", ANVL_ERR_INCLUDE_FILE_NOT_FOUND, 1, 10,
                           "ANV76: the column counts bytes");
}

static void test_anv77_include_cycle_is_at_the_closing_include(void) {
   const tmp_file self[] = {{"s.anvl", "// c\ninclude \"s.anvl\";\nx := 1;\n"}, {NULL, NULL}};
   expect_include_error_at(self, "s.anvl", ANVL_ERR_INCLUDE_CYCLIC, 2, 1,
                           "ANV77: a self include, second line");
   // the include that closes the cycle is the one in b.anvl, line 3
   const tmp_file mutual[] = {{"a.anvl", "include \"b.anvl\";\na := 1;\n"},
                              {"b.anvl", "\n\ninclude \"a.anvl\";\nb := 1;\n"}, {NULL, NULL}};
   expect_include_error_at(mutual, "a.anvl", ANVL_ERR_INCLUDE_CYCLIC, 3, 1,
                           "ANV77: mutual cycle, reported where b.anvl includes a.anvl");
}

static void test_anv78_include_path_too_long_is_at_the_include_keyword(void) {
   static char text[1200];
   int n = snprintf(text, sizeof text, "// c\n   include \"");
   memset(text + n, 'b', 1100);
   strcpy(text + n + 1100, "\";\n");
   const tmp_file files[] = {{"r.anvl", text}, {NULL, NULL}};
   expect_include_error_at(files, "r.anvl", ANVL_ERR_INVALID_ARGUMENT, 2, 4,
                           "ANV78: a joined path of 1024 bytes or more");
}

static void test_anv79_include_error_in_an_included_document_is_positioned_in_it(void) {
   const tmp_file files[] = {{"r.anvl", "include \"m.anvl\";\nx := 1;\n"},
                             {"m.anvl", "\n  include \"nope.anvl\";\nm := 1;\n"}, {NULL, NULL}};
   expect_include_error_at(files, "r.anvl", ANVL_ERR_INCLUDE_FILE_NOT_FOUND, 2, 3,
                           "ANV79: a missing include inside an included document");
   // the other include errors keep the position they already had
   const tmp_file amp[] = {{"r.amp", "#!amp\ninclude \"a.anvl\";\n"}, {NULL, NULL}};
   char dir[64];
   anvil_document doc = load_in_tmpdir(amp, "r.amp", dir);
   anvil_error err = doc ? anvil_document_get_error(doc) : NULL;
   TestBit.is_true(err && anvil_error_get_line(err) == 2 && anvil_error_get_column(err) == 1,
                   "ANV79: include in AMP stays at its keyword (2:1)");
   anvil_dispose(doc);
   rm_tmpdir(amp, dir);
}

/* ---------------------------------------------------------------------- *
 * ANV80-84 (FR-2611-anvl-errors-001) - the error carries the source of the document it occurred in:
 * the path it was opened by, empty for the root.
 * ---------------------------------------------------------------------- */
static void source_of(anvil_error err, char *out, size_t cap) {
   out[0] = '?';
   out[1] = '\0';
   if (err) {
      anvil_error_get_source(err, out, cap);
   }
}

static void expect_error_in(const tmp_file *files, const char *root, int category,
                            const char *source, size_t line, size_t col, const char *tag) {
   char dir[64];
   anvil_document doc = load_in_tmpdir(files, root, dir);
   TestBit.is_not_null(doc, tag);
   if (doc) {
      TestBit.is_equal_int(category, anvil_get_error(doc), tag);
      anvil_error err = anvil_document_get_error(doc);
      char got[256];
      source_of(err, got, sizeof got);
      TestBit.is_equal_int(0, strcmp(source, got), tag);
      TestBit.is_equal_int((long long)strlen(source), (long long)(err ? anvil_error_get_source(err, NULL, 0) : 0), tag);
      TestBit.is_equal_int((long long)line, (long long)anvil_error_get_line(err), tag);
      TestBit.is_equal_int((long long)col, (long long)anvil_error_get_column(err), tag);
      anvil_dispose(doc);
   }
   rm_tmpdir(files, dir);
}

static void test_anv80_root_error_has_an_empty_source(void) {
   const tmp_file syntax[] = {{"r.anvl", "x := 1e;\n"}, {NULL, NULL}};
   expect_error_in(syntax, "r.anvl", ANVIL_ERR_SYNTAX, "", 1, 6, "ANV80: a syntax error in the root");
   const tmp_file missing[] = {{"r.anvl", "include \"nope.anvl\";\n"}, {NULL, NULL}};
   expect_error_in(missing, "r.anvl", ANVIL_ERR_INCLUDE, "", 1, 1, "ANV80: a missing include of the root");
   const tmp_file in_dir[] = {{"sub/r.anvl", "x := 1e;\n"}, {NULL, NULL}};
   expect_error_in(in_dir, "sub/r.anvl", ANVIL_ERR_SYNTAX, "", 1, 6, "ANV80: a root in a directory");
   const char *buf = "#!aml\nx := 1e;\n";
   anvil_document doc = anvil_load_buffer(buf, strlen(buf));
   char got[64];
   source_of(doc ? anvil_document_get_error(doc) : NULL, got, sizeof got);
   TestBit.is_equal_int(0, strcmp("", got), "ANV80: an error in a buffer load has an empty source");
   anvil_dispose(doc);
   // the root is the only document with an empty source: its included document's error is not empty
   const tmp_file both[] = {{"r.anvl", "include \"c.anvl\";\nx := 1e;\n"}, {"c.anvl", "c := 1;\n"}, {NULL, NULL}};
   expect_error_in(both, "r.anvl", ANVIL_ERR_SYNTAX, "", 2, 6, "ANV80: a root error after a good include");
   const tmp_file child[] = {{"r.anvl", "include \"c.anvl\";\n"}, {"c.anvl", "c := 1e;\n"}, {NULL, NULL}};
   char d2[64];
   doc = load_in_tmpdir(child, "r.anvl", d2);
   anvil_error err = doc ? anvil_document_get_error(doc) : NULL;
   TestBit.is_true(err && anvil_error_get_source(err, NULL, 0) > 0,
                   "ANV80: an included document's error has a non-empty source");
   anvil_dispose(doc);
   rm_tmpdir(child, d2);
}

static void test_anv81_error_in_a_nested_include_names_its_document(void) {
   // root -> sub/m.anvl -> ../sub/n.anvl (a syntax error on line 3): two levels deep
   const tmp_file files[] = {{"r.anvl", "include \"sub/m.anvl\";\nx := 1;\n"},
                             {"sub/m.anvl", "\ninclude \"../sub/n.anvl\";\nm := 1;\n"},
                             {"sub/n.anvl", "// leaf\n\nn := 1e;\n"}, {NULL, NULL}};
   expect_error_in(files, "r.anvl", ANVIL_ERR_SYNTAX, "./sub/../sub/n.anvl", 3, 6,
                   "ANV81: the source is the path the document was opened by");
   const tmp_file one[] = {{"r.anvl", "include \"c.anvl\";\n"}, {"c.anvl", "\n\nn := 1e;\n"}, {NULL, NULL}};
   expect_error_in(one, "r.anvl", ANVIL_ERR_SYNTAX, "./c.anvl", 3, 6, "ANV81: one level deep");
   const tmp_file shebang[] = {{"r.anvl", "include \"c.anvl\";\n"}, {"c.anvl", "#!zzz\nq := 1;\n"}, {NULL, NULL}};
   expect_error_in(shebang, "r.anvl", ANVIL_ERR_INCLUDE, "./c.anvl", 1, 1,
                   "ANV81: an invalid shebang is the included document's own error");
}

static void test_anv82_missing_include_inside_an_include(void) {
   const tmp_file files[] = {{"r.anvl", "include \"m.anvl\";\nx := 1;\n"},
                             {"m.anvl", "\n  include \"nope.anvl\";\nm := 1;\n"}, {NULL, NULL}};
   expect_error_in(files, "r.anvl", ANVIL_ERR_INCLUDE, "./m.anvl", 2, 3,
                   "ANV82: the including document is the source");
}

static void test_anv83_cycle_is_attributed_to_the_closing_document(void) {
   const tmp_file files[] = {{"a.anvl", "include \"b.anvl\";\na := 1;\n"},
                             {"b.anvl", "\n\ninclude \"a.anvl\";\nb := 1;\n"}, {NULL, NULL}};
   expect_error_in(files, "a.anvl", ANVIL_ERR_INCLUDE, "./b.anvl", 3, 1,
                   "ANV83: a cycle is reported in the document that closes it");
   const tmp_file self[] = {{"s.anvl", "include \"s.anvl\";\n"}, {NULL, NULL}};
   expect_error_in(self, "s.anvl", ANVIL_ERR_INCLUDE, "", 1, 1, "ANV83: a self include is in the root");
}

static void test_anv84_source_buffer_convention(void) {
   const tmp_file files[] = {{"r.anvl", "include \"c.anvl\";\n"}, {"c.anvl", "\n\nn := 1e;\n"}, {NULL, NULL}};
   char dir[64];
   anvil_document doc = load_in_tmpdir(files, "r.anvl", dir);
   anvil_error err = doc ? anvil_document_get_error(doc) : NULL;
   TestBit.is_not_null(err, "ANV84: error");
   if (err) {
      char small[4] = "zzz";
      TestBit.is_equal_int(8, (long long)anvil_error_get_source(err, small, sizeof small),
                           "ANV84: the full length is returned for a short buffer");
      TestBit.is_equal_int(0, strcmp("./c", small), "ANV84: truncated and NUL-terminated");
      TestBit.is_equal_int(8, (long long)anvil_error_get_source(err, NULL, 0), "ANV84: size query");
   }
   char one[8] = "q";
   TestBit.is_equal_int(0, (long long)anvil_error_get_source(NULL, one, sizeof one),
                        "ANV84: NULL error is empty");
   TestBit.is_equal_int(0, (int)one[0], "ANV84: NULL error writes an empty string");
   anvil_dispose(doc);
   rm_tmpdir(files, dir);
}

static void test_anv85_resolver_errors_name_their_document(void) {
   // a duplicate top-level name is reported at the second occurrence, which is in the included document
   const tmp_file dup[] = {{"r.anvl", "include \"c.anvl\";\nx := 2;\n"}, {"c.anvl", "\n\nx := 1;\n"}, {NULL, NULL}};
   expect_error_in(dup, "r.anvl", ANVIL_ERR_RESOLVE, "./c.anvl", 3, 1,
                   "ANV85: a duplicate identifier is attributed to the document that holds it");
   // an inheritance error is reported at the base name of the deriving statement, in its document
   const tmp_file inherit[] = {{"r.anvl", "include \"c.anvl\";\nq := 1;\n"},
                               {"c.anvl", "\n\nz : q := { a := 1; };\n"}, {NULL, NULL}};
   expect_error_in(inherit, "r.anvl", ANVIL_ERR_RESOLVE, "./c.anvl", 3, 5,
                   "ANV85: an inheritance error in an included document");
   const tmp_file in_root[] = {{"r.anvl", "include \"c.anvl\";\nz : q := { a := 1; };\n"},
                               {"c.anvl", "q := 1;\n"}, {NULL, NULL}};
   expect_error_in(in_root, "r.anvl", ANVIL_ERR_RESOLVE, "", 2, 5,
                   "ANV85: the same error in the root has an empty source");
}

/* ---------------------------------------------------------------------- *
 * ANV86-83 (BR-2611-anvl-include-001) - document identity is the canonical (symbolic-link-free)
 * path, the root's included: a root that reaches itself by another spelling (absolute, ./, ../, a
 * symbolic link) is the same include cycle, with the position the relative spelling reports.
 * ---------------------------------------------------------------------- */
typedef struct {
   int category;
   int code;
   usize line, col;
   bool errored;
} include_outcome;

static include_outcome load_outcome(const char *root) {
   include_outcome o = {0, 0, 0, 0, false};
   anvil_document doc = anvil_load(root);
   if (!doc) {
      return o;
   }
   o.category = anvil_get_error(doc);
   anvil_error err = anvil_document_get_error(doc);
   if (err) {
      o.errored = true;
      char msg[128] = "";
      anvil_error_get_message(err, msg, sizeof msg);
      if (strcmp(msg, anvl_error_code_message(ANVL_ERR_INCLUDE_CYCLIC)) == 0) {
         o.code = (int)ANVL_ERR_INCLUDE_CYCLIC;
      } else if (strcmp(msg, anvl_error_code_message(ANVL_ERR_INCLUDE_FILE_NOT_FOUND)) == 0) {
         o.code = (int)ANVL_ERR_INCLUDE_FILE_NOT_FOUND;
      } else {
         o.code = -1;
      }
      o.line = (usize)anvil_error_get_line(err);
      o.col = (usize)anvil_error_get_column(err);
   }
   anvil_dispose(doc);
   return o;
}

static void expect_cycle_at(include_outcome o, usize line, const char *tag) {
   TestBit.is_equal_int(ANVIL_ERR_INCLUDE, o.category, tag);
   TestBit.is_true(o.errored, tag);
   TestBit.is_equal_int((int)ANVL_ERR_INCLUDE_CYCLIC, o.code, tag);
   TestBit.is_equal_int((int)line, (int)o.line, tag);
   TestBit.is_equal_int(1, (int)o.col, tag);
}

// A fresh directory with sub/ (resolved through realpath, so /tmp being a link does not matter).
static bool make_dir(char *dir, usize size) {
   char t[] = "/tmp/anvl_canon_XXXXXX";
   if (!mkdtemp(t) || !realpath(t, dir) || strlen(dir) + 8 >= size) {
      return false;
   }
   char sub[700];
   snprintf(sub, sizeof sub, "%s/sub", dir);
   return mkdir(sub, 0755) == 0;
}

static void rm_all(const char *dir, const char *const *names) {
   char p[800];
   for (; *names; names++) {
      snprintf(p, sizeof p, "%s/%s", dir, *names);
      unlink(p);
   }
   snprintf(p, sizeof p, "%s/sub", dir);
   rmdir(p);
   rmdir(dir);
}

static void put_at(const char *dir, const char *name, const char *text) {
   put_file(dir, name, text);
}

static void test_anv86_root_includes_itself_by_absolute_path(void) {
   char dir[600], abs[700], rel[700], text[800];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV86: dir");
   snprintf(abs, sizeof abs, "%s/root.anvl", dir);
   snprintf(text, sizeof text, "include \"%s\";\na := 1;\n", abs);
   put_at(dir, "root.anvl", text);
   expect_cycle_at(load_outcome(abs), 1, "ANV86: absolute root, absolute include");
   char cwd[512];
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV86: cwd");
   TestBit.is_equal_int(0, chdir(dir), "ANV86: chdir");
   snprintf(rel, sizeof rel, "root.anvl");
   expect_cycle_at(load_outcome(rel), 1, "ANV86: relative root, absolute include");
   expect_cycle_at(load_outcome("./root.anvl"), 1, "ANV86: ./ root, absolute include");
   expect_cycle_at(load_outcome("sub/../root.anvl"), 1, "ANV86: sub/../ root, absolute include");
   (void)chdir(cwd);
   const char *names[] = {"root.anvl", NULL};
   rm_all(dir, names);
}

static void test_anv87_absolute_spelling_reports_what_the_relative_one_does(void) {
   char dir[600], abs[700], text[800], cwd[512];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV87: dir");
   snprintf(abs, sizeof abs, "%s/root.anvl", dir);
   put_at(dir, "root.anvl", "include \"root.anvl\";\nx := 1;\n");
   put_at(dir, "other.anvl", "x := 1;\n");
   include_outcome by_abs = load_outcome(abs);
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV87: cwd");
   TestBit.is_equal_int(0, chdir(dir), "ANV87: chdir");
   include_outcome by_rel = load_outcome("root.anvl");
   (void)chdir(cwd);
   expect_cycle_at(by_rel, 1, "ANV87: relative root, relative include");
   expect_cycle_at(by_abs, 1, "ANV87: absolute root, relative include: same error, same position");
   // a root whose include is on line 3: the position is the include keyword's
   snprintf(text, sizeof text, "#!aml\n\ninclude \"%s\";\ny := 1;\n", abs);
   put_at(dir, "root.anvl", text);
   expect_cycle_at(load_outcome(abs), 3, "ANV87: the include keyword's line");
   const char *names[] = {"root.anvl", "other.anvl", NULL};
   rm_all(dir, names);
}

static void test_anv88_dot_dot_spelling_of_the_root(void) {
   char dir[600], abs[700], text[900], cwd[512], dirname[100];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV88: dir");
   const char *slash = strrchr(dir, '/');
   snprintf(dirname, sizeof dirname, "%s", slash + 1);
   // from inside sub/, "../root.anvl" is the root, spelled with a leading ..
   snprintf(text, sizeof text, "include \"sub/../../%s/root.anvl\";\nx := 1;\n", dirname);
   put_at(dir, "root.anvl", text);
   snprintf(abs, sizeof abs, "%s/root.anvl", dir);
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV88: cwd");
   TestBit.is_equal_int(0, chdir(dir), "ANV88: chdir");
   expect_cycle_at(load_outcome("root.anvl"), 1, "ANV88: bare root, include goes up and back down");
   (void)chdir(cwd);
   put_at(dir, "root.anvl", "include \"root.anvl\";\nx := 1;\n");
   TestBit.is_equal_int(0, chdir(dir), "ANV88: chdir sub");
   expect_cycle_at(load_outcome("./sub/../root.anvl"), 1, "ANV88: root spelled ./sub/../root.anvl, include root.anvl");
   (void)chdir("sub");
   expect_cycle_at(load_outcome("../root.anvl"), 1, "ANV88: root spelled ../root.anvl from sub");
   (void)chdir(cwd);
   const char *names[] = {"root.anvl", NULL};
   rm_all(dir, names);
}

static void test_anv89_a_child_reaching_itself_by_another_spelling(void) {
   char dir[600], text[900];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV89: dir");
   char root[700];
   snprintf(root, sizeof root, "%s/root.anvl", dir);
   put_at(dir, "root.anvl", "include \"sub/c.anvl\";\nr := 1;\n");
   snprintf(text, sizeof text, "include \"%s/sub/c.anvl\";\nc := 1;\n", dir);
   put_at(dir, "sub/c.anvl", text);
   include_outcome o = load_outcome(root);
   TestBit.is_equal_int(ANVIL_ERR_INCLUDE, o.category, "ANV89: child includes itself by absolute path");
   TestBit.is_equal_int((int)ANVL_ERR_INCLUDE_CYCLIC, o.code, "ANV89: code");
   put_at(dir, "sub/c.anvl", "include \"../sub/./c.anvl\";\nc := 1;\n");
   o = load_outcome(root);
   TestBit.is_equal_int((int)ANVL_ERR_INCLUDE_CYCLIC, o.code, "ANV89: child includes itself by ../sub/./c.anvl");
   const char *names[] = {"root.anvl", "sub/c.anvl", NULL};
   rm_all(dir, names);
}

static void test_anv90_mutual_cycle_with_mixed_spellings(void) {
   char dir[600], text[900], a[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV90: dir");
   snprintf(a, sizeof a, "%s/a.anvl", dir);
   snprintf(text, sizeof text, "include \"b.anvl\";\na := 1;\n");
   put_at(dir, "a.anvl", text);
   snprintf(text, sizeof text, "include \"%s\";\nb := 1;\n", a);
   put_at(dir, "b.anvl", text);
   expect_cycle_at(load_outcome(a), 1, "ANV90: a (absolute) -> b -> /abs/a");
   char cwd[512];
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV90: cwd");
   TestBit.is_equal_int(0, chdir(dir), "ANV90: chdir");
   expect_cycle_at(load_outcome("a.anvl"), 1, "ANV90: a (relative) -> b -> /abs/a");
   (void)chdir(cwd);
   const char *names[] = {"a.anvl", "b.anvl", NULL};
   rm_all(dir, names);
}

static void test_anv91_symbolic_link_spellings(void) {
   char dir[600], p[800], q[800], abs[700], cwd[512];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV91: dir");
   snprintf(abs, sizeof abs, "%s/root.anvl", dir);
   put_at(dir, "root.anvl", "include \"link.anvl\";\nx := 1;\n");
   snprintf(p, sizeof p, "%s/link.anvl", dir);
   TestBit.is_equal_int(0, symlink("root.anvl", p), "ANV91: file link");
   expect_cycle_at(load_outcome(abs), 1, "ANV91: root includes a link to itself");
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV91: cwd");
   TestBit.is_equal_int(0, chdir(dir), "ANV91: chdir");
   expect_cycle_at(load_outcome("root.anvl"), 1, "ANV91: same, relative root");
   // the root itself is reached through the link
   put_at(dir, "root.anvl", "include \"root.anvl\";\nx := 1;\n");
   expect_cycle_at(load_outcome("link.anvl"), 1, "ANV91: root named by the link, include names the target");
   (void)chdir(cwd);
   // a directory link: sub2 -> sub, root in sub includes ../sub2/c.anvl (itself)
   snprintf(q, sizeof q, "%s/sub2", dir);
   TestBit.is_equal_int(0, symlink("sub", q), "ANV91: dir link");
   put_at(dir, "sub/c.anvl", "include \"../sub2/c.anvl\";\nc := 1;\n");
   snprintf(abs, sizeof abs, "%s/sub/c.anvl", dir);
   expect_cycle_at(load_outcome(abs), 1, "ANV91: a directory link spells the same file");
   unlink(q);
   unlink(p);
   const char *names[] = {"root.anvl", "sub/c.anvl", NULL};
   rm_all(dir, names);
}

static void test_anv92_no_false_cycles_by_canonical_identity(void) {
   char dir[600], text[900], abs[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV92: dir");
   // a diamond whose branches spell the shared document differently is no cycle
   snprintf(abs, sizeof abs, "%s/root.anvl", dir);
   snprintf(text, sizeof text, "include \"b.anvl\";\ninclude \"%s/c.anvl\";\nr := 1;\n", dir);
   put_at(dir, "root.anvl", text);
   put_at(dir, "b.anvl", "include \"sub/../d.anvl\";\nb := 1;\n");
   snprintf(text, sizeof text, "include \"%s/d.anvl\";\nc := 1;\n", dir);
   put_at(dir, "c.anvl", text);
   put_at(dir, "d.anvl", "d := 1;\n");
   include_outcome o = load_outcome(abs);
   TestBit.is_equal_int(0, o.category, "ANV92: mixed-spelling diamond loads");
   TestBit.is_false(o.errored, "ANV92: no error");
   // same name in two directories stays two documents
   put_at(dir, "root.anvl", "include \"sub/root.anvl\";\nr := 1;\n");
   put_at(dir, "sub/root.anvl", "s := 1;\n");
   o = load_outcome(abs);
   TestBit.is_false(o.errored, "ANV92: sub/root.anvl is not root.anvl");
   const char *names[] = {"root.anvl", "sub/root.anvl", "b.anvl", "c.anvl", "d.anvl", NULL};
   rm_all(dir, names);
}

static void test_anv93_missing_include_still_not_found(void) {
   char dir[600], abs[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV93: dir");
   snprintf(abs, sizeof abs, "%s/root.anvl", dir);
   put_at(dir, "root.anvl", "include \"nope.anvl\";\nx := 1;\n");
   include_outcome o = load_outcome(abs);
   TestBit.is_equal_int((int)ANVL_ERR_INCLUDE_FILE_NOT_FOUND, o.code, "ANV93: a missing include is still 'not found'");
   TestBit.is_equal_int(1, (int)o.line, "ANV93: at its include keyword");
   const char *names[] = {"root.anvl", NULL};
   rm_all(dir, names);
}

// Text in memory refuses includes by default (BR-2612-anvl-load-003); these cases are about what a followed one does.
static anvil_document load_following(const char *text) {
   const anvil_load_options follow = {.size = sizeof follow, .includes = ANVIL_INCLUDES_FOLLOW};
   return anvil_load_buffer_ex(text, strlen(text), &follow);
}

// Two distinct files with the same bytes are two documents (not a cycle), while a symbolic link to an
// ancestor is that ancestor's file (a cycle): identity is the file, not the spelling and not the content.
static void test_anv94_identical_files_are_no_cycle_but_a_link_to_an_ancestor_is(void) {
   char dir[600], p[800], q[800];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV94: dir");
   snprintf(p, sizeof p, "%s/d1", dir);
   snprintf(q, sizeof q, "%s/d2", dir);
   TestBit.is_equal_int(0, mkdir(p, 0755), "ANV94: d1");
   TestBit.is_equal_int(0, mkdir(q, 0755), "ANV94: d2");
   put_at(dir, "d1/a.anvl", "include \"x.anvl\";\n");
   put_at(dir, "d2/a.anvl", "include \"x.anvl\";\n"); // the same bytes, another file
   put_at(dir, "d1/x.anvl", "p := 1;\n");
   put_at(dir, "d2/x.anvl", "q := 2;\n");
   put_at(dir, "root.anvl", "include \"d1/a.anvl\";\ninclude \"d2/a.anvl\";\nr := 1;\n");
   char root[700];
   snprintf(root, sizeof root, "%s/root.anvl", dir);
   include_outcome o = load_outcome(root);
   TestBit.is_equal_int(0, o.category, "ANV94: two files with identical bytes load clean");
   TestBit.is_false(o.errored, "ANV94: no error");
   const char *names[] = {"root.anvl", "d1/a.anvl", "d2/a.anvl", "d1/x.anvl", "d2/x.anvl", NULL};
   rm_all(dir, names);
   rmdir(p);
   rmdir(q);
   rmdir(dir);
   // and a symbolic link to the root, included by the root, is the root itself
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV94: dir 2");
   snprintf(root, sizeof root, "%s/root.anvl", dir);
   put_at(dir, "root.anvl", "include \"link.anvl\";\nx := 1;\n");
   snprintf(p, sizeof p, "%s/link.anvl", dir);
   TestBit.is_equal_int(0, symlink("root.anvl", p), "ANV94: link");
   expect_cycle_at(load_outcome(root), 1, "ANV94: a link to the root is the root: a cycle");
   unlink(p);
   const char *names2[] = {"root.anvl", NULL};
   rm_all(dir, names2);
}
// A buffer has no file identity: a file loaded earlier on this thread must not make a buffer that
// includes that same file a cycle (the identity the file load left behind is cleared by a buffer load).
static void test_anv95_buffer_load_after_a_file_load_is_no_cycle(void) {
   char dir[600], f[700], text[900];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV95: dir");
   snprintf(f, sizeof f, "%s/f.anvl", dir);
   put_at(dir, "f.anvl", "leaf := 1;\n");
   include_outcome first = load_outcome(f);
   TestBit.is_false(first.errored, "ANV95: the file loads clean");
   snprintf(text, sizeof text, "include \"%s\";\nx := 1;\n", f);
   anvil_document d = load_following(text);
   TestBit.is_true(d != NULL, "ANV95: buffer loaded");
   if (d) {
      TestBit.is_false(anvil_has_errors(d), "ANV95: a buffer that includes the file just loaded is no cycle");
      anvil_dispose(d);
   }
   const char *names[] = {"f.anvl", NULL};
   rm_all(dir, names);
}

// A hard link is another name for the same file: including it is a cycle, like a symbolic link.
static void test_anv96_hard_link_self_include_is_a_cycle(void) {
   char dir[600], a[700], b[700], root[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV96: dir");
   put_at(dir, "a.anvl", "include \"b.anvl\";\nx := 1;\n");
   snprintf(a, sizeof a, "%s/a.anvl", dir);
   snprintf(b, sizeof b, "%s/b.anvl", dir);
   TestBit.is_equal_int(0, link(a, b), "ANV96: hard link");
   snprintf(root, sizeof root, "%s/a.anvl", dir);
   expect_cycle_at(load_outcome(root), 1, "ANV96: a includes b, a hard link to a");
   const char *names[] = {"a.anvl", "b.anvl", NULL};
   rm_all(dir, names);
}

// A load that fails to read leaves no identity that a later load on the same thread could match.
static void test_anv97_failed_read_leaves_no_stale_identity(void) {
   char dir[600], f[700], text[900], gone[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV97: dir");
   snprintf(f, sizeof f, "%s/f.anvl", dir);
   snprintf(gone, sizeof gone, "%s/missing.anvl", dir);
   put_at(dir, "f.anvl", "leaf := 1;\n");
   TestBit.is_false(load_outcome(f).errored, "ANV97: the file loads clean");
   anvil_document bad = anvil_load(gone); // a failed read
   TestBit.is_true(bad == NULL || anvil_has_errors(bad), "ANV97: a missing root fails");
   if (bad) {
      anvil_dispose(bad);
   }
   anvil_document dirdoc = anvil_load(dir); // a directory: opens but cannot be read
   TestBit.is_true(dirdoc == NULL || anvil_has_errors(dirdoc), "ANV97: a directory as a root fails");
   if (dirdoc) {
      anvil_dispose(dirdoc);
   }
   snprintf(text, sizeof text, "include \"%s\";\nx := 1;\n", f);
   anvil_document d = load_following(text);
   TestBit.is_true(d && !anvil_has_errors(d), "ANV97: after failed reads a buffer including the file is clean");
   if (d) {
      anvil_dispose(d);
   }
   // and a file root that includes a missing file, then a good root including f: no stale match either
   put_at(dir, "r.anvl", "include \"nope.anvl\";\nx := 1;\n");
   snprintf(text, sizeof text, "%s/r.anvl", dir);
   include_outcome o = load_outcome(text);
   TestBit.is_equal_int((int)ANVL_ERR_INCLUDE_FILE_NOT_FOUND, o.code, "ANV97: a missing include is not found");
   put_at(dir, "g.anvl", "include \"f.anvl\";\ny := 2;\n");
   snprintf(text, sizeof text, "%s/g.anvl", dir);
   TestBit.is_false(load_outcome(text).errored, "ANV97: a clean include after the failures");
   const char *names[] = {"f.anvl", "r.anvl", "g.anvl", NULL};
   rm_all(dir, names);
}

/* ---------------------------------------------------------------------- *
 * ANV98-ANV103 (BR-2611-anvl-include-002) - a resolved document is shared only when it is the same
 * file (or the same buffer); identical bytes are not identity. Statement handles are the nodes
 * themselves, so two includes that reach one document yield the same statement pointer.
 * ---------------------------------------------------------------------- */
static anvil_statement stmt_named(anvil_document d, const char *want) {
   anvil_statement_iterator it = anvil_document_get_statements(d);
   anvil_statement st = NULL, found = NULL;
   while (it && !found && anvil_statement_iterator_next(it, &st)) {
      char name[32] = "";
      anvil_statement_get_name(st, name, sizeof name);
      if (strcmp(name, want) == 0) {
         found = st;
      }
   }
   if (it) {
      anvil_statement_iterator_dispose(it);
   }
   return found;
}

static anvil_statement first_stmt(anvil_document d) {
   anvil_statement_iterator it = anvil_document_get_statements(d);
   anvil_statement st = NULL;
   if (it) {
      if (!anvil_statement_iterator_next(it, &st)) {
         st = NULL;
      }
      anvil_statement_iterator_dispose(it);
   }
   return st;
}

// The n-th direct include of `d` as a handle the caller disposes; NULL when there is none.
static anvil_document nth_include(anvil_document d, size_t n) {
   anvil_document_iterator it = anvil_document_get_includes(d);
   anvil_document inc = NULL;
   for (size_t i = 0; it && i <= n; i++) {
      if (i > 0 && inc) {
         anvil_dispose(inc);
      }
      inc = NULL;
      if (!anvil_document_iterator_next(it, &inc)) {
         inc = NULL;
         break;
      }
   }
   if (it) {
      anvil_document_iterator_dispose(it);
   }
   return inc;
}

// Does `d` declare `want` itself, or through includes at most `depth` levels down?
static bool reaches(anvil_document d, const char *want, int depth) {
   if (stmt_named(d, want)) {
      return true;
   }
   for (size_t i = 0; depth > 0; i++) {
      anvil_document inc = nth_include(d, i);
      if (!inc) {
         break;
      }
      bool hit = reaches(inc, want, depth - 1);
      anvil_dispose(inc);
      if (hit) {
         return true;
      }
   }
   return false;
}

static void make_dirs(const char *dir, const char *const *subs) {
   char p[800];
   for (; *subs; subs++) {
      snprintf(p, sizeof p, "%s/%s", dir, *subs);
      (void)mkdir(p, 0755);
   }
}

// Removes `names` (files or links), then `subs` (deepest first), then sub/ and the directory.
static void cleanup(const char *dir, const char *const *names, const char *const *subs) {
   char p[800];
   for (; *names; names++) {
      snprintf(p, sizeof p, "%s/%s", dir, *names);
      unlink(p);
   }
   for (; *subs; subs++) {
      snprintf(p, sizeof p, "%s/%s", dir, *subs);
      rmdir(p);
   }
   snprintf(p, sizeof p, "%s/sub", dir);
   rmdir(p);
   rmdir(dir);
}

static void dispose_all(anvil_document *docs, size_t n) {
   for (size_t i = 0; i < n; i++) {
      if (docs[i]) {
         anvil_dispose(docs[i]);
      }
   }
}

static void test_anv98_identical_files_resolve_their_own_includes(void) {
   char dir[600], root[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV98: dir");
   const char *subs[] = {"d1", "d2", NULL};
   make_dirs(dir, subs);
   put_at(dir, "d1/a.anvl", "include \"x.anvl\";\n");
   put_at(dir, "d2/a.anvl", "include \"x.anvl\";\n"); // the same bytes, another file
   put_at(dir, "d1/x.anvl", "p := 1;\n");
   put_at(dir, "d2/x.anvl", "q := 2;\n");
   put_at(dir, "root.anvl", "include \"d1/a.anvl\";\ninclude \"d2/a.anvl\";\nr := 1;\n");
   snprintf(root, sizeof root, "%s/root.anvl", dir);
   anvil_document d = anvil_load(root);
   TestBit.is_true(d && !anvil_has_errors(d), "ANV98: the graph loads clean");
   if (d) {
      anvil_document h[4] = {nth_include(d, 0), nth_include(d, 1), NULL, NULL};
      h[2] = h[0] ? nth_include(h[0], 0) : NULL;
      h[3] = h[1] ? nth_include(h[1], 0) : NULL;
      TestBit.is_true(h[2] && stmt_named(h[2], "p") && !stmt_named(h[2], "q"),
                      "ANV98: d1/a.anvl includes d1/x.anvl");
      TestBit.is_true(h[3] != NULL, "ANV98: d2/a.anvl resolved its include");
      TestBit.is_true(h[3] && stmt_named(h[3], "q") && !stmt_named(h[3], "p"),
                      "ANV98: d2/a.anvl includes d2/x.anvl, not d1/x.anvl");
      dispose_all(h, 4);
      anvil_dispose(d);
   }
   const char *names[] = {"root.anvl", "d1/a.anvl", "d2/a.anvl", "d1/x.anvl", "d2/x.anvl", NULL};
   const char *dsubs[] = {"d1", "d2", NULL};
   cleanup(dir, names, dsubs);
}

static void test_anv99_a_tree_does_not_contain_itself(void) {
   char dir[600], root[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV99: dir");
   const char *subs[] = {"s", "s/s", NULL};
   make_dirs(dir, subs);
   put_at(dir, "a.anvl", "include \"s/a.anvl\";\n");
   put_at(dir, "s/a.anvl", "include \"s/a.anvl\";\n"); // an identical copy, in its own directory
   put_at(dir, "s/s/a.anvl", "z := 1;\n");
   snprintf(root, sizeof root, "%s/a.anvl", dir);
   anvil_document d = anvil_load(root);
   TestBit.is_true(d && !anvil_has_errors(d), "ANV99: loads clean");
   if (d) {
      TestBit.is_false(reaches(d, "z", 1), "ANV99: z is not one level down");
      TestBit.is_true(reaches(d, "z", 2), "ANV99: z is two levels down: s/s/a.anvl is its own document");
      anvil_document one = nth_include(d, 0);
      anvil_document two = one ? nth_include(one, 0) : NULL;
      TestBit.is_true(two && stmt_named(two, "z"), "ANV99: the root's include's include is s/s/a.anvl");
      anvil_document h[2] = {one, two};
      dispose_all(h, 2);
      anvil_dispose(d);
   }
   const char *names[] = {"a.anvl", "s/a.anvl", "s/s/a.anvl", NULL};
   const char *dsubs[] = {"s/s", "s", NULL};
   cleanup(dir, names, dsubs);
}

// One file reached through five spellings (relative, ./sub/../, absolute, a symbolic link, a hard link)
// is one document: every include yields the same statement node.
static void test_anv100_one_file_by_many_spellings_is_shared(void) {
   char dir[600], root[700], text[900], p[800], q[800];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV100: dir");
   put_at(dir, "b.anvl", "b := 1;\n");
   snprintf(p, sizeof p, "%s/link.anvl", dir);
   snprintf(q, sizeof q, "%s/hard.anvl", dir);
   char target[800];
   snprintf(target, sizeof target, "%s/b.anvl", dir);
   TestBit.is_equal_int(0, symlink("b.anvl", p), "ANV100: symbolic link");
   TestBit.is_equal_int(0, link(target, q), "ANV100: hard link");
   snprintf(text, sizeof text,
            "include \"b.anvl\";\ninclude \"./sub/../b.anvl\";\ninclude \"%s/b.anvl\";\n"
            "include \"link.anvl\";\ninclude \"hard.anvl\";\nr := 1;\n",
            dir);
   put_at(dir, "root.anvl", text);
   snprintf(root, sizeof root, "%s/root.anvl", dir);
   anvil_document d = anvil_load(root);
   TestBit.is_true(d && !anvil_has_errors(d), "ANV100: loads clean, with no duplicate declaration");
   if (d) {
      anvil_statement first = NULL;
      for (size_t i = 0; i < 5; i++) {
         anvil_document inc = nth_include(d, i);
         anvil_statement st = inc ? first_stmt(inc) : NULL;
         TestBit.is_true(st != NULL, "ANV100: the include resolved");
         if (i == 0) {
            first = st;
         } else {
            TestBit.is_true(st == first, "ANV100: this spelling reaches the same document");
         }
         if (inc) {
            anvil_dispose(inc);
         }
      }
      anvil_dispose(d);
   }
   const char *names[] = {"root.anvl", "b.anvl", "link.anvl", "hard.anvl", NULL};
   const char *dsubs[] = {NULL};
   cleanup(dir, names, dsubs);
}

// A root buffer and a file with the same bytes are two documents: the file is read, not mistaken for the root.
static void test_anv101_a_file_with_the_bytes_of_the_root_buffer_is_its_own_document(void) {
   char dir[600], cwd[512];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV101: dir");
   const char *subs[] = {"r", "r/r", NULL};
   make_dirs(dir, subs);
   const char *text = "include \"r/t.anvl\";\n";
   put_at(dir, "r/t.anvl", text); // the bytes of the buffer, in a file
   put_at(dir, "r/r/t.anvl", "z := 1;\n");
   TestBit.is_true(getcwd(cwd, sizeof cwd) != NULL, "ANV101: cwd");
   TestBit.is_equal_int(0, chdir(dir), "ANV101: chdir");
   anvil_document d = load_following(text);
   (void)chdir(cwd);
   TestBit.is_true(d && !anvil_has_errors(d), "ANV101: loads clean");
   if (d) {
      TestBit.is_true(reaches(d, "z", 2), "ANV101: the file's own include is reached, two levels down");
      anvil_dispose(d);
   }
   const char *names[] = {"r/t.anvl", "r/r/t.anvl", NULL};
   const char *dsubs[] = {"r/r", "r", NULL};
   cleanup(dir, names, dsubs);
}

// Identical files in sibling directories: what they reach by ../ is shared (one file), what they reach
// by a plain name is not (two files).
static void test_anv102_identical_siblings_share_what_is_one_file_only(void) {
   char dir[600], root[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV102: dir");
   const char *subs[] = {"d1", "d2", NULL};
   make_dirs(dir, subs);
   const char *same = "include \"../shared.anvl\";\ninclude \"x.anvl\";\n";
   put_at(dir, "d1/a.anvl", same);
   put_at(dir, "d2/a.anvl", same);
   put_at(dir, "shared.anvl", "s := 1;\n");
   put_at(dir, "d1/x.anvl", "p := 1;\n");
   put_at(dir, "d2/x.anvl", "q := 2;\n");
   put_at(dir, "root.anvl", "include \"d1/a.anvl\";\ninclude \"d2/a.anvl\";\n");
   snprintf(root, sizeof root, "%s/root.anvl", dir);
   anvil_document d = anvil_load(root);
   TestBit.is_true(d && !anvil_has_errors(d), "ANV102: loads clean");
   if (d) {
      anvil_document h[6] = {nth_include(d, 0), nth_include(d, 1), NULL, NULL, NULL, NULL};
      for (size_t i = 0; i < 2; i++) {
         h[2 + i] = h[i] ? nth_include(h[i], 0) : NULL;     // shared.anvl
         h[4 + i] = h[i] ? nth_include(h[i], 1) : NULL;     // x.anvl
      }
      anvil_statement s1 = h[2] ? first_stmt(h[2]) : NULL, s2 = h[3] ? first_stmt(h[3]) : NULL;
      TestBit.is_true(s1 != NULL && s1 == s2, "ANV102: ../shared.anvl is one file, one document");
      TestBit.is_true(h[4] && stmt_named(h[4], "p"), "ANV102: d1/a.anvl includes d1/x.anvl");
      TestBit.is_true(h[5] && stmt_named(h[5], "q"), "ANV102: d2/a.anvl includes d2/x.anvl");
      dispose_all(h, 6);
      anvil_dispose(d);
   }
   const char *names[] = {"root.anvl", "d1/a.anvl", "d2/a.anvl", "shared.anvl", "d1/x.anvl", "d2/x.anvl", NULL};
   const char *dsubs[] = {"d1", "d2", NULL};
   cleanup(dir, names, dsubs);
}

// Two files that both declare `a` are two declarations of `a`, whatever their bytes: the first repro
// of BR-2611-anvl-include-002, verbatim, reports the duplicate (it used to read one file and hide the other).
static void test_anv103_identical_files_declaring_a_name_collide_like_any_two_files(void) {
   char dir[600], root[700];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV103: dir");
   const char *subs[] = {"d1", "d2", NULL};
   make_dirs(dir, subs);
   put_at(dir, "d1/a.anvl", "include \"x.anvl\";\na := 1;\n");
   put_at(dir, "d2/a.anvl", "include \"x.anvl\";\na := 1;\n");
   put_at(dir, "d1/x.anvl", "p := 1;\n");
   put_at(dir, "d2/x.anvl", "q := 2;\n");
   put_at(dir, "root.anvl", "include \"d1/a.anvl\";\ninclude \"d2/a.anvl\";\nr := 1;\n");
   snprintf(root, sizeof root, "%s/root.anvl", dir);
   anvil_document d = anvil_load(root);
   TestBit.is_true(d != NULL, "ANV103: a handle");
   if (d) {
      TestBit.is_equal_int(ANVIL_ERR_RESOLVE, anvil_get_error(d), "ANV103: the second a is a duplicate identifier");
      anvil_dispose(d);
   }
   const char *names[] = {"root.anvl", "d1/a.anvl", "d2/a.anvl", "d1/x.anvl", "d2/x.anvl", NULL};
   const char *dsubs[] = {"d1", "d2", NULL};
   cleanup(dir, names, dsubs);
}

/* ---------------------------------------------------------------------- *
 * ANV104-109 (BR-2612-anvl-parser-002) - in a build without AnvilScript (WITH_ASL=0) a file
 * with the .asl extension and no shebang is refused with 2012 like '#!asl'. Only the file's
 * own extension counts, and a shebang takes precedence over it. In a WITH_ASL build nothing
 * is refused.
 * ---------------------------------------------------------------------- */
static const char *const no_subs[] = {NULL};
// Loads dir/name; returns the first error's code (ANVL_ERR_NONE when the load is clean).
static anvl_err_code asl_ext_load(const char *dir, const char *name, size_t *line, size_t *col) {
   char path[900];
   snprintf(path, sizeof path, "%s/%s", dir, name);
   anvl_err_code code = ANVL_ERR_NONE;
   anvil_document d = anvil_load(path);
   if (!d) {
      return ANVL_ERR_INVALID_ARGUMENT;
   }
   if (anvil_has_errors(d)) {
      anvil_error e = anvil_document_get_error(d);
      code = e ? anvil_error_get_code(e) : ANVL_ERR_INVALID_ARGUMENT;
      if (e && line) {
         *line = anvil_error_get_line(e);
      }
      if (e && col) {
         *col = anvil_error_get_column(e);
      }
   }
   anvil_dispose(d);
   return code;
}

#if WITH_ASL
#define ASL_EXT_WANT ANVL_ERR_NONE
#else
#define ASL_EXT_WANT ANVL_ERR_HEADER_ASL_NOT_SUPPORTED
#endif

static void test_anv104_shebangless_asl_file_is_refused_without_asl(void) {
   char dir[600];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV104: dir");
   put_at(dir, "a.asl", "x := 1;\n");
   size_t line = 0, col = 0;
   TestBit.is_equal_int(ASL_EXT_WANT, asl_ext_load(dir, "a.asl", &line, &col),
                        "ANV104: a.asl without a shebang is 2012 without AnvilScript, clean with it");
#if !WITH_ASL
   {
      char path[900], msg[256] = "";
      snprintf(path, sizeof path, "%s/a.asl", dir);
      anvil_document d = anvil_load(path);
      anvil_error e = d ? anvil_document_get_error(d) : NULL;
      if (e) {
         anvil_error_get_message(e, msg, sizeof msg);
      }
      TestBit.is_equal_int(0, strcmp("Document is AnvilScript by its '.asl' extension, but this build of Anvil "
                                     "Native was compiled without AnvilScript support (WITH_ASL=0)", msg),
                           "ANV104: the message names the extension, not a shebang");
      anvil_dispose(d);
      put_at(dir, "s.asl", "#!asl\nx := 1;\n");
      snprintf(path, sizeof path, "%s/s.asl", dir);
      d = anvil_load(path);
      e = d ? anvil_document_get_error(d) : NULL;
      msg[0] = 0;
      if (e) {
         anvil_error_get_message(e, msg, sizeof msg);
      }
      TestBit.is_equal_int(0, strcmp(anvl_error_code_message(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED), msg),
                           "ANV104: the '#!asl' message is unchanged");
      anvil_dispose(d);
      unlink(path);
   }
   TestBit.is_equal_int(1, (long long)line, "ANV104: reported at line 1");
   TestBit.is_equal_int(1, (long long)col, "ANV104: reported at column 1");
#endif
   const char *names[] = {"a.asl", NULL};
   cleanup(dir, names, no_subs);
}

static void test_anv110_the_extension_refusal_is_at_1_1_whatever_leads_the_file(void) {
   char dir[600];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV110: dir");
   put_at(dir, "w.asl", "\n\n  x := 1;\n");
   put_at(dir, "b.asl", "   ");
   size_t line = 0, col = 0;
   anvl_err_code code = asl_ext_load(dir, "w.asl", &line, &col);
#if !WITH_ASL
   TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, (long long)code, "ANV110: whitespace-led is 2012");
   TestBit.is_equal_int(1, (long long)line, "ANV110: whitespace-led at line 1");
   TestBit.is_equal_int(1, (long long)col, "ANV110: whitespace-led at column 1");
   line = col = 0;
   code = asl_ext_load(dir, "b.asl", &line, &col);
   TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, (long long)code, "ANV110: blank-only is 2012");
   TestBit.is_equal_int(1, (long long)line, "ANV110: blank-only at line 1");
   TestBit.is_equal_int(1, (long long)col, "ANV110: blank-only at column 1");
#else
   TestBit.is_equal_int(ANVL_ERR_NONE, (long long)code, "ANV110: loads with AnvilScript");
#endif
   const char *names[] = {"w.asl", "b.asl", NULL};
   cleanup(dir, names, no_subs);
}

static void test_anv105_the_reported_case_is_2012_not_4020(void) {
   char dir[600];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV105: dir");
   put_at(dir, "b.asl", "y:=1;x:y:={a:=1;};z@[k]:=$y;");
   anvl_err_code code = asl_ext_load(dir, "b.asl", NULL, NULL);
#if !WITH_ASL
   TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, (long long)code,
                        "ANV105: refused with 2012 before the resolver speaks");
#else
   TestBit.is_true(code != ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, "ANV105: never 2012 with AnvilScript");
#endif
   const char *names[] = {"b.asl", NULL};
   cleanup(dir, names, no_subs);
}

static void test_anv106_a_directory_named_asl_does_not_count(void) {
   char dir[600];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV106: dir");
   const char *subs[] = {"dir.asl", NULL};
   make_dirs(dir, subs);
   put_at(dir, "dir.asl/x.anvl", "x := 1;\n");
   put_at(dir, "dir.asl/y", "y := 1;\n");
   TestBit.is_equal_int(ANVL_ERR_NONE, asl_ext_load(dir, "dir.asl/x.anvl", NULL, NULL),
                        "ANV106: dir.asl/x.anvl loads");
   TestBit.is_equal_int(ANVL_ERR_NONE, asl_ext_load(dir, "dir.asl/y", NULL, NULL),
                        "ANV106: dir.asl/y (no extension) loads");
   const char *names[] = {"dir.asl/x.anvl", "dir.asl/y", NULL};
   cleanup(dir, names, subs);
}

static void test_anv107_the_extension_is_case_sensitive(void) {
   char dir[600];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV107: dir");
   put_at(dir, "c.ASL", "x := 1;\n");
   TestBit.is_equal_int(ANVL_ERR_NONE, asl_ext_load(dir, "c.ASL", NULL, NULL),
                        "ANV107: .ASL is not .asl (as .AMP is not .amp): plain AML, loads");
   const char *names[] = {"c.ASL", NULL};
   cleanup(dir, names, no_subs);
}

static void test_anv108_a_shebang_beats_the_asl_extension(void) {
   char dir[600];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV108: dir");
   put_at(dir, "d.asl", "#!aml\nx := 1;\n");
   TestBit.is_equal_int(ANVL_ERR_NONE, asl_ext_load(dir, "d.asl", NULL, NULL),
                        "ANV108: d.asl with #!aml is AML and loads");
   put_at(dir, "e.asl", "#!asl\nx := 1;\n");
   TestBit.is_equal_int(ASL_EXT_WANT, asl_ext_load(dir, "e.asl", NULL, NULL),
                        "ANV108: e.asl with #!asl is refused without AnvilScript");
   const char *names[] = {"d.asl", "e.asl", NULL};
   cleanup(dir, names, no_subs);
}

static void test_anv109_an_included_asl_file_is_refused_too(void) {
   char dir[600];
   TestBit.is_true(make_dir(dir, sizeof dir), "ANV109: dir");
   put_at(dir, "root.anvl", "include \"inc.asl\";\nr := 1;\n");
   put_at(dir, "inc.asl", "i := 1;\n");
   anvl_err_code code = asl_ext_load(dir, "root.anvl", NULL, NULL);
#if !WITH_ASL
   TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, (long long)code,
                        "ANV109: the included shebang-less .asl is 2012");
#else
   TestBit.is_equal_int(ANVL_ERR_NONE, (long long)code, "ANV109: loads with AnvilScript");
#endif
   const char *names[] = {"root.anvl", "inc.asl", NULL};
   cleanup(dir, names, no_subs);
}

int main(void) {
   TestBit.run_ex("ANV01_load_clean_document", NULL, test_anv01_load_clean_document, th);
   TestBit.run_ex("ANV02_body_syntax_error", NULL, test_anv02_body_syntax_error, th);
   TestBit.run_ex("ANV03_file_not_found", NULL, test_anv03_file_not_found, th);
   TestBit.run_ex("ANV04_include_error", NULL, test_anv04_include_error, th);
   TestBit.run_ex("ANV05_resolve_error", NULL, test_anv05_resolve_error, th);
   TestBit.run_ex("ANV06_header_error", NULL, test_anv06_header_error, th);
   TestBit.run_ex("ANV07_null_handle_safety", NULL, test_anv07_null_handle_safety, th);
   TestBit.run_ex("ANV08_get_version", NULL, test_anv08_get_version, th);
   TestBit.run_ex("ANV09_scalar_accessors", NULL, test_anv09_scalar_accessors, th);
   TestBit.run_ex("ANV10_string_escape_resolution", NULL, test_anv10_string_escape_resolution, th);
   TestBit.run_ex("ANV11_blob_accessor", NULL, test_anv11_blob_accessor, th);
   TestBit.run_ex("ANV12_array_tuple_accessors", NULL, test_anv12_array_tuple_accessors, th);
   TestBit.run_ex("ANV13_object_accessors", NULL, test_anv13_object_accessors, th);
   TestBit.run_ex("ANV14_varref_transparency_scalar", NULL, test_anv14_varref_transparency_scalar,
                  th);
   TestBit.run_ex("ANV15_varref_transparency_object", NULL, test_anv15_varref_transparency_object,
                  th);
   TestBit.run_ex("ANV16_buffer_sizing_convention", NULL, test_anv16_buffer_sizing_convention, th);
   TestBit.run_ex("ANV17_accessor_null_safety", NULL, test_anv17_accessor_null_safety, th);
   TestBit.run_ex("ANV18_load_buffer_clean", NULL, test_anv18_load_buffer_clean, th);
   TestBit.run_ex("ANV19_load_buffer_syntax_error", NULL, test_anv19_load_buffer_syntax_error, th);
   TestBit.run_ex("ANV20_load_buffer_null_source", NULL, test_anv20_load_buffer_null_source, th);
   TestBit.run_ex("ANV21_load_buffer_respects_length", NULL, test_anv21_load_buffer_respects_length,
                  th);
   TestBit.run_ex("ANV22_document_attribute_enumeration", NULL,
                  test_anv22_document_attribute_enumeration, th);
   TestBit.run_ex("ANV23_document_find_attribute", NULL, test_anv23_document_find_attribute, th);
   TestBit.run_ex("ANV24_document_no_attributes", NULL, test_anv24_document_no_attributes, th);
   TestBit.run_ex("ANV25_statement_attribute_enumeration", NULL,
                  test_anv25_statement_attribute_enumeration, th);
   TestBit.run_ex("ANV26_attribute_null_safety", NULL, test_anv26_attribute_null_safety, th);
   TestBit.run_ex("ANV27_document_statement_iteration", NULL,
                  test_anv27_document_statement_iteration, th);
   TestBit.run_ex("ANV28_statement_iteration_null_safety", NULL,
                  test_anv28_statement_iteration_null_safety, th);
   TestBit.run_ex("ANV29_error_detail_syntax", NULL, test_anv29_error_detail_syntax, th);
   TestBit.run_ex("ANV30_error_detail_io_has_no_position", NULL,
                  test_anv30_error_detail_io_has_no_position, th);
   TestBit.run_ex("ANV31_error_detail_null_safety", NULL, test_anv31_error_detail_null_safety, th);
   TestBit.run_ex("ANV32_document_include_iteration", NULL, test_anv32_document_include_iteration, th);
   TestBit.run_ex("ANV33_include_iteration_null_safety", NULL,
                  test_anv33_include_iteration_null_safety, th);
   TestBit.run_ex("ANV34_object_block_get_value", NULL, test_anv34_object_block_get_value, th);
   TestBit.run_ex("ANV35_string_no_escapes", NULL, test_anv35_string_no_escapes, th);
   TestBit.run_ex("ANV36_string_truncated_buffer", NULL, test_anv36_string_truncated_buffer, th);
   TestBit.run_ex("ANV37_value_find_statement", NULL, test_anv37_value_find_statement, th);
   TestBit.run_ex("ANV38_value_get_numeric", NULL, test_anv38_value_get_numeric, th);
   TestBit.run_ex("ANV38b_get_numeric_matches_strtod", NULL, test_anv38b_get_numeric_matches_strtod, th);
   TestBit.run_ex("ANV39_value_get_numeric_non_numeric", NULL,
                  test_anv39_value_get_numeric_non_numeric, th);
   TestBit.run_ex("ANV40_value_get_bytes_scalars", NULL, test_anv40_value_get_bytes_scalars, th);
   TestBit.run_ex("ANV41_value_get_bytes_buffer_convention", NULL,
                  test_anv41_value_get_bytes_buffer_convention, th);
   TestBit.run_ex("ANV42_value_get_bytes_not_scalar", NULL, test_anv42_value_get_bytes_not_scalar, th);
   TestBit.run_ex("ANV43_value_get_blob_tag", NULL, test_anv43_value_get_blob_tag, th);
   TestBit.run_ex("ANV45_identical_loads_are_independent", NULL,
                  test_anv45_identical_loads_are_independent, th);
   TestBit.run_ex("ANV46_diamond_per_graph", NULL, test_anv46_diamond_per_graph, th);
   TestBit.run_ex("ANV47_identical_fragments", NULL, test_anv47_identical_fragments, th);

   TestBit.run_ex("ANV48_ATTRIBUTE_VALUE_HANDLE_SCALARS", NULL,
                  test_anv48_attribute_value_handle_scalars, th);
   TestBit.run_ex("ANV48b_ATTRIBUTE_EXPONENT_AND_TRAILING_DOT", NULL,
                  test_anv48b_attribute_exponent_and_trailing_dot, th);
   TestBit.run_ex("ANV48c_MALFORMED_NUMBER_ERRORS_WITH_POSITION", NULL,
                  test_anv48c_malformed_number_errors_with_position, th);
   TestBit.run_ex("ANV49_FLAG_ATTRIBUTE_HAS_NO_VALUE_HANDLE", NULL,
                  test_anv49_flag_attribute_has_no_value_handle, th);
   TestBit.run_ex("ANV50_RAW_VALUE_READER_IS_UNCHANGED", NULL,
                  test_anv50_raw_value_reader_is_unchanged, th);
   TestBit.run_ex("ANV51_NUL_IN_ATTRIBUTE_VALUE", NULL,
                  test_anv51_nul_in_attribute_value, th);
   TestBit.run_ex("ANV52_UNDECODABLE_VALUE_FALLS_BACK_TO_BARE", NULL,
                  test_anv52_undecodable_value_falls_back_to_bare, th);
   TestBit.run_ex("ANV53_WHITESPACE_AND_ESCAPED_QUOTE_SCANNING", NULL,
                  test_anv53_whitespace_and_escaped_quote_scanning, th);

   TestBit.run_ex("ANV54_BARE_VALUES_STARTING_WITH_A_LITERAL", NULL,
                  test_anv54_bare_values_starting_with_a_literal, th);
   TestBit.run_ex("ANV55_EXACT_LITERALS_ARE_UNCHANGED", NULL,
                  test_anv55_exact_literals_are_unchanged, th);
   TestBit.run_ex("ANV56_WHOLE_TOKEN_IN_COLLECTIONS_AND_OBJECTS", NULL,
                  test_anv56_whole_token_in_collections_and_objects, th);
   TestBit.run_ex("ANV57_WHOLE_TOKEN_IN_ATTRIBUTE_VALUES", NULL,
                  test_anv57_whole_token_in_attribute_values, th);

   TestBit.run_ex("ANV58_MISSING_SEMICOLON_HAS_A_MESSAGE", NULL,
                  test_anv58_missing_semicolon_has_a_message, th);
   TestBit.run_ex("ANV59_DUPLICATE_TOP_LEVEL_NAME_HAS_A_POSITION", NULL,
                  test_anv59_duplicate_top_level_name_has_a_position, th);

   TestBit.run_ex("ANV60_PARSER_ERRORS_HAVE_SPECIFIC_MESSAGES", NULL,
                  test_anv60_parser_errors_have_specific_messages, th);

   TestBit.run_ex("ANV61_UNTERMINATED_BLOCK_COMMENT_IS_AN_ERROR", NULL,
                  test_anv61_unterminated_block_comment_is_an_error, th);
   TestBit.run_ex("ANV62_TERMINATED_COMMENTS_STILL_LOAD", NULL,
                  test_anv62_terminated_comments_still_load, th);
   TestBit.run_ex("ANV63_TERMINATOR_MUST_SHARE_THE_VALUES_LINE", NULL,
                  test_anv63_terminator_must_share_the_values_line, th);

   TestBit.run_ex("ANV64_ATTRIBUTE_SPAN_ENDS_AT_THE_TOKEN", NULL,
                  test_anv64_attribute_span_ends_at_the_token, th);
   TestBit.run_ex("ANV65_MODULE_ATTRIBUTE_SPAN_ENDS_AT_THE_TOKEN", NULL,
                  test_anv65_module_attribute_span_ends_at_the_token, th);
   TestBit.run_ex("ANV66_script_enabled_reports_build_flag", NULL,
                  test_anv66_script_enabled_reports_build_flag, th);
   TestBit.run_ex("ANV67_asl_rejected_without_with_asl", NULL,
                  test_anv67_asl_rejected_without_with_asl, th);
   TestBit.run_ex("ANV68_missing_root_file_code", NULL, test_anv68_missing_root_file_code, th);
   TestBit.run_ex("ANV69_directory_root_code", NULL, test_anv69_directory_root_code, th);
   TestBit.run_ex("ANV70_unreadable_root_code", NULL, test_anv70_unreadable_root_code, th);
   TestBit.run_ex("ANV71_invalid_path_code", NULL, test_anv71_invalid_path_code, th);
   TestBit.run_ex("ANV72_bare_root_include_cycles", NULL, test_anv72_bare_root_include_cycles, th);
   TestBit.run_ex("ANV73_other_spellings_are_the_same_document", NULL,
                  test_anv73_other_spellings_are_the_same_document, th);
   TestBit.run_ex("ANV74_no_false_cycles", NULL, test_anv74_no_false_cycles, th);
   TestBit.run_ex("ANV75_directory_part_cycles_unchanged", NULL, test_anv75_directory_part_cycles_unchanged, th);
   TestBit.run_ex("ANV76_include_not_found_is_at_the_include_keyword", NULL,
                  test_anv76_include_not_found_is_at_the_include_keyword, th);
   TestBit.run_ex("ANV77_include_cycle_is_at_the_closing_include", NULL,
                  test_anv77_include_cycle_is_at_the_closing_include, th);
   TestBit.run_ex("ANV78_include_path_too_long_is_at_the_include_keyword", NULL,
                  test_anv78_include_path_too_long_is_at_the_include_keyword, th);
   TestBit.run_ex("ANV79_include_error_in_an_included_document_is_positioned_in_it", NULL,
                  test_anv79_include_error_in_an_included_document_is_positioned_in_it, th);
   TestBit.run_ex("ANV80_root_error_has_an_empty_source", NULL, test_anv80_root_error_has_an_empty_source, th);
   TestBit.run_ex("ANV81_error_in_a_nested_include_names_its_document", NULL,
                  test_anv81_error_in_a_nested_include_names_its_document, th);
   TestBit.run_ex("ANV82_missing_include_inside_an_include", NULL, test_anv82_missing_include_inside_an_include, th);
   TestBit.run_ex("ANV83_cycle_is_attributed_to_the_closing_document", NULL,
                  test_anv83_cycle_is_attributed_to_the_closing_document, th);
   TestBit.run_ex("ANV84_source_buffer_convention", NULL, test_anv84_source_buffer_convention, th);
   TestBit.run_ex("ANV85_resolver_errors_name_their_document", NULL,
                  test_anv85_resolver_errors_name_their_document, th);
   TestBit.run_ex("ANV86_root_includes_itself_by_absolute_path", NULL, test_anv86_root_includes_itself_by_absolute_path, th);
   TestBit.run_ex("ANV87_absolute_spelling_reports_what_the_relative_one_does", NULL,
                  test_anv87_absolute_spelling_reports_what_the_relative_one_does, th);
   TestBit.run_ex("ANV88_dot_dot_spelling_of_the_root", NULL, test_anv88_dot_dot_spelling_of_the_root, th);
   TestBit.run_ex("ANV89_a_child_reaching_itself_by_another_spelling", NULL,
                  test_anv89_a_child_reaching_itself_by_another_spelling, th);
   TestBit.run_ex("ANV90_mutual_cycle_with_mixed_spellings", NULL, test_anv90_mutual_cycle_with_mixed_spellings, th);
   TestBit.run_ex("ANV91_symbolic_link_spellings", NULL, test_anv91_symbolic_link_spellings, th);
   TestBit.run_ex("ANV92_no_false_cycles_by_canonical_identity", NULL,
                  test_anv92_no_false_cycles_by_canonical_identity, th);
   TestBit.run_ex("ANV93_missing_include_still_not_found", NULL, test_anv93_missing_include_still_not_found, th);
   TestBit.run_ex("ANV94_identical_files_are_no_cycle_but_a_link_to_an_ancestor_is", NULL,
                  test_anv94_identical_files_are_no_cycle_but_a_link_to_an_ancestor_is, th);

   TestBit.run_ex("ANV95_buffer_load_after_a_file_load_is_no_cycle", NULL,
                  test_anv95_buffer_load_after_a_file_load_is_no_cycle, th);
   TestBit.run_ex("ANV96_hard_link_self_include_is_a_cycle", NULL, test_anv96_hard_link_self_include_is_a_cycle, th);
   TestBit.run_ex("ANV97_failed_read_leaves_no_stale_identity", NULL,
                  test_anv97_failed_read_leaves_no_stale_identity, th);
   TestBit.run_ex("ANV98_identical_files_resolve_their_own_includes", NULL,
                  test_anv98_identical_files_resolve_their_own_includes, th);
   TestBit.run_ex("ANV99_a_tree_does_not_contain_itself", NULL, test_anv99_a_tree_does_not_contain_itself, th);
   TestBit.run_ex("ANV100_one_file_by_many_spellings_is_shared", NULL,
                  test_anv100_one_file_by_many_spellings_is_shared, th);
   TestBit.run_ex("ANV101_a_file_with_the_bytes_of_the_root_buffer_is_its_own_document", NULL,
                  test_anv101_a_file_with_the_bytes_of_the_root_buffer_is_its_own_document, th);
   TestBit.run_ex("ANV102_identical_siblings_share_what_is_one_file_only", NULL,
                  test_anv102_identical_siblings_share_what_is_one_file_only, th);
   TestBit.run_ex("ANV103_identical_files_declaring_a_name_collide_like_any_two_files", NULL,
                  test_anv103_identical_files_declaring_a_name_collide_like_any_two_files, th);
   TestBit.run_ex("ANV104_shebangless_asl_file_is_refused_without_asl", NULL,
                  test_anv104_shebangless_asl_file_is_refused_without_asl, th);
   TestBit.run_ex("ANV105_the_reported_case_is_2012_not_4020", NULL,
                  test_anv105_the_reported_case_is_2012_not_4020, th);
   TestBit.run_ex("ANV106_a_directory_named_asl_does_not_count", NULL,
                  test_anv106_a_directory_named_asl_does_not_count, th);
   TestBit.run_ex("ANV107_the_extension_is_case_sensitive", NULL,
                  test_anv107_the_extension_is_case_sensitive, th);
   TestBit.run_ex("ANV108_a_shebang_beats_the_asl_extension", NULL,
                  test_anv108_a_shebang_beats_the_asl_extension, th);
   TestBit.run_ex("ANV109_an_included_asl_file_is_refused_too", NULL,
                  test_anv109_an_included_asl_file_is_refused_too, th);
   TestBit.run_ex("ANV110_the_extension_refusal_is_at_1_1_whatever_leads_the_file", NULL,
                  test_anv110_the_extension_refusal_is_at_1_1_whatever_leads_the_file, th);
   return TestBit.report();
}
