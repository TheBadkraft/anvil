/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_writer.c - Unit tests for the streaming writer (anvil_writer.h)   *
 * ---------------------------------------------------------------------- *
 * Author: BadKraft                                                       *
 * File: test/unit/test_writer.c                                          *
 * ---------------------------------------------------------------------- *
 * Links src/writer/ and testbit only - no reader code - which is itself  *
 * the proof that the writer stands alone. Exact-output assertions here;  *
 * test_writer_roundtrip.c proves the output reads back through the real  *
 * parser.                                                                *
 * ********************************************************************** */

#include "anvil_writer.h"
#include "anvil_writer_vtable.h"
#include "testbit.h"
#include "../../src/writer/grammar.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void th(void) {}

// Finishes `w`, compares its text to `expected`, disposes it.
static void expect_text(anvil_writer w, const char *expected, const char *msg) {
   TestBit.is_not_null(w, msg);
   if (!w) {
      return;
   }
   bool finished = anvil_writer_finish(w);
   TestBit.is_true(finished, msg);
   size_t len = 0;
   const char *data = anvil_writer_data(w, &len);
   TestBit.is_not_null(data, msg);
   if (data) {
      TestBit.is_equal_str(expected, data, msg);
      TestBit.is_equal_int((long long)strlen(expected), (long long)len, msg);
   }
   anvil_writer_dispose(w);
}

// Runs `fn` against a fresh writer and expects the sticky error `code`.
typedef bool (*step_fn)(anvil_writer);
static void expect_error(anvil_writer_dialect d, step_fn fn, anvil_writer_err_code code,
                         const char *msg) {
   anvil_writer w = anvil_writer_new(d);
   TestBit.is_not_null(w, msg);
   if (!w) {
      return;
   }
   bool ok = fn(w);
   TestBit.is_false(ok, msg);
   TestBit.is_equal_int(code, anvil_writer_get_error(w), msg);
   TestBit.is_null(anvil_writer_data(w, NULL), msg);
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W01 - lifecycle: an empty document is just the shebang; NULL is safe
 * ---------------------------------------------------------------------- */
static void test_w01_lifecycle(void) {
   expect_text(anvil_writer_new(ANVIL_WRITER_AML), "#!aml\n\n", "W01: empty AML document");
   expect_text(anvil_writer_new(ANVIL_WRITER_AMP), "#!amp\n\n", "W01: empty AMP document");

   anvil_writer_dispose(NULL);
   TestBit.is_equal_int(ANVIL_WRITER_ERR_INVALID_ARGUMENT, anvil_writer_get_error(NULL),
                        "W01: NULL handle reports INVALID_ARGUMENT");
   TestBit.is_false(anvil_writer_statement(NULL, "x", NULL), "W01: NULL handle call fails");
   TestBit.is_null(anvil_writer_data(NULL, NULL), "W01: NULL handle has no data");
   TestBit.is_null(anvil_writer_new((anvil_writer_dialect)99), "W01: unknown dialect rejected");
   TestBit.is_true(anvil_writer_error_message(ANVIL_WRITER_ERR_STATE) != NULL,
                   "W01: error message never NULL");
   TestBit.is_true(anvil_writer_error_message((anvil_writer_err_code)999) != NULL,
                   "W01: unknown code still has a message");
}

/* ---------------------------------------------------------------------- *
 * W02 - every scalar kind, canonical `name := value;` lines
 * ---------------------------------------------------------------------- */
static void test_w02_scalars(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "name", NULL);
   anvil_writer_bare(w, "David");
   anvil_writer_statement(w, "n", NULL);
   anvil_writer_numeric(w, "-1.5e+3");
   anvil_writer_statement(w, "yes", NULL);
   anvil_writer_bool(w, true);
   anvil_writer_statement(w, "no", NULL);
   anvil_writer_bool(w, false);
   anvil_writer_statement(w, "nothing", NULL);
   anvil_writer_null(w);
   anvil_writer_statement(w, "s", NULL);
   anvil_writer_string(w, "a \"q\" \\ b\n\t\r", 12);
   anvil_writer_statement(w, "empty", NULL);
   anvil_writer_string(w, "", 0);
   anvil_writer_statement(w, "tagged", NULL);
   anvil_writer_blob(w, "date", "2026-07-07", 10);
   anvil_writer_statement(w, "untagged", NULL);
   anvil_writer_blob(w, NULL, "raw", 3);
   anvil_writer_statement(w, "alias", NULL);
   anvil_writer_varref(w, "name");
   expect_text(w,
               "#!aml\n\n"
               "name := David;\n"
               "n := -1.5e+3;\n"
               "yes := true;\n"
               "no := false;\n"
               "nothing := null;\n"
               "s := \"a \\\"q\\\" \\\\ b\\n\\t\\r\";\n"
               "empty := \"\";\n"
               "tagged := @date`2026-07-07`;\n"
               "untagged := `raw`;\n"
               "alias := $name;\n",
               "W02: all scalar kinds");
}

/* ---------------------------------------------------------------------- *
 * W03 - int and double helpers produce valid, shortest numeric text
 * ---------------------------------------------------------------------- *
 * A double's text must read back as the same double, with the grammar's
 * mandatory signed exponent.
 */
static void test_w03_int_and_double(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_int(w, 0);
   anvil_writer_statement(w, "b", NULL);
   anvil_writer_int(w, INT64_MIN);
   anvil_writer_statement(w, "c", NULL);
   anvil_writer_int(w, INT64_MAX);
   anvil_writer_statement(w, "d", NULL);
   anvil_writer_double(w, 0.1);
   anvil_writer_statement(w, "e", NULL);
   anvil_writer_double(w, 1e20);
   anvil_writer_statement(w, "f", NULL);
   anvil_writer_double(w, -2.5);
   anvil_writer_statement(w, "g", NULL);
   anvil_writer_double(w, 100.0);
   anvil_writer_statement(w, "h", NULL);
   anvil_writer_double(w, 1.0);
   anvil_writer_statement(w, "i", NULL);
   anvil_writer_double(w, -0.0);
   anvil_writer_statement(w, "j", NULL);
   anvil_writer_double(w, 1e6);
   anvil_writer_statement(w, "k", NULL);
   anvil_writer_double(w, 1e300);
   expect_text(w,
               "#!aml\n\n"
               "a := 0;\n"
               "b := -9223372036854775808;\n"
               "c := 9223372036854775807;\n"
               "d := 0.1;\n"
               "e := 1e+20;\n"
               "f := -2.5;\n"
               "g := 100.0;\n"
               "h := 1.0;\n"
               "i := -0.0;\n"
               "j := 1000000.0;\n"
               "k := 1e+300;\n",
               "W03: int/double text (an integral double keeps a '.0': BR-2612-anvl-writer-001 W6)");

   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "x", NULL);
   TestBit.is_false(anvil_writer_double(w, 1.0 / 0.0), "W03: infinity rejected");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_INVALID_NUMERIC, anvil_writer_get_error(w),
                        "W03: infinity is INVALID_NUMERIC");
   anvil_writer_dispose(w);
   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "x", NULL);
   TestBit.is_false(anvil_writer_double(w, 0.0 / 0.0), "W03: NaN rejected");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W04 - module header: attributes then includes, blank line before body
 * ---------------------------------------------------------------------- */
static void test_w04_header(void) {
   // The reader requires every include before the module attributes (4201 otherwise), so the writer
   // takes them in that order (BR-2610-anvl-writer-003).
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_include(w, "base.anvl");
   anvil_writer_attribute(w, "types", NULL);
   anvil_writer_attribute(w, "mixed", "true");
   anvil_writer_attribute_string(w, "note", "hello, world]", 13);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_int(w, 1);
   expect_text(w,
               "#!aml\n\n"
               "include \"base.anvl\";\n"
               "@[types]\n"
               "@[mixed=true]\n"
               "@[note=\"hello, world]\"]\n"
               "\n"
               "x := 1;\n",
               "W04: header include then attributes");
}

/* ---------------------------------------------------------------------- *
 * W04b - an include after a module attribute is refused (the reader's order: includes first)
 * ---------------------------------------------------------------------- */
static void test_w04b_include_after_attribute(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(anvil_writer_attribute(w, "doc", NULL), "W04b: module attribute accepted");
   TestBit.is_false(anvil_writer_include(w, "base.anvl"), "W04b: include after a module attribute fails");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_STATE, anvil_writer_get_error(w), "W04b: with STATE");
   anvil_writer_dispose(w);

   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_include(w, "a.anvl");
   anvil_writer_attribute(w, "k", NULL);
   TestBit.is_false(anvil_writer_include(w, "b.anvl"), "W04b: a second include after an attribute fails");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_STATE, anvil_writer_get_error(w), "W04b: with STATE (interleaved)");
   anvil_writer_dispose(w);

   w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(anvil_writer_include(w, "a.anvl") && anvil_writer_include(w, "b.anvl") &&
                      anvil_writer_attribute(w, "k", NULL),
                   "W04b: includes together, then attributes");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W05 - statement attributes group into one @[...], after `: base`
 * ---------------------------------------------------------------------- */
static void test_w05_statement_attributes_and_base(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "server", NULL);
   anvil_writer_attribute(w, "env", "production");
   anvil_writer_attribute(w, "active", NULL);
   anvil_writer_attribute_string(w, "label", "a b", 3);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "host", NULL);
   anvil_writer_bare(w, "localhost");
   anvil_writer_end_object(w);
   anvil_writer_statement(w, "derived", "server");
   anvil_writer_attribute(w, "x", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "port", NULL);
   anvil_writer_int(w, 8080);
   anvil_writer_end_object(w);
   expect_text(w,
               "#!aml\n\n"
               "server @[env=production, active, label=\"a b\"] := {\n"
               "   host := localhost;\n"
               "};\n"
               "derived : server @[x] := {\n"
               "   port := 8080;\n"
               "};\n",
               "W05: statement attributes and base");
}

/* ---------------------------------------------------------------------- *
 * W06 - collections: inline scalars, multi-line objects, nesting
 * ---------------------------------------------------------------------- */
static void test_w06_collections(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "tags", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_bare(w, "alpha");
   anvil_writer_string(w, "be ta", 5);
   anvil_writer_int(w, 3);
   anvil_writer_end_array(w);
   anvil_writer_statement(w, "coords", NULL);
   anvil_writer_begin_tuple(w);
   anvil_writer_int(w, 10);
   anvil_writer_int(w, 20);
   anvil_writer_end_tuple(w);
   anvil_writer_statement(w, "grid", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_begin_tuple(w);
   anvil_writer_int(w, 1);
   anvil_writer_int(w, 2);
   anvil_writer_end_tuple(w);
   anvil_writer_begin_array(w);
   anvil_writer_int(w, 3);
   anvil_writer_end_array(w);
   anvil_writer_end_array(w);
   anvil_writer_statement(w, "outer", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "items", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "id", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "id", NULL);
   anvil_writer_int(w, 2);
   anvil_writer_statement(w, "tags", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_bare(w, "x");
   anvil_writer_end_array(w);
   anvil_writer_end_object(w);
   anvil_writer_end_array(w);
   anvil_writer_end_object(w);
   expect_text(w,
               "#!aml\n\n"
               "tags := [alpha, \"be ta\", 3];\n"
               "coords := (10, 20);\n"
               "grid := [(1, 2), [3]];\n"
               "outer := {\n"
               "   items := [\n"
               "      {\n"
               "         id := 1;\n"
               "      },\n"
               "      {\n"
               "         id := 2;\n"
               "         tags := [x];\n"
               "      }\n"
               "   ];\n"
               "};\n",
               "W06: collections layout");
}

/* ---------------------------------------------------------------------- *
 * W07 - AMP: scalar statements and scalar-only collections are legal
 * ---------------------------------------------------------------------- */
static void test_w07_amp_legal(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AMP);
   anvil_writer_statement(w, "id", NULL);
   anvil_writer_int(w, 7);
   anvil_writer_statement(w, "tags", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_bare(w, "a");
   anvil_writer_bare(w, "b");
   anvil_writer_end_array(w);
   anvil_writer_statement(w, "pos", NULL);
   anvil_writer_begin_tuple(w);
   anvil_writer_int(w, 1);
   anvil_writer_int(w, 2);
   anvil_writer_end_tuple(w);
   anvil_writer_statement(w, "data", NULL);
   anvil_writer_blob(w, "bin", "xyz", 3);
   expect_text(w,
               "#!amp\n\n"
               "id := 7;\n"
               "tags := [a, b];\n"
               "pos := (1, 2);\n"
               "data := @bin`xyz`;\n",
               "W07: legal AMP document");
}

/* ---------------------------------------------------------------------- *
 * W08 - AMP forbids what the AMP parser forbids
 * ---------------------------------------------------------------------- */
static bool amp_module_attr(anvil_writer w) { return anvil_writer_attribute(w, "a", NULL); }
static bool amp_include(anvil_writer w) { return anvil_writer_include(w, "x.anvl"); }
static bool amp_base(anvil_writer w) { return anvil_writer_statement(w, "a", "b"); }
static bool amp_stmt_attr(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_attribute(w, "k", NULL);
}
static bool amp_object(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_object(w);
}
static bool amp_varref(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_varref(w, "b");
}
static bool amp_nested_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_begin_array(w);
}
static bool amp_object_element(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_tuple(w) &&
          anvil_writer_begin_object(w);
}

static void test_w08_amp_forbidden(void) {
   expect_error(ANVIL_WRITER_AMP, amp_module_attr, ANVIL_WRITER_ERR_DIALECT, "W08: module attribute");
   expect_error(ANVIL_WRITER_AMP, amp_include, ANVIL_WRITER_ERR_DIALECT, "W08: include");
   expect_error(ANVIL_WRITER_AMP, amp_base, ANVIL_WRITER_ERR_DIALECT, "W08: base");
   expect_error(ANVIL_WRITER_AMP, amp_stmt_attr, ANVIL_WRITER_ERR_DIALECT, "W08: statement attribute");
   expect_error(ANVIL_WRITER_AMP, amp_object, ANVIL_WRITER_ERR_DIALECT, "W08: object value");
   expect_error(ANVIL_WRITER_AMP, amp_varref, ANVIL_WRITER_ERR_DIALECT, "W08: varref");
   expect_error(ANVIL_WRITER_AMP, amp_nested_array, ANVIL_WRITER_ERR_DIALECT, "W08: nested array");
   expect_error(ANVIL_WRITER_AMP, amp_object_element, ANVIL_WRITER_ERR_DIALECT,
                "W08: object element");
}

/* ---------------------------------------------------------------------- *
 * W09 - identifiers: shape and reserved words
 * ---------------------------------------------------------------------- */
static bool id_empty(anvil_writer w) { return anvil_writer_statement(w, "", NULL); }
static bool id_null(anvil_writer w) { return anvil_writer_statement(w, NULL, NULL); }
static bool id_digit(anvil_writer w) { return anvil_writer_statement(w, "1a", NULL); }
static bool id_dash(anvil_writer w) { return anvil_writer_statement(w, "a-b", NULL); }
static bool id_base_bad(anvil_writer w) { return anvil_writer_statement(w, "a", "b c"); }
static bool id_kw_include(anvil_writer w) { return anvil_writer_statement(w, "include", NULL); }
static bool id_kw_import(anvil_writer w) { return anvil_writer_statement(w, "import", NULL); }
static bool id_kw_vars(anvil_writer w) { return anvil_writer_statement(w, "vars", NULL); }
static bool id_kw_true(anvil_writer w) { return anvil_writer_statement(w, "true", NULL); }
static bool id_kw_null(anvil_writer w) { return anvil_writer_statement(w, "null", NULL); }
static bool id_kw_base(anvil_writer w) { return anvil_writer_statement(w, "a", "false"); }
static bool id_attr_key(anvil_writer w) { return anvil_writer_attribute(w, "bad key", NULL); }
static bool id_varref(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_varref(w, "no.dots");
}

static void test_w09_identifiers(void) {
   expect_error(ANVIL_WRITER_AML, id_empty, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W09: empty name");
   expect_error(ANVIL_WRITER_AML, id_null, ANVIL_WRITER_ERR_INVALID_ARGUMENT, "W09: NULL name");
   expect_error(ANVIL_WRITER_AML, id_digit, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W09: leading digit");
   expect_error(ANVIL_WRITER_AML, id_dash, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W09: dash");
   expect_error(ANVIL_WRITER_AML, id_base_bad, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W09: bad base");
   expect_error(ANVIL_WRITER_AML, id_kw_include, ANVIL_WRITER_ERR_RESERVED_WORD, "W09: include");
   expect_error(ANVIL_WRITER_AML, id_kw_import, ANVIL_WRITER_ERR_RESERVED_WORD, "W09: import");
   expect_error(ANVIL_WRITER_AML, id_kw_vars, ANVIL_WRITER_ERR_RESERVED_WORD, "W09: vars");
   expect_error(ANVIL_WRITER_AML, id_kw_true, ANVIL_WRITER_ERR_RESERVED_WORD, "W09: true");
   expect_error(ANVIL_WRITER_AML, id_kw_null, ANVIL_WRITER_ERR_RESERVED_WORD, "W09: null");
   expect_error(ANVIL_WRITER_AML, id_kw_base, ANVIL_WRITER_ERR_RESERVED_WORD, "W09: reserved base");
   expect_error(ANVIL_WRITER_AML, id_attr_key, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W09: attr key");
   expect_error(ANVIL_WRITER_AML, id_varref, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W09: varref name");
}

/* ---------------------------------------------------------------------- *
 * W10 - numeric, bare, blob, attribute-value and include validation
 * ---------------------------------------------------------------------- */
#define VALUE_STEP(name, call)                                                                \
   static bool name(anvil_writer w) { return anvil_writer_statement(w, "a", NULL) && (call); }

VALUE_STEP(num_trailing_dot, anvil_writer_numeric(w, "1."))
VALUE_STEP(num_plus, anvil_writer_numeric(w, "+1"))
VALUE_STEP(num_unsigned_exp, anvil_writer_numeric(w, "1e5"))
VALUE_STEP(num_empty, anvil_writer_numeric(w, ""))
VALUE_STEP(num_hex, anvil_writer_numeric(w, "0x10"))
VALUE_STEP(bare_numeric, anvil_writer_bare(w, "123"))
VALUE_STEP(bare_trailing_dot, anvil_writer_bare(w, "1."))
VALUE_STEP(bare_unsigned_exp, anvil_writer_bare(w, "1e5"))
VALUE_STEP(bare_empty_exp, anvil_writer_bare(w, "1e"))
VALUE_STEP(bare_dot_exp, anvil_writer_bare(w, "5.e3"))
VALUE_STEP(num_unsigned_exp_upper, anvil_writer_numeric(w, "-1.5E3"))
VALUE_STEP(num_empty_exp, anvil_writer_numeric(w, "1e"))
VALUE_STEP(num_sign_only_exp, anvil_writer_numeric(w, "1e+"))
VALUE_STEP(bare_signed_exp, anvil_writer_bare(w, "1.e+5"))
VALUE_STEP(bare_neg_numeric, anvil_writer_bare(w, "-1.5"))
VALUE_STEP(bare_true, anvil_writer_bare(w, "true"))
VALUE_STEP(bare_include, anvil_writer_bare(w, "include"))
VALUE_STEP(bare_space, anvil_writer_bare(w, "a b"))
VALUE_STEP(bare_empty, anvil_writer_bare(w, ""))
VALUE_STEP(bare_comment, anvil_writer_bare(w, "//x"))
VALUE_STEP(bare_block_comment, anvil_writer_bare(w, "/*x"))
VALUE_STEP(bare_at, anvil_writer_bare(w, "a@b"))
VALUE_STEP(bare_leading_dollar, anvil_writer_bare(w, "$x"))
VALUE_STEP(blob_backtick, anvil_writer_blob(w, "t", "a`b", 3))
VALUE_STEP(blob_long_tag, anvil_writer_blob(w, "abcdefghijklmnopqrstuvwxyz0123456", "x", 1))
VALUE_STEP(blob_bad_tag, anvil_writer_blob(w, "1x", "x", 1))

static bool attr_array(anvil_writer w) { return anvil_writer_attribute(w, "k", "[x"); }
static bool attr_array_closed(anvil_writer w) { return anvil_writer_attribute(w, "k", "[x\"]\""); }
static bool attr_tuple(anvil_writer w) { return anvil_writer_attribute(w, "k", "(1)"); }
static bool attr_object(anvil_writer w) { return anvil_writer_attribute(w, "k", "{a}"); }
static bool attr_object_empty(anvil_writer w) { return anvil_writer_attribute(w, "k", "{}"); }
static bool attr_module_object(anvil_writer w) { return anvil_writer_attribute(w, "k", "{a}"); }
static bool attr_scalars_ok(anvil_writer w) {
   return anvil_writer_attribute(w, "a", "done") && anvil_writer_attribute(w, "b", "5") &&
          anvil_writer_attribute(w, "c", "true") && anvil_writer_attribute(w, "d", "\"[x]\"") &&
          anvil_writer_attribute(w, "e", "b{c}") && anvil_writer_attribute_string(w, "f", "(1)", 3) &&
          anvil_writer_attribute_string(w, "g", "{a}", 3);
}
static bool attr_blob(anvil_writer w) { return anvil_writer_attribute(w, "k", "@t`z`"); }
static bool attr_blob_untagged(anvil_writer w) { return anvil_writer_attribute(w, "k", "`z`"); }
static bool attr_comma(anvil_writer w) { return anvil_writer_attribute(w, "k", "a,b"); }
static bool attr_bracket(anvil_writer w) { return anvil_writer_attribute(w, "k", "a]"); }
static bool attr_varref(anvil_writer w) { return anvil_writer_attribute(w, "k", "$x"); }
static bool attr_empty(anvil_writer w) { return anvil_writer_attribute(w, "k", ""); }
static bool attr_space(anvil_writer w) { return anvil_writer_attribute(w, "k", " a"); }
static bool attr_open_quote(anvil_writer w) { return anvil_writer_attribute(w, "k", "\"a"); }
static bool attr_string_quote(anvil_writer w) {
   return anvil_writer_attribute_string(w, "k", "a\"b", 3);
}
static bool inc_empty(anvil_writer w) { return anvil_writer_include(w, ""); }
static bool inc_quote(anvil_writer w) { return anvil_writer_include(w, "a\"b"); }
static bool inc_newline(anvil_writer w) { return anvil_writer_include(w, "a\nb"); }

static void test_w10_value_validation(void) {
   expect_error(ANVIL_WRITER_AML, num_trailing_dot, ANVIL_WRITER_ERR_INVALID_NUMERIC, "W10: '1.'");
   expect_error(ANVIL_WRITER_AML, num_plus, ANVIL_WRITER_ERR_INVALID_NUMERIC, "W10: '+1'");
   expect_error(ANVIL_WRITER_AML, num_empty_exp, ANVIL_WRITER_ERR_INVALID_NUMERIC, "W10: '1e'");
   expect_error(ANVIL_WRITER_AML, num_sign_only_exp, ANVIL_WRITER_ERR_INVALID_NUMERIC, "W10: '1e+'");
   expect_error(ANVIL_WRITER_AML, bare_unsigned_exp, ANVIL_WRITER_ERR_INVALID_BARE,
                "W10: bare '1e5' (the reader reads it as numeric)");
   expect_error(ANVIL_WRITER_AML, bare_empty_exp, ANVIL_WRITER_ERR_INVALID_BARE,
                "W10: bare '1e' (the reader errors on it)");
   expect_error(ANVIL_WRITER_AML, bare_dot_exp, ANVIL_WRITER_ERR_INVALID_BARE,
                "W10: bare '5.e3' (the reader errors on it)");
   expect_error(ANVIL_WRITER_AML, num_empty, ANVIL_WRITER_ERR_INVALID_NUMERIC, "W10: empty numeric");
   expect_error(ANVIL_WRITER_AML, num_hex, ANVIL_WRITER_ERR_INVALID_NUMERIC, "W10: hex");
   expect_error(ANVIL_WRITER_AML, bare_numeric, ANVIL_WRITER_ERR_INVALID_BARE, "W10: bare '123'");
   expect_error(ANVIL_WRITER_AML, bare_trailing_dot, ANVIL_WRITER_ERR_INVALID_BARE,
                "W10: bare '1.' (the reader reads it as numeric)");
   expect_error(ANVIL_WRITER_AML, bare_signed_exp, ANVIL_WRITER_ERR_INVALID_BARE,
                "W10: bare '1.e+5' (the reader reads it as numeric)");
   expect_error(ANVIL_WRITER_AML, bare_neg_numeric, ANVIL_WRITER_ERR_INVALID_BARE, "W10: bare '-1.5'");
   expect_error(ANVIL_WRITER_AML, bare_true, ANVIL_WRITER_ERR_RESERVED_WORD, "W10: bare 'true'");
   expect_error(ANVIL_WRITER_AML, bare_include, ANVIL_WRITER_ERR_RESERVED_WORD, "W10: bare 'include'");
   expect_error(ANVIL_WRITER_AML, bare_space, ANVIL_WRITER_ERR_INVALID_BARE, "W10: bare with space");
   expect_error(ANVIL_WRITER_AML, bare_empty, ANVIL_WRITER_ERR_INVALID_BARE, "W10: empty bare");
   expect_error(ANVIL_WRITER_AML, bare_comment, ANVIL_WRITER_ERR_INVALID_BARE, "W10: bare '//x'");
   expect_error(ANVIL_WRITER_AML, bare_block_comment, ANVIL_WRITER_ERR_INVALID_BARE,
                "W10: bare slash-star");
   expect_error(ANVIL_WRITER_AML, bare_at, ANVIL_WRITER_ERR_INVALID_BARE, "W10: bare with '@'");
   expect_error(ANVIL_WRITER_AML, bare_leading_dollar, ANVIL_WRITER_ERR_INVALID_BARE,
                "W10: bare leading '$'");
   expect_error(ANVIL_WRITER_AML, blob_backtick, ANVIL_WRITER_ERR_INVALID_BLOB, "W10: blob backtick");
   expect_error(ANVIL_WRITER_AML, blob_long_tag, ANVIL_WRITER_ERR_INVALID_BLOB, "W10: 33-char tag");
   expect_error(ANVIL_WRITER_AML, blob_bad_tag, ANVIL_WRITER_ERR_INVALID_BLOB, "W10: bad blob tag");

   expect_error(ANVIL_WRITER_AML, attr_array, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr '[x'");
   expect_error(ANVIL_WRITER_AML, attr_array_closed, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W10: attr starting with '[' (the reader's 2006)");
   expect_error(ANVIL_WRITER_AML, attr_tuple, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr '(1)'");
   expect_error(ANVIL_WRITER_AML, attr_object, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr '{a}'");
   expect_error(ANVIL_WRITER_AML, attr_object_empty, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W10: attr '{}'");
   expect_error(ANVIL_WRITER_AML, attr_module_object, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W10: module attr '{a}'");
   {
      anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
      TestBit.is_true(attr_scalars_ok(w), "W10: bare scalars and quoted text with brackets are accepted");
      anvil_writer_dispose(w);
   }
   expect_error(ANVIL_WRITER_AML, attr_blob, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr tagged blob");
   expect_error(ANVIL_WRITER_AML, attr_blob_untagged, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W10: attr untagged blob");
   expect_error(ANVIL_WRITER_AML, attr_comma, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr ','");
   expect_error(ANVIL_WRITER_AML, attr_bracket, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr ']'");
   expect_error(ANVIL_WRITER_AML, attr_varref, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr '$'");
   expect_error(ANVIL_WRITER_AML, attr_empty, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, "W10: attr empty");
   expect_error(ANVIL_WRITER_AML, attr_space, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W10: attr leading space");
   expect_error(ANVIL_WRITER_AML, attr_open_quote, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W10: attr unterminated quote");
   expect_error(ANVIL_WRITER_AML, attr_string_quote, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W10: attribute_string with '\"'");
   expect_error(ANVIL_WRITER_AML, inc_empty, ANVIL_WRITER_ERR_INVALID_INCLUDE_PATH, "W10: empty include");
   expect_error(ANVIL_WRITER_AML, inc_quote, ANVIL_WRITER_ERR_INVALID_INCLUDE_PATH, "W10: include quote");
   expect_error(ANVIL_WRITER_AML, inc_newline, ANVIL_WRITER_ERR_INVALID_INCLUDE_PATH,
                "W10: include newline");
}

/* ---------------------------------------------------------------------- *
 * W11 - accepted edge cases: tokens that look risky but round-trip
 * ---------------------------------------------------------------------- */
static void test_w11_accepted_edges(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   const char *bares[] = {"1ex", "1e3x", "007x", "a-b", "/usr/bin", "a:b", "x$y", ".hidden", "_x", "Truthy",
                          "1.5.2", "09-02-2026"};
   for (size_t i = 0; i < sizeof bares / sizeof *bares; i++) {
      char name[16];
      snprintf(name, sizeof name, "b%zu", i);
      anvil_writer_statement(w, name, NULL);
      TestBit.is_true(anvil_writer_bare(w, bares[i]), bares[i]);
   }
   TestBit.is_equal_int(ANVIL_WRITER_OK, anvil_writer_get_error(w), "W11: no error after edge bares");
   anvil_writer_dispose(w);

   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "n", NULL);
   TestBit.is_true(anvil_writer_numeric(w, "007"), "W11: leading zeros are numeric");
   anvil_writer_statement(w, "e", NULL);
   TestBit.is_true(anvil_writer_numeric(w, "1e5"), "W11: an unsigned exponent is numeric");
   anvil_writer_statement(w, "f", NULL);
   TestBit.is_true(anvil_writer_numeric(w, "-1.5E3"), "W11: a signless upper-case exponent is numeric");
   anvil_writer_statement(w, "m", NULL);
   TestBit.is_true(anvil_writer_numeric(w, "18446744073709551615"), "W11: beyond int64 is numeric");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W12 - collection size rules
 * ---------------------------------------------------------------------- */
static bool empty_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_end_array(w);
}
static bool empty_tuple(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_tuple(w) &&
          anvil_writer_end_tuple(w);
}
static bool single_tuple(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_tuple(w) &&
          anvil_writer_int(w, 1) && anvil_writer_end_tuple(w);
}
static bool empty_object(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_end_object(w);
}
static bool base_scalar(anvil_writer w) {
   return anvil_writer_statement(w, "a", "b") && anvil_writer_int(w, 1);
}
static bool base_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", "b") && anvil_writer_begin_array(w);
}

static void test_w12_collection_rules(void) {
   expect_error(ANVIL_WRITER_AML, empty_array, ANVIL_WRITER_ERR_EMPTY_COLLECTION, "W12: empty array");
   expect_error(ANVIL_WRITER_AML, empty_tuple, ANVIL_WRITER_ERR_EMPTY_COLLECTION, "W12: empty tuple");
   expect_error(ANVIL_WRITER_AML, single_tuple, ANVIL_WRITER_ERR_EMPTY_COLLECTION, "W12: 1-tuple");
   expect_error(ANVIL_WRITER_AML, empty_object, ANVIL_WRITER_ERR_EMPTY_COLLECTION, "W12: empty object");
   expect_error(ANVIL_WRITER_AML, base_scalar, ANVIL_WRITER_ERR_INHERITANCE_REQUIRES_OBJECT,
                "W12: base with scalar value");
   expect_error(ANVIL_WRITER_AML, base_array, ANVIL_WRITER_ERR_INHERITANCE_REQUIRES_OBJECT,
                "W12: base with array value");
}

/* ---------------------------------------------------------------------- *
 * W13 - call-order (state) errors
 * ---------------------------------------------------------------------- */
static bool value_without_statement(anvil_writer w) { return anvil_writer_int(w, 1); }
static bool statement_in_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_statement(w, "b", NULL);
}
static bool statement_twice(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_statement(w, "b", NULL);
}
static bool value_in_object(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_int(w, 1);
}
static bool attr_after_value(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_attribute(w, "k", NULL);
}
static bool module_attr_after_statement(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_include(w, "x.anvl");
}
static bool attr_in_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_attribute(w, "k", NULL);
}
static bool end_without_begin(anvil_writer w) { return anvil_writer_end_array(w); }
static bool mismatched_end(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_int(w, 1) && anvil_writer_end_tuple(w);
}
static bool finish_open_statement(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_finish(w);
}
static bool finish_open_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_int(w, 1) && anvil_writer_finish(w);
}
static bool write_after_finish(anvil_writer w) {
   return anvil_writer_finish(w) && anvil_writer_statement(w, "a", NULL);
}
static bool dangling_base_end(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "b", NULL) && anvil_writer_end_object(w);
}

static void test_w13_state_errors(void) {
   expect_error(ANVIL_WRITER_AML, value_without_statement, ANVIL_WRITER_ERR_STATE,
                "W13: value with no statement");
   expect_error(ANVIL_WRITER_AML, statement_in_array, ANVIL_WRITER_ERR_STATE,
                "W13: statement inside array");
   expect_error(ANVIL_WRITER_AML, statement_twice, ANVIL_WRITER_ERR_STATE,
                "W13: statement before previous completed");
   expect_error(ANVIL_WRITER_AML, value_in_object, ANVIL_WRITER_ERR_STATE,
                "W13: bare value inside object");
   expect_error(ANVIL_WRITER_AML, attr_after_value, ANVIL_WRITER_ERR_STATE,
                "W13: attribute after value");
   expect_error(ANVIL_WRITER_AML, module_attr_after_statement, ANVIL_WRITER_ERR_STATE,
                "W13: include after the first statement");
   expect_error(ANVIL_WRITER_AML, attr_in_array, ANVIL_WRITER_ERR_STATE, "W13: attribute in array");
   expect_error(ANVIL_WRITER_AML, end_without_begin, ANVIL_WRITER_ERR_STATE, "W13: end with no begin");
   expect_error(ANVIL_WRITER_AML, mismatched_end, ANVIL_WRITER_ERR_STATE, "W13: mismatched end");
   expect_error(ANVIL_WRITER_AML, finish_open_statement, ANVIL_WRITER_ERR_UNFINISHED,
                "W13: finish with open statement");
   expect_error(ANVIL_WRITER_AML, finish_open_array, ANVIL_WRITER_ERR_UNFINISHED,
                "W13: finish with open array");
   expect_error(ANVIL_WRITER_AML, write_after_finish, ANVIL_WRITER_ERR_STATE,
                "W13: write after finish");
   expect_error(ANVIL_WRITER_AML, dangling_base_end, ANVIL_WRITER_ERR_STATE,
                "W13: end_object with a statement still open");
}

/* ---------------------------------------------------------------------- *
 * W14 - the first error is sticky and data stays unavailable
 * ---------------------------------------------------------------------- */
static void test_w14_sticky_error(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "bad name", NULL);
   TestBit.is_equal_int(ANVIL_WRITER_ERR_INVALID_IDENTIFIER, anvil_writer_get_error(w),
                        "W14: first error recorded");
   TestBit.is_false(anvil_writer_statement(w, "ok", NULL), "W14: later valid call still fails");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_INVALID_IDENTIFIER, anvil_writer_get_error(w),
                        "W14: error not overwritten");
   TestBit.is_false(anvil_writer_finish(w), "W14: finish fails");
   TestBit.is_null(anvil_writer_data(w, NULL), "W14: no data after error");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W15 - data: only after finish; length out-param optional; large output
 * ---------------------------------------------------------------------- */
static void test_w15_data_and_growth(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_int(w, 1);
   TestBit.is_null(anvil_writer_data(w, NULL), "W15: no data before finish");
   TestBit.is_true(anvil_writer_finish(w), "W15: finish");
   TestBit.is_true(anvil_writer_finish(w), "W15: finish is idempotent");
   TestBit.is_not_null(anvil_writer_data(w, NULL), "W15: length out-param is optional");
   anvil_writer_dispose(w);

   // Far past any initial buffer size: forces repeated growth.
   w = anvil_writer_new(ANVIL_WRITER_AML);
   size_t payload_len = 1000000;
   char *payload = malloc(payload_len);
   memset(payload, 'A', payload_len);
   anvil_writer_statement(w, "big", NULL);
   anvil_writer_string(w, payload, payload_len);
   TestBit.is_true(anvil_writer_finish(w), "W15: large document finishes");
   size_t len = 0;
   const char *data = anvil_writer_data(w, &len);
   TestBit.is_equal_int((long long)(strlen("#!aml\n\nbig := \"") + payload_len + strlen("\";\n")),
                        (long long)len, "W15: large document length");
   TestBit.is_true(data && data[len] == '\0', "W15: NUL-terminated past the reported length");
   free(payload);
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W16 - vtable fields are pointer-identical to the flat functions
 * ---------------------------------------------------------------------- */
static void test_w16_vtable_matches_flat(void) {
   TestBit.is_true(Writer.create == anvil_writer_new, "W16: create");
   TestBit.is_true(Writer.dispose == anvil_writer_dispose, "W16: dispose");
   TestBit.is_true(Writer.get_error == anvil_writer_get_error, "W16: get_error");
   TestBit.is_true(Writer.error_message == anvil_writer_error_message, "W16: error_message");
   TestBit.is_true(Writer.attribute == anvil_writer_attribute, "W16: attribute");
   TestBit.is_true(Writer.attribute_string == anvil_writer_attribute_string, "W16: attribute_string");
   TestBit.is_true(Writer.include == anvil_writer_include, "W16: include");
   TestBit.is_true(Writer.statement == anvil_writer_statement, "W16: statement");
   TestBit.is_true(Writer.null_value == anvil_writer_null, "W16: null_value");
   TestBit.is_true(Writer.bool_value == anvil_writer_bool, "W16: bool_value");
   TestBit.is_true(Writer.numeric == anvil_writer_numeric, "W16: numeric");
   TestBit.is_true(Writer.int_value == anvil_writer_int, "W16: int_value");
   TestBit.is_true(Writer.double_value == anvil_writer_double, "W16: double_value");
   TestBit.is_true(Writer.string == anvil_writer_string, "W16: string");
   TestBit.is_true(Writer.bare == anvil_writer_bare, "W16: bare");
   TestBit.is_true(Writer.blob == anvil_writer_blob, "W16: blob");
   TestBit.is_true(Writer.varref == anvil_writer_varref, "W16: varref");
   TestBit.is_true(Writer.begin_array == anvil_writer_begin_array, "W16: begin_array");
   TestBit.is_true(Writer.end_array == anvil_writer_end_array, "W16: end_array");
   TestBit.is_true(Writer.begin_tuple == anvil_writer_begin_tuple, "W16: begin_tuple");
   TestBit.is_true(Writer.end_tuple == anvil_writer_end_tuple, "W16: end_tuple");
   TestBit.is_true(Writer.begin_object == anvil_writer_begin_object, "W16: begin_object");
   TestBit.is_true(Writer.end_object == anvil_writer_end_object, "W16: end_object");
   TestBit.is_true(Writer.finish == anvil_writer_finish, "W16: finish");
   TestBit.is_true(Writer.data == anvil_writer_data, "W16: data");
   TestBit.is_true(Writer.statement_block == anvil_writer_statement_block, "W16: statement_block");
}

/* ---------------------------------------------------------------------- *
 * W17 - a top-level name can't be declared twice (the reader's resolver
 * rejects it), and neither can a field within one object (the reader rejects
 * that too, BR-2610-anvl-parser-005: those inputs used to be legal and are
 * now invalid by owner decision); a nested name may match a top-level one
 * ---------------------------------------------------------------------- */
static bool dup_top_level(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "a", NULL);
}
static bool dup_top_level_after_object(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "x", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_end_object(w) && anvil_writer_statement(w, "a", NULL);
}

static void test_w17_duplicate_names(void) {
   expect_error(ANVIL_WRITER_AML, dup_top_level, ANVIL_WRITER_ERR_DUPLICATE_NAME,
                "W17: duplicate top-level name");
   expect_error(ANVIL_WRITER_AML, dup_top_level_after_object, ANVIL_WRITER_ERR_DUPLICATE_NAME,
                "W17: duplicate top-level name after an object");
   expect_error(ANVIL_WRITER_AMP, dup_top_level, ANVIL_WRITER_ERR_DUPLICATE_NAME,
                "W17: duplicate top-level name in AMP");

   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_statement(w, "c", NULL);
   anvil_writer_int(w, 2);
   anvil_writer_end_object(w);
   anvil_writer_statement(w, "b", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_end_array(w);
   expect_text(w,
               "#!aml\n\n"
               "a := {\n"
               "   a := 1;\n"
               "   c := 2;\n"
               "};\n"
               "b := [\n"
               "   {\n"
               "      a := 1;\n"
               "   }\n"
               "];\n",
               "W17: a nested name may match a top-level one");

   // enough distinct names to force the name set to grow, then one repeat
   w = anvil_writer_new(ANVIL_WRITER_AML);
   char name[16];
   for (int i = 0; i < 5000; i++) {
      snprintf(name, sizeof name, "n%d", i);
      anvil_writer_statement(w, name, NULL);
      anvil_writer_int(w, i);
   }
   TestBit.is_equal_int(ANVIL_WRITER_OK, anvil_writer_get_error(w), "W17: 5000 distinct names");
   TestBit.is_false(anvil_writer_statement(w, "n4321", NULL), "W17: repeat after growth rejected");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_DUPLICATE_NAME, anvil_writer_get_error(w),
                        "W17: repeat after growth is DUPLICATE_NAME");
   anvil_writer_dispose(w);
}


/* ---------------------------------------------------------------------- *
 * W20 (BR-2610-anvl-parser-005) - a field repeated within one object, at any
 * depth, is rejected: the reader rejects it (4001)
 * ---------------------------------------------------------------------- */
static bool dup_depth1(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "a", NULL);
}
static bool dup_depth1_after_other(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "b", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "a", NULL);
}
static bool dup_depth2(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "p", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "c", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "c", NULL);
}
static bool dup_in_array(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_begin_object(w) && anvil_writer_statement(w, "a", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_statement(w, "a", NULL);
}
static bool dup_in_tuple(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_begin_tuple(w) &&
          anvil_writer_int(w, 1) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "a", NULL);
}
static bool dup_in_second_array_element(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_begin_object(w) && anvil_writer_statement(w, "a", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_end_object(w) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "b", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "b", NULL);
}
static bool dup_with_attributes_between(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "a", NULL) && anvil_writer_attribute(w, "k", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_statement(w, "a", NULL);
}
static bool dup_with_base(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) &&
          anvil_writer_statement(w, "a", "base");
}

static void test_w20_duplicate_fields(void) {
   expect_error(ANVIL_WRITER_AML, dup_depth1, ANVIL_WRITER_ERR_DUPLICATE_FIELD, "W20: depth 1");
   expect_error(ANVIL_WRITER_AML, dup_depth1_after_other, ANVIL_WRITER_ERR_DUPLICATE_FIELD,
                "W20: depth 1, another field between");
   expect_error(ANVIL_WRITER_AML, dup_depth2, ANVIL_WRITER_ERR_DUPLICATE_FIELD, "W20: depth 2");
   expect_error(ANVIL_WRITER_AML, dup_in_array, ANVIL_WRITER_ERR_DUPLICATE_FIELD,
                "W20: object inside an array");
   expect_error(ANVIL_WRITER_AML, dup_in_tuple, ANVIL_WRITER_ERR_DUPLICATE_FIELD,
                "W20: object inside a tuple");
   expect_error(ANVIL_WRITER_AML, dup_in_second_array_element, ANVIL_WRITER_ERR_DUPLICATE_FIELD,
                "W20: second object of an array");
   expect_error(ANVIL_WRITER_AML, dup_with_attributes_between, ANVIL_WRITER_ERR_DUPLICATE_FIELD,
                "W20: with an attribute on the first");
   expect_error(ANVIL_WRITER_AML, dup_with_base, ANVIL_WRITER_ERR_DUPLICATE_FIELD,
                "W20: repeat declared with a base");

   // legal neighbours
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "a", NULL); // the same name in the next element is fine
   anvil_writer_int(w, 2);
   anvil_writer_statement(w, "o", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "a", NULL); // and at another depth
   anvil_writer_int(w, 3);
   anvil_writer_end_object(w);
   anvil_writer_end_object(w);
   anvil_writer_end_array(w);
   TestBit.is_true(anvil_writer_finish(w), "W20: same name in sibling and nested objects is legal");
   anvil_writer_dispose(w);

   // enough fields to force the set to grow, then one repeat
   w = anvil_writer_new(ANVIL_WRITER_AML);
   char name[16];
   anvil_writer_statement(w, "o", NULL);
   anvil_writer_begin_object(w);
   for (int i = 0; i < 3000; i++) {
      snprintf(name, sizeof name, "f%d", i);
      anvil_writer_statement(w, name, NULL);
      anvil_writer_int(w, i);
   }
   TestBit.is_equal_int(ANVIL_WRITER_OK, anvil_writer_get_error(w), "W20: 3000 distinct fields");
   TestBit.is_false(anvil_writer_statement(w, "f1234", NULL), "W20: repeat after growth rejected");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_DUPLICATE_FIELD, anvil_writer_get_error(w),
                        "W20: repeat after growth is DUPLICATE_FIELD");
   anvil_writer_dispose(w);

   TestBit.is_true(anvil_writer_error_message(ANVIL_WRITER_ERR_DUPLICATE_FIELD) != NULL &&
                      strcmp(anvil_writer_error_message(ANVIL_WRITER_ERR_DUPLICATE_FIELD),
                             "unknown error") != 0,
                   "W20: DUPLICATE_FIELD has a message");
}

/* ---------------------------------------------------------------------- *
 * W21 (BR-2610-anvl-parser-005) - an attribute key repeated on one statement,
 * or in the module header, is rejected: the reader rejects it (4013)
 * ---------------------------------------------------------------------- */
static bool dup_attr_statement(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_attribute(w, "a", "1") &&
          anvil_writer_attribute(w, "a", "2");
}
static bool dup_attr_statement_flag(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_attribute(w, "f", NULL) &&
          anvil_writer_attribute(w, "g", NULL) && anvil_writer_attribute(w, "f", NULL);
}
static bool dup_attr_statement_string(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_attribute(w, "a", "1") &&
          anvil_writer_attribute_string(w, "a", "s", 1);
}
static bool dup_attr_nested(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "x", NULL) && anvil_writer_attribute(w, "k", NULL) &&
          anvil_writer_attribute(w, "k", NULL);
}
static bool dup_attr_in_array_object(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_begin_object(w) && anvil_writer_statement(w, "x", NULL) &&
          anvil_writer_attribute(w, "k", NULL) && anvil_writer_attribute(w, "k", NULL);
}
static bool dup_attr_module(anvil_writer w) {
   return anvil_writer_attribute(w, "m", "1") && anvil_writer_attribute(w, "n", NULL) &&
          anvil_writer_attribute(w, "m", "2");
}
static bool dup_attr_module_string(anvil_writer w) {
   return anvil_writer_attribute(w, "m", NULL) && anvil_writer_attribute_string(w, "m", "s", 1);
}

static void test_w21_duplicate_attribute_keys(void) {
   expect_error(ANVIL_WRITER_AML, dup_attr_statement, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY,
                "W21: statement");
   expect_error(ANVIL_WRITER_AML, dup_attr_statement_flag, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY,
                "W21: statement, flags");
   expect_error(ANVIL_WRITER_AML, dup_attr_statement_string, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY,
                "W21: statement, raw then quoted");
   expect_error(ANVIL_WRITER_AML, dup_attr_nested, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY,
                "W21: nested statement");
   expect_error(ANVIL_WRITER_AML, dup_attr_in_array_object, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY,
                "W21: statement of an object in an array");
   expect_error(ANVIL_WRITER_AML, dup_attr_module, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY,
                "W21: module");
   expect_error(ANVIL_WRITER_AML, dup_attr_module_string, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY,
                "W21: module, flag then quoted");

   // legal neighbours: the same key on two statements, and in the module and on a statement
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_attribute(w, "k", NULL);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_attribute(w, "k", NULL);
   anvil_writer_attribute(w, "K", NULL); // keys are case sensitive
   anvil_writer_int(w, 1);
   anvil_writer_statement(w, "y", NULL);
   anvil_writer_attribute(w, "k", NULL);
   anvil_writer_int(w, 2);
   TestBit.is_true(anvil_writer_finish(w), "W21: same key on different statements is legal");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W22 (BR-2610-anvl-parser-005) - a keyword or reserved word is refused as a
 * name at any level: statement, field at every depth, attribute key. The
 * reader refuses them (4003, 4004).
 * ---------------------------------------------------------------------- */
static bool kw_attr_statement(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_attribute(w, "include", NULL);
}
static bool kw_attr_statement_string(anvil_writer w) {
   return anvil_writer_statement(w, "x", NULL) && anvil_writer_attribute_string(w, "true", "s", 1);
}
static bool kw_attr_module(anvil_writer w) { return anvil_writer_attribute(w, "vars", "1"); }
static bool kw_attr_module_string(anvil_writer w) {
   return anvil_writer_attribute_string(w, "null", "s", 1);
}
static bool kw_attr_nested(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "x", NULL) && anvil_writer_attribute(w, "import", NULL);
}
static bool kw_statement(anvil_writer w) { return anvil_writer_statement(w, "false", NULL); }
static bool kw_field(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "null", NULL);
}
static bool kw_field_depth2(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "p", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "include", NULL);
}
static bool kw_field_in_array(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_begin_object(w) && anvil_writer_statement(w, "vars", NULL);
}
static void test_w22_keyword_names(void) {
   const anvil_writer_err_code R = ANVIL_WRITER_ERR_RESERVED_WORD;
   expect_error(ANVIL_WRITER_AML, kw_attr_statement, R, "W22: attribute key, statement");
   expect_error(ANVIL_WRITER_AML, kw_attr_statement_string, R, "W22: attribute key, statement, string");
   expect_error(ANVIL_WRITER_AML, kw_attr_module, R, "W22: attribute key, module");
   expect_error(ANVIL_WRITER_AML, kw_attr_module_string, R, "W22: attribute key, module, string");
   expect_error(ANVIL_WRITER_AML, kw_attr_nested, R, "W22: attribute key, nested statement");
   expect_error(ANVIL_WRITER_AML, kw_statement, R, "W22: statement name");
   expect_error(ANVIL_WRITER_AML, kw_field, R, "W22: field, depth 1");
   expect_error(ANVIL_WRITER_AML, kw_field_depth2, R, "W22: field, depth 2");
   expect_error(ANVIL_WRITER_AML, kw_field_in_array, R, "W22: field of an object in an array");
   const char *words[] = {"include", "import", "vars", "true", "false", "null"};
   for (size_t i = 0; i < 6; i++) {
      anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
      TestBit.is_false(anvil_writer_attribute(w, words[i], NULL), words[i]);
      TestBit.is_equal_int(R, anvil_writer_get_error(w), words[i]);
      anvil_writer_dispose(w);
   }
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_attribute(w, "included", NULL);
   anvil_writer_attribute(w, "Include", NULL);
   anvil_writer_int(w, 1);
   TestBit.is_true(anvil_writer_finish(w), "W22: a longer or differently cased word is a fine key");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W18 (BR-2610-anvl-writer-001) - the name-set hash is true 64-bit FNV-1a, whatever size_t is
 * ---------------------------------------------------------------------- */
static void test_w18_hash_is_fnv1a_64(void) {
   TestBit.is_true(wg_hash_name("") == UINT64_C(0xcbf29ce484222325), "W18: FNV-1a(\"\") offset basis");
   TestBit.is_true(wg_hash_name("a") == UINT64_C(0xaf63dc4c8601ec8c), "W18: FNV-1a(\"a\")");
   TestBit.is_true(wg_hash_name("foobar") == UINT64_C(0x85944171f73967e8), "W18: FNV-1a(\"foobar\")");
   TestBit.is_true(wg_hash_name("a") != wg_hash_name("b"), "W18: different names hash differently");
}

// Enough names to force several nameset_grow passes (64 -> 128 -> ... -> 4096): every name stays
// found, a repeat is a duplicate, and a new name is new.
static void test_w19_nameset_survives_growth(void) {
   wg_nameset set = {0};
   char name[32];
   bool all_added = true, all_duplicates = true;
   for (int i = 0; i < 1500; i++) {
      snprintf(name, sizeof(name), "field_%d", i);
      all_added = all_added && wg_nameset_add(&set, name) == 1;
   }
   for (int i = 0; i < 1500; i++) {
      snprintf(name, sizeof(name), "field_%d", i);
      all_duplicates = all_duplicates && wg_nameset_add(&set, name) == 0;
   }
   TestBit.is_true(all_added, "W19: 1500 distinct names are all added");
   TestBit.is_true(all_duplicates, "W19: every repeat, after several grows, is a duplicate");
   TestBit.is_equal_int(1500, (long long)set.count, "W19: the count is exact");
   TestBit.is_true(set.capacity >= 4096, "W19: the set grew past 64 several times");
   TestBit.is_equal_int(1, wg_nameset_add(&set, "brand_new"), "W19: a new name is still new");
   wg_nameset_free(&set);
}

/* ---------------------------------------------------------------------- *
 * W23-W27 (BR-2611-anvl-writer-001) - the anonymous, read-only block form
 * `name [: base] [@[attributes]] { ... };`
 * ---------------------------------------------------------------------- */
static void test_w23_block_form_output(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(anvil_writer_statement_block(w, "point", NULL), "W23: statement_block");
   TestBit.is_true(anvil_writer_begin_object(w), "W23: begin_object");
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   expect_text(w,
               "#!aml\n\n"
               "point {\n"
               "   x := 1;\n"
               "};\n",
               "W23: the block form, no ':='");

   // a base (an inheritable object), attributes, both; the next statement is the usual form
   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "base", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "z", NULL);
   anvil_writer_int(w, 0);
   anvil_writer_end_object(w);
   anvil_writer_statement_block(w, "d", "base");
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_statement_block(w, "e", NULL);
   anvil_writer_attribute(w, "a", "1");
   anvil_writer_attribute(w, "b", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "y", NULL);
   anvil_writer_string(w, "s", 1);
   anvil_writer_end_object(w);
   anvil_writer_statement_block(w, "f", "base");
   anvil_writer_attribute_string(w, "k", "v w", 3);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "q", NULL);
   anvil_writer_bool(w, true);
   anvil_writer_end_object(w);
   anvil_writer_statement(w, "g", "base");
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "w", NULL);
   anvil_writer_null(w);
   anvil_writer_end_object(w);
   expect_text(w,
               "#!aml\n\n"
               "base := {\n"
               "   z := 0;\n"
               "};\n"
               "d : base {\n"
               "   x := 1;\n"
               "};\n"
               "e @[a=1, b] {\n"
               "   y := \"s\";\n"
               "};\n"
               "f : base @[k=\"v w\"] {\n"
               "   q := true;\n"
               "};\n"
               "g : base := {\n"
               "   w := null;\n"
               "};\n",
               "W23: base, attributes, both, and the usual form beside them");

   // inside an object, and a block inside a block
   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "outer", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement_block(w, "inner", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement_block(w, "deep", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_end_object(w);
   anvil_writer_statement(w, "after", NULL);
   anvil_writer_int(w, 2);
   anvil_writer_end_object(w);
   expect_text(w,
               "#!aml\n\n"
               "outer := {\n"
               "   inner {\n"
               "      deep {\n"
               "         x := 1;\n"
               "      };\n"
               "   };\n"
               "   after := 2;\n"
               "};\n",
               "W23: block forms nested in an object and in each other");

   // an object that is an array element is not a statement: unchanged
   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement_block(w, "list", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "k", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_end_array(w);
   anvil_writer_end_object(w);
   expect_text(w,
               "#!aml\n\n"
               "list {\n"
               "   a := [\n"
               "      {\n"
               "         k := 1;\n"
               "      }\n"
               "   ];\n"
               "};\n",
               "W23: an array of objects inside a block");
}

static bool block_then_null(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_null(w); }
static bool block_then_bool(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_bool(w, true); }
static bool block_then_numeric(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_numeric(w, "1.5"); }
static bool block_then_int(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_int(w, 1); }
static bool block_then_double(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_double(w, 1.5); }
static bool block_then_string(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_string(w, "s", 1); }
static bool block_then_bare(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_bare(w, "word"); }
static bool block_then_blob(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_blob(w, "t", "x", 1); }
static bool block_then_varref(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_varref(w, "n"); }
static bool block_then_array(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_begin_array(w); }
static bool block_then_tuple(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_begin_tuple(w); }
static bool block_with_base_then_int(anvil_writer w) {
   return anvil_writer_statement(w, "base", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "z", NULL) &&
          anvil_writer_int(w, 0) && anvil_writer_end_object(w) && anvil_writer_statement_block(w, "b", "base") &&
          anvil_writer_int(w, 1);
}
static bool block_empty_object(anvil_writer w) {
   return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_begin_object(w) && anvil_writer_end_object(w);
}
static bool block_unfinished(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_finish(w); }
static bool block_twice(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL) && anvil_writer_statement_block(w, "c", NULL); }
static bool block_in_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) && anvil_writer_statement_block(w, "b", NULL);
}
static bool block_bad_name(anvil_writer w) { return anvil_writer_statement_block(w, "1x", NULL); }
static bool block_reserved_name(anvil_writer w) { return anvil_writer_statement_block(w, "null", NULL); }
static bool block_bad_base(anvil_writer w) { return anvil_writer_statement_block(w, "b", "1x"); }
static bool block_null_name(anvil_writer w) { return anvil_writer_statement_block(w, NULL, NULL); }
static bool block_after_finish(anvil_writer w) { return anvil_writer_finish(w) && anvil_writer_statement_block(w, "b", NULL); }
static bool block_in_amp(anvil_writer w) { return anvil_writer_statement_block(w, "b", NULL); }
static bool block_in_amp_with_base(anvil_writer w) { return anvil_writer_statement_block(w, "b", "c"); }

static void test_w24_block_form_value_and_dialect_rules(void) {
   const anvil_writer_err_code need = ANVIL_WRITER_ERR_BLOCK_REQUIRES_OBJECT;
   expect_error(ANVIL_WRITER_AML, block_then_null, need, "W24: a null value");
   expect_error(ANVIL_WRITER_AML, block_then_bool, need, "W24: a bool value");
   expect_error(ANVIL_WRITER_AML, block_then_numeric, need, "W24: a numeric value");
   expect_error(ANVIL_WRITER_AML, block_then_int, need, "W24: an int value");
   expect_error(ANVIL_WRITER_AML, block_then_double, need, "W24: a double value");
   expect_error(ANVIL_WRITER_AML, block_then_string, need, "W24: a string value");
   expect_error(ANVIL_WRITER_AML, block_then_bare, need, "W24: a bare value");
   expect_error(ANVIL_WRITER_AML, block_then_blob, need, "W24: a blob value");
   expect_error(ANVIL_WRITER_AML, block_then_varref, need, "W24: a varref value");
   expect_error(ANVIL_WRITER_AML, block_then_array, need, "W24: an array value");
   expect_error(ANVIL_WRITER_AML, block_then_tuple, need, "W24: a tuple value");
   expect_error(ANVIL_WRITER_AML, block_with_base_then_int, need, "W24: a scalar value on a block with a base");
   expect_error(ANVIL_WRITER_AML, block_empty_object, ANVIL_WRITER_ERR_EMPTY_COLLECTION, "W24: an empty object");
   expect_error(ANVIL_WRITER_AML, block_unfinished, ANVIL_WRITER_ERR_UNFINISHED, "W24: finish before the value");
   expect_error(ANVIL_WRITER_AML, block_twice, ANVIL_WRITER_ERR_STATE, "W24: a second statement before the value");
   expect_error(ANVIL_WRITER_AML, block_in_array, ANVIL_WRITER_ERR_STATE, "W24: not legal inside an array");
   expect_error(ANVIL_WRITER_AML, block_bad_name, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W24: an invalid name");
   expect_error(ANVIL_WRITER_AML, block_reserved_name, ANVIL_WRITER_ERR_RESERVED_WORD, "W24: a reserved name");
   expect_error(ANVIL_WRITER_AML, block_bad_base, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W24: an invalid base");
   expect_error(ANVIL_WRITER_AML, block_null_name, ANVIL_WRITER_ERR_INVALID_ARGUMENT, "W24: a NULL name");
   expect_error(ANVIL_WRITER_AML, block_after_finish, ANVIL_WRITER_ERR_STATE, "W24: after finish");
   expect_error(ANVIL_WRITER_AMP, block_in_amp, ANVIL_WRITER_ERR_DIALECT, "W24: AMP forbids the block form");
   expect_error(ANVIL_WRITER_AMP, block_in_amp_with_base, ANVIL_WRITER_ERR_DIALECT, "W24: AMP, with a base");
   TestBit.is_false(anvil_writer_statement_block(NULL, "b", NULL), "W24: a NULL writer");
}

static bool base_is_block(anvil_writer w) {
   return anvil_writer_statement_block(w, "blk", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "f", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_end_object(w) && anvil_writer_statement(w, "d", "blk");
}
static bool block_base_is_block(anvil_writer w) {
   return anvil_writer_statement_block(w, "blk", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "f", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_end_object(w) && anvil_writer_statement_block(w, "d", "blk");
}
static bool nested_base_is_block(anvil_writer w) {
   return anvil_writer_statement_block(w, "blk", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "f", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_end_object(w) && anvil_writer_statement(w, "o", NULL) &&
          anvil_writer_begin_object(w) && anvil_writer_statement(w, "d", "blk");
}
static bool nested_block_base_is_block(anvil_writer w) {
   return anvil_writer_statement_block(w, "blk", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "f", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_end_object(w) && anvil_writer_statement(w, "o", NULL) &&
          anvil_writer_begin_object(w) && anvil_writer_statement_block(w, "d", "blk");
}

static void test_w25_a_block_form_statement_cannot_be_a_base(void) {
   const anvil_writer_err_code code = ANVIL_WRITER_ERR_BASE_IS_BLOCK_FORM;
   expect_error(ANVIL_WRITER_AML, base_is_block, code, "W25: statement with a block-form base");
   expect_error(ANVIL_WRITER_AML, block_base_is_block, code, "W25: block-form statement with a block-form base");
   // a base inside an object is refused as a nested base before its target is looked at (4022)
   expect_error(ANVIL_WRITER_AML, nested_base_is_block, ANVIL_WRITER_ERR_NESTED_BASE, "W25: a nested statement's base is a top-level block");
   expect_error(ANVIL_WRITER_AML, nested_block_base_is_block, ANVIL_WRITER_ERR_NESTED_BASE, "W25: a nested block's base is a top-level block");

   // an ordinary object is a fine base, also for a block; a block declared later is not seen by a streaming writer
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "d", "later");
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_statement_block(w, "later", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "y", NULL);
   anvil_writer_int(w, 2);
   anvil_writer_end_object(w);
   TestBit.is_equal_int(ANVIL_WRITER_OK, anvil_writer_get_error(w), "W25: a forward base is not the writer's to see");
   anvil_writer_dispose(w);

   // a block nested in an object is not a top-level name, so it is not a base candidate here either
   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "o", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement_block(w, "inner", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "x", NULL);
   anvil_writer_int(w, 1);
   anvil_writer_end_object(w);
   anvil_writer_end_object(w);
   anvil_writer_statement(w, "d", "inner");
   TestBit.is_equal_int(ANVIL_WRITER_OK, anvil_writer_get_error(w), "W25: only top-level block names are refused");
   anvil_writer_dispose(w);
}

static bool block_dup_top(anvil_writer w) {
   return anvil_writer_statement_block(w, "a", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "x", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_end_object(w) && anvil_writer_statement(w, "a", NULL);
}
static bool dup_then_block_top(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_int(w, 1) && anvil_writer_statement_block(w, "a", NULL);
}
static bool block_dup_field(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "a", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_statement_block(w, "a", NULL);
}
static bool block_attribute_dup_key(anvil_writer w) {
   return anvil_writer_statement_block(w, "a", NULL) && anvil_writer_attribute(w, "k", "1") && anvil_writer_attribute(w, "k", "2");
}
static bool block_attribute_after_value(anvil_writer w) {
   return anvil_writer_statement_block(w, "a", NULL) && anvil_writer_begin_object(w) && anvil_writer_attribute(w, "k", "1");
}

static void test_w26_block_form_names_and_attributes(void) {
   expect_error(ANVIL_WRITER_AML, block_dup_top, ANVIL_WRITER_ERR_DUPLICATE_NAME, "W26: a block name is a top-level name");
   expect_error(ANVIL_WRITER_AML, dup_then_block_top, ANVIL_WRITER_ERR_DUPLICATE_NAME, "W26: a block repeating a name");
   expect_error(ANVIL_WRITER_AML, block_dup_field, ANVIL_WRITER_ERR_DUPLICATE_FIELD, "W26: a block repeating a field");
   expect_error(ANVIL_WRITER_AML, block_attribute_dup_key, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY, "W26: an attribute key twice");
   expect_error(ANVIL_WRITER_AML, block_attribute_after_value, ANVIL_WRITER_ERR_STATE, "W26: an attribute after the value starts");
}

static void test_w27_block_form_error_messages(void) {
   const char *a = anvil_writer_error_message(ANVIL_WRITER_ERR_BLOCK_REQUIRES_OBJECT);
   const char *b = anvil_writer_error_message(ANVIL_WRITER_ERR_BASE_IS_BLOCK_FORM);
   TestBit.is_true(a && strcmp(a, "unknown error") != 0 && strstr(a, "object") != NULL, "W27: BLOCK_REQUIRES_OBJECT says object");
   TestBit.is_true(b && strcmp(b, "unknown error") != 0 && strstr(b, "block") != NULL, "W27: BASE_IS_BLOCK_FORM says block");
   TestBit.is_true(a && b && strcmp(a, b) != 0, "W27: the two messages differ");
   TestBit.is_equal_int(21, ANVIL_WRITER_ERR_BLOCK_REQUIRES_OBJECT, "W27: the new codes follow MISSING_BASE");
   TestBit.is_equal_int(22, ANVIL_WRITER_ERR_BASE_IS_BLOCK_FORM, "W27: and are numbered in order");
}

/* ---------------------------------------------------------------------- *
 * W28 (BR-2611-anvl-resolver-001) - only a top-level statement has a base
 * ---------------------------------------------------------------------- */
static bool top_object_a(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "q", NULL) &&
          anvil_writer_int(w, 1) && anvil_writer_end_object(w);
}
static bool nested_base_existing(anvil_writer w) {
   return top_object_a(w) && anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "d", "a");
}
static bool nested_block_base_existing(anvil_writer w) {
   return top_object_a(w) && anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement_block(w, "d", "a");
}
static bool nested_base_missing(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "d", "nothere");
}
static bool nested_base_own_enclosing(anvil_writer w) {
   return anvil_writer_statement(w, "s1", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement_block(w, "f3", "s1");
}
static bool nested_base_depth3(anvil_writer w) {
   return top_object_a(w) && anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) &&
          anvil_writer_statement(w, "p", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "d", "a");
}
static bool nested_base_in_array_object(anvil_writer w) {
   return top_object_a(w) && anvil_writer_statement(w, "x", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_begin_object(w) && anvil_writer_statement(w, "d", "a");
}
static bool nested_base_amp(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "d", "a");
}
static bool nested_base_bad_name(anvil_writer w) {
   return anvil_writer_statement(w, "o", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "d", "1bad");
}

static void test_w28_nested_base(void) {
   const anvil_writer_err_code code = ANVIL_WRITER_ERR_NESTED_BASE;
   expect_error(ANVIL_WRITER_AML, nested_base_existing, code, "W28: a nested base naming a top-level object");
   expect_error(ANVIL_WRITER_AML, nested_block_base_existing, code, "W28: a nested block-form base naming a top-level object");
   expect_error(ANVIL_WRITER_AML, nested_base_missing, code, "W28: a nested base naming nothing");
   expect_error(ANVIL_WRITER_AML, nested_base_own_enclosing, code, "W28: a nested block based on its enclosing statement");
   expect_error(ANVIL_WRITER_AML, nested_base_depth3, code, "W28: depth 3");
   expect_error(ANVIL_WRITER_AML, nested_base_in_array_object, code, "W28: an object inside an array");
   expect_error(ANVIL_WRITER_AMP, nested_base_amp, ANVIL_WRITER_ERR_DIALECT, "W28: AMP has no bases at all, DIALECT first");
   expect_error(ANVIL_WRITER_AML, nested_base_bad_name, ANVIL_WRITER_ERR_INVALID_IDENTIFIER, "W28: an invalid base name is reported first");

   // the top level still takes a base, in both forms, and a nested statement without one is fine
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(top_object_a(w), "W28: a top-level object");
   TestBit.is_true(anvil_writer_statement(w, "b", "a") && anvil_writer_begin_object(w) && anvil_writer_statement(w, "r", NULL) &&
                      anvil_writer_begin_object(w) && anvil_writer_statement(w, "s", NULL) && anvil_writer_int(w, 2) &&
                      anvil_writer_end_object(w) && anvil_writer_end_object(w),
                   "W28: a top-level base with a nested object without one");
   TestBit.is_true(anvil_writer_statement_block(w, "c", "a") && anvil_writer_begin_object(w) && anvil_writer_statement(w, "t", NULL) &&
                      anvil_writer_int(w, 3) && anvil_writer_end_object(w),
                   "W28: a top-level block-form base");
   TestBit.is_true(anvil_writer_finish(w), "W28: finishes");
   anvil_writer_dispose(w);

   const char *m = anvil_writer_error_message(ANVIL_WRITER_ERR_NESTED_BASE);
   TestBit.is_true(m && strcmp(m, "unknown error") != 0 && strstr(m, "top-level") != NULL, "W28: NESTED_BASE says top-level");
   TestBit.is_equal_int(23, ANVIL_WRITER_ERR_NESTED_BASE, "W28: NESTED_BASE is numbered 23, appended");
}

/* ---------------------------------------------------------------------- *
 * W29 - BR-2611-anvl-resolver-002: the streaming writer cannot see a reference cycle (it holds no document), as
 * it cannot see a base cycle; only the builder refuses it. The code exists, is appended as 24, and has a message.
 * ---------------------------------------------------------------------- */
static void test_w29_streaming_writer_does_not_see_reference_cycles(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(anvil_writer_statement(w, "s1", NULL) && anvil_writer_begin_object(w) && anvil_writer_statement(w, "a", NULL) &&
                      anvil_writer_varref(w, "s1") && anvil_writer_end_object(w),
                   "W29: s1 := { a := $s1; }; is written");
   TestBit.is_true(anvil_writer_finish(w), "W29: and finishes");
   size_t len = 0;
   const char *text = anvil_writer_data(w, &len);
   TestBit.is_true(text && strstr(text, "$s1") != NULL, "W29: the reference is in the output");
   anvil_writer_dispose(w);
}

static void test_w29_reference_cycle_code_and_message(void) {
   TestBit.is_equal_int(24, ANVIL_WRITER_ERR_REFERENCE_CYCLE, "W29: REFERENCE_CYCLE is numbered 24, appended");
   const char *m = anvil_writer_error_message(ANVIL_WRITER_ERR_REFERENCE_CYCLE);
   TestBit.is_true(m && strcmp(m, "unknown error") != 0 && strstr(m, "reference") != NULL, "W29: the message says reference");
}

static void test_w41_blob_too_large_code_and_message(void) {
   TestBit.is_equal_int(25, ANVIL_WRITER_ERR_BLOB_TOO_LARGE, "W41: BLOB_TOO_LARGE is numbered 25, appended");
   const char *m = anvil_writer_error_message(ANVIL_WRITER_ERR_BLOB_TOO_LARGE);
   TestBit.is_equal_str("a counted blob is longer than 2147483647 bytes", m ? m : "", "W41: the message");
   // a bad tag keeps the code anvil_writer_blob uses
   TestBit.is_equal_int(ANVIL_WRITER_ERR_INVALID_BLOB, ANVIL_WRITER_ERR_INVALID_BLOB, "W41: INVALID_BLOB unchanged");
}

/* ---------------------------------------------------------------------- *
 * W30 - an attribute value never starts with a comment (BR-2612-anvl-writer-001 W1)
 * ---------------------------------------------------------------------- *
 * The reader skips a comment right after "=": `k=//v` is lost or an error.
 */
static bool attr_lead_line_comment(anvil_writer w) { return anvil_writer_attribute(w, "k", "//v"); }
static bool attr_lead_block_comment(anvil_writer w) { return anvil_writer_attribute(w, "k", "/*c*/v"); }
static bool attr_lead_block_open(anvil_writer w) { return anvil_writer_attribute(w, "k", "/*v"); }
static bool attr_lead_comment_stmt(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_attribute(w, "k", "//v");
}
static bool attr_slash_inside_ok(anvil_writer w) {
   return anvil_writer_attribute(w, "a", "a//b") && anvil_writer_attribute(w, "b", "/x") &&
          anvil_writer_attribute(w, "c", "\"//v\"");
}

static void test_w30_attribute_value_leading_comment(void) {
   expect_error(ANVIL_WRITER_AML, attr_lead_line_comment, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W30: attr '//v'");
   expect_error(ANVIL_WRITER_AML, attr_lead_block_comment, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W30: attr '/*c*/v'");
   expect_error(ANVIL_WRITER_AML, attr_lead_block_open, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W30: attr '/*v'");
   expect_error(ANVIL_WRITER_AML, attr_lead_comment_stmt, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W30: statement attr '//v'");
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(attr_slash_inside_ok(w), "W30: a slash inside, a lone '/' and a quoted '//v' are accepted");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W31 - attribute strings track backslash escapes as the reader does (BR-2612-anvl-writer-001 W2)
 * ---------------------------------------------------------------------- *
 * The reader's scan: inside a string a backslash skips the next character; outside one it is ordinary.
 */
static bool attr_unclosed_by_escape(anvil_writer w) { return anvil_writer_attribute(w, "k", "\"a\\\""); }
static bool attr_escape_then_open(anvil_writer w) { return anvil_writer_attribute(w, "k", "\"a\\\"b"); }
static bool attr_escaped_quote_comma_ok(anvil_writer w) { return anvil_writer_attribute(w, "k", "\"a\\\",b\""); }
static bool attr_escaped_bracket_ok(anvil_writer w) { return anvil_writer_attribute(w, "k", "\"a\\\"]\""); }
static bool attr_escaped_backslash_closes(anvil_writer w) { return anvil_writer_attribute(w, "k", "\"a\\\\\",b"); }
static bool attr_backslash_outside_ok(anvil_writer w) { return anvil_writer_attribute(w, "k", "a\\b"); }
static bool attr_trailing_backslash_in_string(anvil_writer w) { return anvil_writer_attribute(w, "k", "\"a\\"); }
static bool attr_backslash_comma_outside(anvil_writer w) { return anvil_writer_attribute(w, "k", "a\\,b"); }
static bool attr_backslash_bracket_outside(anvil_writer w) { return anvil_writer_attribute(w, "k", "a\\]b"); }

static void test_w31_attribute_string_escapes(void) {
   expect_error(ANVIL_WRITER_AML, attr_unclosed_by_escape, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W31: \"a\\\" never closes (the escape eats the quote)");
   expect_error(ANVIL_WRITER_AML, attr_escape_then_open, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W31: \"a\\\"b never closes");
   expect_error(ANVIL_WRITER_AML, attr_escaped_backslash_closes, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W31: an escaped backslash closes the string, so the ',' is a delimiter");
   expect_error(ANVIL_WRITER_AML, attr_trailing_backslash_in_string, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W31: a backslash ending an open string");
   expect_error(ANVIL_WRITER_AML, attr_backslash_comma_outside, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W31: a backslash outside a string escapes nothing, so a\\,b ends at the ','");
   expect_error(ANVIL_WRITER_AML, attr_backslash_bracket_outside, ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE,
                "W31: a backslash outside a string escapes nothing, so a\\]b ends at the ']'");
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(attr_escaped_quote_comma_ok(w), "W31: \"a\\\",b\" is one string with a ',' inside");
   anvil_writer_dispose(w);
   w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(attr_escaped_bracket_ok(w), "W31: \"a\\\"]\" is one string with a ']' inside");
   anvil_writer_dispose(w);
   w = anvil_writer_new(ANVIL_WRITER_AML);
   TestBit.is_true(attr_backslash_outside_ok(w), "W31: a backslash outside a string is ordinary");
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * W32 - attribute_string text never ends in an odd run of backslashes (BR-2612-anvl-writer-001)
 * ---------------------------------------------------------------------- *
 * The text goes between quotes unescaped (a quote in it is refused), so a final backslash would escape
 * the closing quote and the reader (3100) never sees the string end. An even run is fine.
 */
static bool attr_string_text(anvil_writer w, const char *text, size_t len) {
   return anvil_writer_attribute_string(w, "k", text, len);
}

static void test_w32_attribute_string_trailing_backslashes(void) {
   struct { const char *text; size_t len; bool ok; const char *msg; } cases[] = {
      {"a\\", 2, false, "W32: a\\ (one trailing backslash) is refused"},
      {"\\", 1, false, "W32: a lone backslash is refused"},
      {"a\\\\\\", 4, false, "W32: a\\\\\\ (three) is refused"},
      {"a\\\\", 3, true, "W32: a\\\\ (two) is accepted"},
      {"a\\\\\\\\", 5, true, "W32: four trailing backslashes are accepted"},
      {"a\\b", 3, true, "W32: a backslash inside the text is accepted"},
      {"a\\x", 1, true, "W32: the length decides: a prefix without the backslash is accepted"},
      {"a\\x", 2, false, "W32: the length decides: a prefix ending in the backslash is refused"},
   };
   for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
      anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
      bool ok = attr_string_text(w, cases[i].text, cases[i].len);
      TestBit.is_equal_int(cases[i].ok, ok, cases[i].msg);
      if (!cases[i].ok) {
         TestBit.is_equal_int(ANVIL_WRITER_ERR_INVALID_ATTRIBUTE_VALUE, anvil_writer_get_error(w), cases[i].msg);
      }
      anvil_writer_dispose(w);
   }
}

/* ---------------------------------------------------------------------- *
 * W40 - counted blobs (FR-2612-anvl-grammar-010): an explicit call, always
 * the counted form; anvil_writer_blob is unchanged
 * ---------------------------------------------------------------------- */
VALUE_STEP(cblob_bad_tag, anvil_writer_blob_counted(w, "1x", "x", 1))
VALUE_STEP(cblob_long_tag, anvil_writer_blob_counted(w, "abcdefghijklmnopqrstuvwxyz0123456", "x", 1))
VALUE_STEP(cblob_null_data, anvil_writer_blob_counted(w, "t", NULL, 3))
#if SIZE_MAX > 2147483647u
// The data pointer is never read: the length is refused first.
VALUE_STEP(cblob_too_long, anvil_writer_blob_counted(w, "t", "x", (size_t)2147483648u))
VALUE_STEP(cblob_way_too_long, anvil_writer_blob_counted(w, NULL, "x", (size_t)0xFFFFFFFFFFFFull))
#endif
static bool cblob_in_attribute(anvil_writer w) { return anvil_writer_blob_counted(w, "t", "x", 1); }
static bool cblob_amp_array(anvil_writer w) {
   return anvil_writer_statement(w, "a", NULL) && anvil_writer_begin_array(w) &&
          anvil_writer_blob_counted(w, "t", "`", 1) && anvil_writer_blob_counted(w, NULL, "", 0) &&
          anvil_writer_end_array(w);
}

static void test_w40_counted_blob(void) {
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_blob_counted(w, "png", "a`b", 3);
   anvil_writer_statement(w, "b", NULL);
   anvil_writer_blob_counted(w, NULL, "a`b", 3);
   anvil_writer_statement(w, "c", NULL);
   anvil_writer_blob_counted(w, "t", "", 0);
   anvil_writer_statement(w, "d", NULL);
   anvil_writer_blob_counted(w, "", "", 0);
   anvil_writer_statement(w, "e", NULL);
   anvil_writer_blob_counted(w, "t", "plain", 5);
   anvil_writer_statement(w, "f", NULL);
   anvil_writer_blob_counted(w, "bin", "a\tb\n\r", 5);
   anvil_writer_statement(w, "g", NULL);
   anvil_writer_blob(w, "t", "plain", 5);
   expect_text(w,
               "#!aml\n\n"
               "a := @png#3`a`b`;\n"
               "b := @#3`a`b`;\n"
               "c := @t#0``;\n"
               "d := @#0``;\n"
               "e := @t#5`plain`;\n"
               "f := @bin#5`a\tb\n\r`;\n"
               "g := @t`plain`;\n",
               "W40: counted blobs, canonical text");
   TestBit.is_true(anvil_writer_blob_counted(NULL, "t", "x", 1) == false, "W40: NULL writer fails");
   expect_error(ANVIL_WRITER_AML, cblob_bad_tag, ANVIL_WRITER_ERR_INVALID_BLOB, "W40: bad tag");
   expect_error(ANVIL_WRITER_AML, cblob_long_tag, ANVIL_WRITER_ERR_INVALID_BLOB, "W40: 33-char tag");
   expect_error(ANVIL_WRITER_AML, cblob_null_data, ANVIL_WRITER_ERR_INVALID_ARGUMENT, "W40: NULL data with a length");
#if SIZE_MAX > 2147483647u
   expect_error(ANVIL_WRITER_AML, cblob_too_long, ANVIL_WRITER_ERR_BLOB_TOO_LARGE, "W40: length 2147483648");
   expect_error(ANVIL_WRITER_AML, cblob_way_too_long, ANVIL_WRITER_ERR_BLOB_TOO_LARGE, "W40: length 2^48");
#endif
   expect_error(ANVIL_WRITER_AML, cblob_in_attribute, ANVIL_WRITER_ERR_STATE, "W40: a blob before any statement");
   // valid in AMP
   w = anvil_writer_new(ANVIL_WRITER_AMP);
   TestBit.is_true(cblob_amp_array(w), "W40: AMP array of counted blobs");
   expect_text(w, "#!amp\n\na := [@t#1```, @#0``];\n", "W40: AMP text");
   // anvil_writer_blob still refuses a backtick, and says so
   w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "a", NULL);
   TestBit.is_false(anvil_writer_blob(w, "t", "a`b", 3), "W40: the plain blob call still refuses a backtick");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_INVALID_BLOB, anvil_writer_get_error(w), "W40: with INVALID_BLOB");
   anvil_writer_dispose(w);
   // the vtable carries the new call
   TestBit.is_true(Writer.blob_counted == anvil_writer_blob_counted, "W40: Writer.blob_counted is anvil_writer_blob_counted");
}

int main(void) {
   TestBit.run_ex("W01_lifecycle", NULL, test_w01_lifecycle, th);
   TestBit.run_ex("W02_scalars", NULL, test_w02_scalars, th);
   TestBit.run_ex("W03_int_and_double", NULL, test_w03_int_and_double, th);
   TestBit.run_ex("W04_header", NULL, test_w04_header, th);
   TestBit.run_ex("W04b_include_after_attribute", NULL, test_w04b_include_after_attribute, th);
   TestBit.run_ex("W05_statement_attributes_and_base", NULL,
                  test_w05_statement_attributes_and_base, th);
   TestBit.run_ex("W06_collections", NULL, test_w06_collections, th);
   TestBit.run_ex("W07_amp_legal", NULL, test_w07_amp_legal, th);
   TestBit.run_ex("W08_amp_forbidden", NULL, test_w08_amp_forbidden, th);
   TestBit.run_ex("W09_identifiers", NULL, test_w09_identifiers, th);
   TestBit.run_ex("W10_value_validation", NULL, test_w10_value_validation, th);
   TestBit.run_ex("W11_accepted_edges", NULL, test_w11_accepted_edges, th);
   TestBit.run_ex("W12_collection_rules", NULL, test_w12_collection_rules, th);
   TestBit.run_ex("W13_state_errors", NULL, test_w13_state_errors, th);
   TestBit.run_ex("W14_sticky_error", NULL, test_w14_sticky_error, th);
   TestBit.run_ex("W15_data_and_growth", NULL, test_w15_data_and_growth, th);
   TestBit.run_ex("W16_vtable_matches_flat", NULL, test_w16_vtable_matches_flat, th);
   TestBit.run_ex("W17_duplicate_names", NULL, test_w17_duplicate_names, th);
   TestBit.run_ex("W18_hash_is_fnv1a_64", NULL, test_w18_hash_is_fnv1a_64, th);
   TestBit.run_ex("W19_nameset_survives_growth", NULL, test_w19_nameset_survives_growth, th);
   TestBit.run_ex("W20_duplicate_fields", NULL, test_w20_duplicate_fields, th);
   TestBit.run_ex("W28_nested_base", NULL, test_w28_nested_base, th);
   TestBit.run_ex("W29_streaming_writer_does_not_see_reference_cycles", NULL, test_w29_streaming_writer_does_not_see_reference_cycles, th);
   TestBit.run_ex("W29_reference_cycle_code_and_message", NULL, test_w29_reference_cycle_code_and_message, th);
   TestBit.run_ex("W21_duplicate_attribute_keys", NULL, test_w21_duplicate_attribute_keys, th);
   TestBit.run_ex("W22_keyword_names", NULL, test_w22_keyword_names, th);
   TestBit.run_ex("W23_block_form_output", NULL, test_w23_block_form_output, th);
   TestBit.run_ex("W24_block_form_value_and_dialect_rules", NULL, test_w24_block_form_value_and_dialect_rules, th);
   TestBit.run_ex("W25_a_block_form_statement_cannot_be_a_base", NULL, test_w25_a_block_form_statement_cannot_be_a_base, th);
   TestBit.run_ex("W26_block_form_names_and_attributes", NULL, test_w26_block_form_names_and_attributes, th);
   TestBit.run_ex("W27_block_form_error_messages", NULL, test_w27_block_form_error_messages, th);
   TestBit.run_ex("W40_counted_blob", NULL, test_w40_counted_blob, th);
   TestBit.run_ex("W41_blob_too_large_code_and_message", NULL, test_w41_blob_too_large_code_and_message, th);
   TestBit.run_ex("W30_attribute_value_leading_comment", NULL, test_w30_attribute_value_leading_comment, th);
   TestBit.run_ex("W31_attribute_string_escapes", NULL, test_w31_attribute_string_escapes, th);
   TestBit.run_ex("W32_attribute_string_trailing_backslashes", NULL, test_w32_attribute_string_trailing_backslashes, th);
   return TestBit.report();
}
