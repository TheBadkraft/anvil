/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_counted_blob.c - Counted (length-prefixed) blobs                  *
 * ---------------------------------------------------------------------- *
 * File: test/unit/test_counted_blob.c                                    *
 * ---------------------------------------------------------------------- *
 * FR-2612-anvl-grammar-010. `@tag#N`<N bytes>`` and `@#N`<N bytes>``: the *
 * count comes first, so the payload may hold any byte. Every case here   *
 * goes through the public API (load, fragment, writer, builder, schema). *
 * Positions are 1-based line:column as the reader reports them.          *
 * ********************************************************************** */

#include "anvil_builder.h"
#include "anvil_flat.h"
#include "anvil_schema.h"
#include "anvil_types.h"
#include "anvil_writer.h"
#include "errors.h"
#include "internal/source_registry.h"
#include "testbit.h"
#include "types.h"
// ----------------
#include "../utilities/helpers.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void th(void) {
   (void)reset_context_spec_defaults(NULL);
}

#define LIT(s) (s), (sizeof(s) - 1)

/* ---------------------------------------------------------------------- *
 * Helpers
 * ---------------------------------------------------------------------- */

// Loads `src` and expects the one error `code` (an anvl_err_code) at line:col, category SYNTAX.
static void expect_error(const char *src, size_t len, long long code, size_t line, size_t col, const char *msg) {
   anvil_document doc = anvil_load_buffer(src, len);
   TestBit.is_not_null(doc, msg);
   if (!doc) {
      return;
   }
   TestBit.is_true(anvil_has_errors(doc), msg);
   anvil_error e = anvil_document_get_error(doc);
   TestBit.is_equal_int(code, e ? (long long)anvil_error_get_code(e) : -1, msg);
   TestBit.is_equal_int((long long)line, e ? (long long)anvil_error_get_line(e) : -1, msg);
   TestBit.is_equal_int((long long)col, e ? (long long)anvil_error_get_column(e) : -1, msg);
   if (code >= 5013 && code <= 5016) {
      TestBit.is_equal_int(ANVIL_ERR_SYNTAX, e ? (long long)anvil_error_get_category(e) : -1, msg);
   }
   anvil_dispose(doc);
}
#define EXPECT_ERR(text, code, line, col) expect_error(LIT(text), (code), (line), (col), "E: " text)

// A blob value: type BLOB, tag `tag` ("" for none), bytes equal to `data`.
static bool is_blob(anvil_value v, const char *tag, const char *data, size_t len) {
   if (!v || anvil_value_get_type(v) != ANVIL_VALUE_BLOB) {
      return false;
   }
   char t[64] = {0};
   size_t tl = anvil_value_get_blob_tag(v, t, sizeof t);
   if (tl != strlen(tag) || strcmp(t, tag) != 0) {
      return false;
   }
   size_t n = anvil_value_get_bytes(v, NULL, 0);
   if (n != len) {
      return false;
   }
   char *buf = malloc(len + 1);
   anvil_value_get_bytes(v, buf, len + 1);
   bool same = len == 0 || memcmp(buf, data, len) == 0;
   free(buf);
   return same;
}

// Loads `src`, expects no errors, returns the document (caller disposes).
static anvil_document load_ok(const char *src, size_t len, const char *msg) {
   anvil_document doc = anvil_load_buffer(src, len);
   TestBit.is_not_null(doc, msg);
   bool ok = doc && !anvil_has_errors(doc);
   if (doc && !ok) {
      char m[200] = {0};
      anvil_error_get_message(anvil_document_get_error(doc), m, sizeof m);
      fprintf(stderr, "[%s] unexpected error %d at %zu:%zu: %s\n", msg,
              (int)anvil_error_get_code(anvil_document_get_error(doc)),
              anvil_error_get_line(anvil_document_get_error(doc)),
              anvil_error_get_column(anvil_document_get_error(doc)), m);
   }
   TestBit.is_true(ok, msg);
   return doc;
}

static anvil_value stmt_value(anvil_document doc, const char *name) {
   anvil_statement s = doc ? anvil_document_find_statement(doc, name) : NULL;
   return s ? anvil_statement_get_value(s) : NULL;
}

/* ---------------------------------------------------------------------- *
 * CB01 - the plain-form errors do not move
 * ---------------------------------------------------------------------- */
static void test_cb01_additivity_of_plain_forms(void) {
   EXPECT_ERR("x:=@png`a;", 5003, 1, 11);
   EXPECT_ERR("x:=@png a`;", 5005, 1, 8);
   EXPECT_ERR("x:=@ #5`abcde`;", 4019, 1, 5);
   EXPECT_ERR("x:=#5;", 2003, 1, 4);
   // an attribute value still refuses a blob (2006) and still takes '#5' as raw text
   EXPECT_ERR("@[k=@png#5`abcde`] x:=1;", 2006, 1, 5);
   EXPECT_ERR("@[k=@#5`abcde`] x:=1;", 2006, 1, 5);
   anvil_document doc = load_ok(LIT("@[k=#5] x:=1;"), "CB01: '@[k=#5]' is still accepted");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * CB02 - every error code, at its exact position
 * ---------------------------------------------------------------------- */
static void test_cb02_invalid_count_5013(void) {
   EXPECT_ERR("x:=@png#;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#`abc`;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#x`abc`;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#-1`a`;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#+1`a`;", 5013, 1, 9);
   EXPECT_ERR("x:=@png# 1`a`;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#", 5013, 1, 9);
   EXPECT_ERR("x:=@png#05`abcde`;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#00``;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#01`a`;", 5013, 1, 9);
   EXPECT_ERR("x:=@#;", 5013, 1, 6);
   EXPECT_ERR("x:=@#07`abcdefg`;", 5013, 1, 6);
   EXPECT_ERR("x:=[@png#];", 5013, 1, 10);
}

static void test_cb03_count_too_large_5014(void) {
   EXPECT_ERR("x:=@png#2147483648`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#2147483649`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#3000000000`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#4294967295`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#4294967296`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#10000000000`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#99999999999999999999999999`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#18446744073709551616`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#2147483648", 5014, 1, 9);
   EXPECT_ERR("x:=@#2147483648`a`;", 5014, 1, 6);
}

static void test_cb04_no_backtick_after_digits_5005(void) {
   EXPECT_ERR("x:=@png#5abcde;", 5005, 1, 10);
   EXPECT_ERR("x:=@png#5", 5005, 1, 10);
   EXPECT_ERR("x:=@png#5 `abcde`;", 5005, 1, 10);
   EXPECT_ERR("x:=@png#5;", 5005, 1, 10);
   EXPECT_ERR("x:=@png#0;", 5005, 1, 10);
   EXPECT_ERR("x:=@png#12\n`a`;", 5005, 1, 11);
   EXPECT_ERR("x:=@#5abc;", 5005, 1, 7);
   EXPECT_ERR("x:=@png #5`abcde`;", 5005, 1, 8);
}

static void test_cb05_count_past_end_5015(void) {
   // the payload AND its closing backtick must fit; a pure length check at the opening backtick
   EXPECT_ERR("x:=@png#5`ab`;", 5015, 1, 10);
   EXPECT_ERR("x:=@png#3`abc", 5015, 1, 10);    // exactly N bytes, then EOF
   EXPECT_ERR("x:=@png#1`", 5015, 1, 10);
   EXPECT_ERR("x:=@png#0`", 5015, 1, 10);        // no closing backtick at all
   EXPECT_ERR("x:=@png#9`ab\ncd", 5015, 1, 10);
   EXPECT_ERR("x:=@#3`abc", 5015, 1, 7);
   EXPECT_ERR("y:=1;\nx:=@png#3`abc", 5015, 2, 10);
   EXPECT_ERR("x:=@png#2147483647`a`;", 5015, 1, 19); // the largest count, a short input
}

static void test_cb06_count_mismatch_5016(void) {
   EXPECT_ERR("x:=@png#2`abc`;", 5016, 1, 13);
   EXPECT_ERR("x:=@png#1`abc`;", 5016, 1, 12);
   EXPECT_ERR("x:=@png#0`a`;", 5016, 1, 11);
   EXPECT_ERR("x:=@#2`abc`;", 5016, 1, 10);
   EXPECT_ERR("x:=@png#2`\n\nab`;", 5016, 3, 1);   // LFs in the payload advance the line
   EXPECT_ERR("x:=@png#2`a\nb`;", 5016, 2, 1);
   EXPECT_ERR("x:=@png#2`ab;`", 5016, 1, 13);
   EXPECT_ERR("x:=@png#2`ab ", 5016, 1, 13);
}

/* ---------------------------------------------------------------------- *
 * CB07 - valid payloads
 * ---------------------------------------------------------------------- */
static void test_cb07_valid_payloads(void) {
   anvil_document doc = load_ok(LIT("x := @png#5`ab`cd`;\ny := 1;\n"), "CB07: backtick inside");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "png", "ab`cd", 5), "CB07: payload ab`cd, tag png");
   TestBit.is_equal_int(ANVIL_VALUE_NUMERIC, (long long)anvil_value_get_type(stmt_value(doc, "y")),
                        "CB07: the next statement is read");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @#3`a`b`;"), "CB07: untagged");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "", "a`b", 3), "CB07: untagged payload a`b");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @png#0``;\ny := @#0``;"), "CB07: #0");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "png", "", 0), "CB07: @png#0 is an empty tagged blob");
   TestBit.is_true(is_blob(stmt_value(doc, "y"), "", "", 0), "CB07: @#0 is an empty untagged blob");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @bin#6`a\0b`\0c`;"), "CB07: NUL");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "bin", "a\0b`\0c", 6), "CB07: NUL and backtick bytes");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @t#5`a\nb\r\n`;"), "CB07: LF and CRLF");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "t", "a\nb\r\n", 5), "CB07: LF and CRLF kept");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @t#1```;"), "CB07: the payload is one backtick");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "t", "`", 1), "CB07: a lone backtick");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @t#3`@#1`;"), "CB07: an at sign and hash inside");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "t", "@#1", 3), "CB07: @#1 inside is just bytes");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @t#2`;;`;"), "CB07: statement end inside");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "t", ";;", 2), "CB07: ;; inside");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @t#4`\xff\xfe\x80\x01`;"), "CB07: high bytes");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "t", "\xff\xfe\x80\x01", 4), "CB07: non-UTF-8 bytes");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := @t#10`0123456789`;"), "CB07: two-digit count");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "t", "0123456789", 10), "CB07: count 10");
   anvil_dispose(doc);

   doc = load_ok(LIT("x:=@a_1#2`ab`;"), "CB07: minified, tag with digit and underscore");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "a_1", "ab", 2), "CB07: a_1 tag");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * CB08 - valid wherever a blob is valid
 * ---------------------------------------------------------------------- */
static void test_cb08_contexts(void) {
   anvil_document doc = load_ok(LIT("x := [@png#2`a``, @#1`b`, @t#0``];"), "CB08: array");
   anvil_value a = stmt_value(doc, "x");
   TestBit.is_equal_int(3, (long long)anvil_value_get_count(a), "CB08: array has 3 elements");
   TestBit.is_true(is_blob(anvil_value_get_element(a, 0), "png", "a`", 2), "CB08: array[0]");
   TestBit.is_true(is_blob(anvil_value_get_element(a, 1), "", "b", 1), "CB08: array[1]");
   TestBit.is_true(is_blob(anvil_value_get_element(a, 2), "t", "", 0), "CB08: array[2]");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := (@png#2`,)`, 7);"), "CB08: tuple");
   a = stmt_value(doc, "x");
   TestBit.is_true(is_blob(anvil_value_get_element(a, 0), "png", ",)", 2), "CB08: tuple[0] holds ,)");
   TestBit.is_equal_int(2, (long long)anvil_value_get_count(a), "CB08: tuple has 2 elements");
   anvil_dispose(doc);

   doc = load_ok(LIT("x := { a := @png#2`};`; b := @#1`}`; };"), "CB08: object fields");
   a = stmt_value(doc, "x");
   TestBit.is_true(is_blob(anvil_value_find_statement(a, "a") ? anvil_statement_get_value(anvil_value_find_statement(a, "a")) : NULL,
                           "png", "};", 2),
                   "CB08: object field a");
   TestBit.is_true(is_blob(anvil_value_find_statement(a, "b") ? anvil_statement_get_value(anvil_value_find_statement(a, "b")) : NULL,
                           "", "}", 1),
                   "CB08: object field b");
   anvil_dispose(doc);

   doc = load_ok(LIT("x { a := @png#2`]``; };"), "CB08: block-form statement field");
   a = stmt_value(doc, "x");
   TestBit.is_true(is_blob(anvil_value_find_statement(a, "a") ? anvil_statement_get_value(anvil_value_find_statement(a, "a")) : NULL,
                           "png", "]`", 2),
                   "CB08: block-form field");
   anvil_dispose(doc);

   doc = load_ok(LIT("#!amp\nx := @png#5`ab`cd`;\ny := [@#1`z`, @t#2`a``];\n"), "CB08: AMP");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "png", "ab`cd", 5), "CB08: AMP statement value");
   a = stmt_value(doc, "y");
   TestBit.is_true(is_blob(anvil_value_get_element(a, 1), "t", "a`", 2), "CB08: AMP array element");
   anvil_dispose(doc);

   doc = load_ok(LIT("#!aml\nx := @png#3`a\nb`;"), "CB08: AML shebang");
   TestBit.is_true(is_blob(stmt_value(doc, "x"), "png", "a\nb", 3), "CB08: with a shebang");
   anvil_dispose(doc);

   // value fragments
   anvil_document frag = anvil_parse_value_fragment(LIT("@png#5`ab`cd`"));
   TestBit.is_true(frag && !anvil_has_errors(frag), "CB08: fragment parses");
   TestBit.is_true(is_blob(frag ? anvil_document_get_fragment_value(frag) : NULL, "png", "ab`cd", 5), "CB08: fragment blob");
   anvil_dispose(frag);
   frag = anvil_parse_value_fragment(LIT("@#0``"));
   TestBit.is_true(is_blob(frag ? anvil_document_get_fragment_value(frag) : NULL, "", "", 0), "CB08: fragment @#0");
   anvil_dispose(frag);
   frag = anvil_parse_value_fragment(LIT("[@#2`a``, (@t#1`]`, 1)]"));
   TestBit.is_true(frag && !anvil_has_errors(frag), "CB08: nested fragment parses");
   a = frag ? anvil_document_get_fragment_value(frag) : NULL;
   TestBit.is_true(is_blob(anvil_value_get_element(a, 0), "", "a`", 2), "CB08: fragment array element");
   anvil_value inner = anvil_value_get_element(a, 1);
   TestBit.is_true(is_blob(anvil_value_get_element(inner, 0), "t", "]", 1), "CB08: fragment tuple element");
   anvil_dispose(frag);
   frag = anvil_parse_value_fragment(LIT("{k := @png#2`a``;}"));
   TestBit.is_true(frag && !anvil_has_errors(frag), "CB08: object fragment parses");
   anvil_dispose(frag);
}

/* ---------------------------------------------------------------------- *
 * CB09 - fragment errors (same codes, positions inside the fragment)
 * ---------------------------------------------------------------------- */
static void expect_frag_error(const char *src, size_t len, long long code, size_t line, size_t col, const char *msg) {
   anvil_document f = anvil_parse_value_fragment(src, len);
   TestBit.is_true(f && anvil_has_errors(f), msg);
   anvil_error e = f ? anvil_document_get_error(f) : NULL;
   TestBit.is_equal_int(code, e ? (long long)anvil_error_get_code(e) : -1, msg);
   TestBit.is_equal_int((long long)line, e ? (long long)anvil_error_get_line(e) : -1, msg);
   TestBit.is_equal_int((long long)col, e ? (long long)anvil_error_get_column(e) : -1, msg);
   anvil_dispose(f);
}
static void test_cb09_fragment_errors(void) {
   expect_frag_error(LIT("@png#"), 5013, 1, 6, "CB09: fragment 5013");
   expect_frag_error(LIT("@#05`abcde`"), 5013, 1, 3, "CB09: fragment leading zero");
   expect_frag_error(LIT("@png#2147483648`a`"), 5014, 1, 6, "CB09: fragment 5014");
   expect_frag_error(LIT("@png#5"), 5005, 1, 7, "CB09: fragment 5005 at EOF");
   expect_frag_error(LIT("@png#5`ab`"), 5015, 1, 7, "CB09: fragment 5015");
   expect_frag_error(LIT("@png#2`abc`"), 5016, 1, 10, "CB09: fragment 5016");
   expect_frag_error(LIT("[@png#2`abc`]"), 5016, 1, 11, "CB09: nested fragment 5016");
}

/* ---------------------------------------------------------------------- *
 * CB10 - the position after a counted blob equals the one after a plain blob
 * ---------------------------------------------------------------------- */
static void check_same_position(const char *payload, size_t n, const char *tail, const char *msg) {
   // blob + `tail` (which fails): the counted and the plain form must report the same code, line and column
   char counted[512], plain[512];
   int cl = snprintf(counted, sizeof counted, "x:=@png#%zu`", n);
   memcpy(counted + cl, payload, n);
   cl += (int)n;
   cl += snprintf(counted + cl, sizeof counted - (size_t)cl, "`%s", tail);
   int pl = snprintf(plain, sizeof plain, "x:=@png`");
   memcpy(plain + pl, payload, n);
   pl += (int)n;
   pl += snprintf(plain + pl, sizeof plain - (size_t)pl, "`%s", tail);
   anvil_document a = anvil_load_buffer(counted, (size_t)cl);
   anvil_document b = anvil_load_buffer(plain, (size_t)pl);
   TestBit.is_true(a && b && anvil_has_errors(a) && anvil_has_errors(b), msg);
   if (a && b && anvil_has_errors(a) && anvil_has_errors(b)) {
      anvil_error ea = anvil_document_get_error(a), eb = anvil_document_get_error(b);
      TestBit.is_equal_int((long long)anvil_error_get_code(eb), (long long)anvil_error_get_code(ea), msg);
      TestBit.is_equal_int((long long)anvil_error_get_line(eb), (long long)anvil_error_get_line(ea), msg);
      // The counted text is longer by "#N" on the blob's own line, so a position on that line (no LF inside the
      // payload yet) moves right by that much; after an LF in the payload the columns are equal.
      size_t lfs = 0;
      for (size_t i = 0; i < n; i++) {
         lfs += payload[i] == '\n';
      }
      for (const char *t = tail; *t; t++) {
         lfs += *t == '\n';
      }
      TestBit.is_equal_int((long long)(1 + lfs), (long long)anvil_error_get_line(ea), msg);
      size_t on_blob_line = 0; // true when the error is still on the line the blob's `#N` is on
      {
         bool lf_before_error = false;
         for (size_t i = 0; i < n; i++) {
            lf_before_error = lf_before_error || payload[i] == '\n';
         }
         lf_before_error = lf_before_error || strchr(tail, '\n') != NULL;
         on_blob_line = lf_before_error ? 0 : 1;
      }
      size_t extra = 0;
      if (on_blob_line) {
         extra = 1 + (n >= 10000 ? 5 : n >= 1000 ? 4 : n >= 100 ? 3 : n >= 10 ? 2 : 1);
      }
      TestBit.is_equal_int((long long)(anvil_error_get_column(eb) + extra), (long long)anvil_error_get_column(ea), msg);
   }
   anvil_dispose(a);
   anvil_dispose(b);
}
static void test_cb10_positions_after_a_blob(void) {
   check_same_position("abc", 3, ";\ny:=;", "CB10: no LF in the payload");
   check_same_position("a\nb", 3, ";\ny:=;", "CB10: one LF");
   check_same_position("\n", 1, ";\ny:=;", "CB10: only an LF");
   check_same_position("ab\r\ncd", 6, ";\ny:=;", "CB10: CRLF is one LF");
   check_same_position("a\n\n\nb", 5, ";\ny:=;", "CB10: several LFs");
   check_same_position("a\n", 2, ";\ny:=;", "CB10: payload ending in an LF");
   // on the same line as the blob's end: the column counts the bytes after the last LF
   check_same_position("ab\ncd", 5, ";;", "CB10: error right after, same line");
   check_same_position("abcd", 4, ";;", "CB10: error right after, no LF");
   check_same_position("", 0, ";;", "CB10: error right after an empty blob");
}

/* ---------------------------------------------------------------------- *
 * CB11 - L1: same tree as a plain blob; the payload is a slice of the input
 * ---------------------------------------------------------------------- */
static void test_cb11_same_tree_as_plain(void) {
   anvil_document a = load_ok(LIT("x := @png#5`abcde`;\ny := @#2`ab`;\n"), "CB11: counted");
   anvil_document b = load_ok(LIT("x := @png`abcde`;\ny := `ab`;\n"), "CB11: plain");
   TestBit.is_true(is_blob(stmt_value(b, "x"), "png", "abcde", 5), "CB11: plain tagged");
   TestBit.is_true(is_blob(stmt_value(a, "x"), "png", "abcde", 5), "CB11: counted tagged equals plain");
   TestBit.is_true(is_blob(stmt_value(a, "y"), "", "ab", 2), "CB11: counted untagged equals plain");
   anvil_dispose(a);
   anvil_dispose(b);
}

static void test_cb12_zero_copy_slice(void) {
   anvil_document a = load_ok(LIT("x := @png#5`ab`cd`;\n"), "CB12: load");
   anvl_value v = (anvl_value)stmt_value(a, "x");
   TestBit.is_not_null(v, "CB12: value");
   if (v) {
      // a slice of the document's own buffer: the backtick before and after are the neighbours in that buffer
      TestBit.is_true(v->text.start && v->text.start[-1] == '`', "CB12: the opening backtick precedes the slice");
      TestBit.is_equal_int(5, (long long)(v->text.end - v->text.start), "CB12: the slice is N bytes");
      TestBit.is_true(*v->text.end == '`', "CB12: the closing backtick follows the slice");
      TestBit.is_true(v->blob.tag.start && v->blob.tag.start[-1] == '@' && v->blob.tag.start[3] == '#',
                      "CB12: the tag is a slice too, '#' follows it");
   }
   anvil_dispose(a);
}

/* ---------------------------------------------------------------------- *
 * CB13 - size: a large payload, and the digit boundary
 * ---------------------------------------------------------------------- */
static void test_cb13_large_payload(void) {
   const size_t n = 48u * 1024u * 1024u; // 48 MiB
   const size_t head = 32;
   const char tail_bad[] = "`;\ny:=1;\nz:=;";
   const char tail_ok[] = "`;\ny:=1;\nz:=2;";
   char *buf = malloc(n + head + 64);
   TestBit.is_not_null(buf, "CB13: allocation");
   if (!buf) {
      return;
   }
   int h = snprintf(buf, head + 16, "x:=@bin#%zu`", n);
   size_t lfs = 0;
   for (size_t i = 0; i < n; i++) {
      unsigned char c = (unsigned char)((i * 131u + 7u) & 0xff);
      if (i % 4096 == 4095) {
         c = '\n';
      } else if (i % 1000 == 999) {
         c = '`';
      }
      if (c == '\n') {
         lfs++;
      }
      buf[(size_t)h + i] = (char)c;
   }
   size_t at = (size_t)h + n;
   // 1. a failing tail: the line the error is reported on counts the payload's LFs
   memcpy(buf + at, tail_bad, sizeof tail_bad - 1);
   anvil_document doc = anvil_load_buffer(buf, at + sizeof tail_bad - 1);
   TestBit.is_true(doc && anvil_has_errors(doc), "CB13: the trailing `z:=;` is an error");
   if (doc && anvil_has_errors(doc)) {
      anvil_error e = anvil_document_get_error(doc);
      TestBit.is_equal_int(ANVL_ERR_PARSER_EXPECTED_VALUE, (long long)anvil_error_get_code(e), "CB13: expected a value");
      // the payload's LFs plus the 2 LFs of the tail: z is on line lfs + 3
      TestBit.is_equal_int((long long)(lfs + 3), (long long)anvil_error_get_line(e), "CB13: the line counts the LFs in the payload");
      TestBit.is_equal_int(4, (long long)anvil_error_get_column(e), "CB13: the column of the failing `;`");
   }
   anvil_dispose(doc);
   // 2. a good tail: the payload is the 48 MiB of input bytes, and what follows is read
   memcpy(buf + at, tail_ok, sizeof tail_ok - 1);
   doc = anvil_load_buffer(buf, at + sizeof tail_ok - 1);
   TestBit.is_true(doc && !anvil_has_errors(doc), "CB13: loads");
   if (doc && !anvil_has_errors(doc)) {
      anvil_value v = stmt_value(doc, "x");
      TestBit.is_equal_int(ANVIL_VALUE_BLOB, v ? (long long)anvil_value_get_type(v) : -1, "CB13: x is a blob");
      TestBit.is_equal_int((long long)n, v ? (long long)anvil_value_get_bytes(v, NULL, 0) : -1, "CB13: x has 48 MiB");
      anvl_value iv = (anvl_value)v;
      TestBit.is_true(iv && memcmp(iv->text.start, buf + h, n) == 0, "CB13: the payload is the input bytes");
      TestBit.is_not_null(stmt_value(doc, "z"), "CB13: the statement after the blob is read");
   }
   anvil_dispose(doc);
   free(buf);
}

static void test_cb14_count_boundary(void) {
   // crafted short inputs: the largest allowed count is a 5015 (it fails early), one more is a 5014
   EXPECT_ERR("x:=@png#2147483647`a`;", 5015, 1, 19);
   EXPECT_ERR("x:=@png#2147483648`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#02147483647`a`;", 5013, 1, 9);
   EXPECT_ERR("x:=@png#21474836470`a`;", 5014, 1, 9);
   EXPECT_ERR("x:=@png#2147483647", 5005, 1, 19);
}

/* ---------------------------------------------------------------------- *
 * CB15 - writer: explicit counted form, read back through the reader
 * ---------------------------------------------------------------------- */
static anvil_document write_one(const char *tag, const char *data, size_t n, anvil_writer_dialect d, char **out_text) {
   anvil_writer w = anvil_writer_new(d);
   anvil_writer_statement(w, "x", NULL);
   TestBit.is_true(anvil_writer_blob_counted(w, tag, data, n), "CB15: blob_counted succeeds");
   TestBit.is_true(anvil_writer_finish(w), "CB15: finish");
   size_t len = 0;
   const char *text = anvil_writer_data(w, &len);
   if (out_text) {
      *out_text = text ? strdup(text) : NULL;
   }
   anvil_document doc = text ? anvil_load_buffer(text, len) : NULL;
   anvil_writer_dispose(w);
   return doc;
}

static void test_cb15_writer_counted(void) {
   char *text = NULL;
   anvil_document doc = write_one("png", "a`b", 3, ANVIL_WRITER_AML, &text);
   TestBit.is_equal_str("#!aml\n\nx := @png#3`a`b`;\n", text ? text : "(null)", "CB15: canonical counted text");
   TestBit.is_true(doc && !anvil_has_errors(doc) && is_blob(stmt_value(doc, "x"), "png", "a`b", 3), "CB15: reads back");
   anvil_dispose(doc);
   free(text);

   doc = write_one(NULL, "a`b", 3, ANVIL_WRITER_AML, &text);
   TestBit.is_true(text && strstr(text, "x := @#3`a`b`;") != NULL, "CB15: untagged form");
   TestBit.is_true(doc && is_blob(stmt_value(doc, "x"), "", "a`b", 3), "CB15: untagged reads back");
   anvil_dispose(doc);
   free(text);

   doc = write_one("", "", 0, ANVIL_WRITER_AML, &text);
   TestBit.is_true(text && strstr(text, "x := @#0``;") != NULL, "CB15: empty tag string means untagged, count 0");
   anvil_dispose(doc);
   free(text);

   doc = write_one("t", "plain", 5, ANVIL_WRITER_AML, &text);
   TestBit.is_true(text && strstr(text, "x := @t#5`plain`;") != NULL, "CB15: counted even when there is no backtick");
   anvil_dispose(doc);
   free(text);

   doc = write_one("bin", "a\0b`\n\r\xff", 7, ANVIL_WRITER_AMP, &text);
   TestBit.is_true(doc && !anvil_has_errors(doc) && is_blob(stmt_value(doc, "x"), "bin", "a\0b`\n\r\xff", 7),
                   "CB15: AMP, NUL, LF, CR, 0xff");
   anvil_dispose(doc);
   free(text);

   // every byte value
   char all[256];
   for (int i = 0; i < 256; i++) {
      all[i] = (char)i;
   }
   doc = write_one("all", all, 256, ANVIL_WRITER_AML, &text);
   TestBit.is_true(doc && !anvil_has_errors(doc) && is_blob(stmt_value(doc, "x"), "all", all, 256), "CB15: all 256 byte values");
   anvil_dispose(doc);
   free(text);

   // in collections
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   anvil_writer_statement(w, "a", NULL);
   anvil_writer_begin_array(w);
   anvil_writer_blob_counted(w, "p", "`", 1);
   anvil_writer_blob(w, "q", "plain", 5);
   anvil_writer_blob_counted(w, NULL, "`;`", 3);
   anvil_writer_end_array(w);
   anvil_writer_statement(w, "o", NULL);
   anvil_writer_begin_object(w);
   anvil_writer_statement(w, "f", NULL);
   anvil_writer_blob_counted(w, "z", "}`", 2);
   anvil_writer_end_object(w);
   TestBit.is_true(anvil_writer_finish(w), "CB15: collections finish");
   size_t len = 0;
   const char *t = anvil_writer_data(w, &len);
   doc = t ? anvil_load_buffer(t, len) : NULL;
   TestBit.is_true(doc && !anvil_has_errors(doc), "CB15: collections read back");
   if (doc && !anvil_has_errors(doc)) {
      anvil_value a = stmt_value(doc, "a");
      TestBit.is_true(is_blob(anvil_value_get_element(a, 0), "p", "`", 1), "CB15: array[0]");
      TestBit.is_true(is_blob(anvil_value_get_element(a, 1), "q", "plain", 5), "CB15: array[1] plain");
      TestBit.is_true(is_blob(anvil_value_get_element(a, 2), "", "`;`", 3), "CB15: array[2]");
      anvil_value o = stmt_value(doc, "o");
      anvil_statement f = anvil_value_find_statement(o, "f");
      TestBit.is_true(f && is_blob(anvil_statement_get_value(f), "z", "}`", 2), "CB15: object field");
   }
   anvil_dispose(doc);
   anvil_writer_dispose(w);
}

/* ---------------------------------------------------------------------- *
 * CB16 - builder: the plain form stays the plain form
 * ---------------------------------------------------------------------- */
static void test_cb16_builder_roundtrip(void) {
   anvil_builder b = anvil_builder_new(ANVIL_WRITER_AML);
   anvil_node obj = anvil_builder_object(b);
   anvil_builder_add(b, obj, "pic", anvil_builder_blob(b, "png", "abc\n\0d", 6));
   anvil_builder_add(b, obj, "raw", anvil_builder_blob(b, NULL, "", 0));
   anvil_builder_add(b, NULL, "top", obj);
   size_t len = 0;
   const char *t = anvil_builder_emit(b, &len);
   TestBit.is_not_null(t, "CB16: builder emits");
   TestBit.is_true(t && strstr(t, "@png`abc\n") != NULL, "CB16: the plain form is written when no backtick is inside");
   TestBit.is_true(t && strstr(t, "@png#") == NULL && strstr(t, "@#") == NULL, "CB16: no count is written for plain content");
   anvil_document doc = t ? anvil_load_buffer(t, len) : NULL;
   TestBit.is_true(doc && !anvil_has_errors(doc), "CB16: reads back");
   if (doc && !anvil_has_errors(doc)) {
      anvil_value top = stmt_value(doc, "top");
      anvil_statement pic = anvil_value_find_statement(top, "pic");
      TestBit.is_true(pic && is_blob(anvil_statement_get_value(pic), "png", "abc\n\0d", 6), "CB16: blob bytes survive");
   }
   anvil_dispose(doc);
   anvil_builder_dispose(b);
}

/* ---------------------------------------------------------------------- *
 * CB17 - schema extras: a value with a backtick is kept as a counted blob
 * ---------------------------------------------------------------------- */
static void test_cb17_schema_extra_roundtrip(void) {
   const char src[] = "#!aml\n@[schema]\n\nf := { pooled := @png#3`a`b`; note := @#2`ab`; };\n";
   anvil_document sdoc = load_ok(src, sizeof src - 1, "CB17: schema document with counted blobs");
   anvil_schema schema = sdoc ? anvil_schema_load(sdoc) : NULL;
   TestBit.is_not_null(schema, "CB17: schema loads");
   if (schema) {
      anvil_schema_field f = anvil_schema_find_field(schema, "f");
      TestBit.is_equal_int(2, f ? (long long)anvil_schema_field_get_extra_count(f) : -1, "CB17: two extras");
      TestBit.is_true(f && is_blob(anvil_schema_field_get_extra_value(f, 0), "png", "a`b", 3),
                      "CB17: the extra keeps the backtick payload");
      TestBit.is_true(f && is_blob(anvil_schema_field_get_extra_value(f, 1), "", "ab", 2), "CB17: untagged extra");
      anvil_schema_dispose(schema);
   }
   anvil_dispose(sdoc);
}

/* ---------------------------------------------------------------------- *
 * CB18 - the four new codes: number, name, message
 * ---------------------------------------------------------------------- */
static void test_cb18_codes_names_messages(void) {
   struct {
      anvl_err_code code;
      int number;
      const char *name;
      const char *message;
   } rows[] = {
      {ANVL_ERR_PARSER_INVALID_BLOB_COUNT, 5013, "ANVL_ERR_PARSER_INVALID_BLOB_COUNT",
       "Invalid blob count: '#' must be followed by a decimal count without leading zeros"},
      {ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE, 5014, "ANVL_ERR_PARSER_BLOB_COUNT_TOO_LARGE",
       "Blob count is too large: the maximum is 2147483647"},
      {ANVL_ERR_PARSER_BLOB_COUNT_PAST_END, 5015, "ANVL_ERR_PARSER_BLOB_COUNT_PAST_END",
       "Blob count runs past the end of the input"},
      {ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH, 5016, "ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH",
       "Blob count does not match: a closing backtick must follow the counted bytes"},
   };
   for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
      TestBit.is_equal_int(rows[i].number, (long long)rows[i].code, "CB18: the number");
      const char *n = anvl_error_code_name(rows[i].code);
      TestBit.is_equal_str(rows[i].name, n ? n : "", "CB18: the name");
      const char *m = anvl_error_code_message(rows[i].code);
      TestBit.is_equal_str(rows[i].message, m ? m : "", "CB18: the message");
   }
   // the message reaches the public error
   anvil_document doc = anvil_load_buffer(LIT("x:=@png#2`abc`;"));
   char msg[160] = {0};
   char name[64] = {0};
   anvil_error e = doc ? anvil_document_get_error(doc) : NULL;
   anvil_error_get_message(e, msg, sizeof msg);
   anvil_error_get_name(e, name, sizeof name);
   TestBit.is_equal_str("Blob count does not match: a closing backtick must follow the counted bytes", msg, "CB18: public message");
   TestBit.is_equal_str("ANVL_ERR_PARSER_BLOB_COUNT_MISMATCH", name, "CB18: public name");
   anvil_dispose(doc);
}

int main(void) {
   TestBit.run_ex("CB01_plain_forms_do_not_move", NULL, test_cb01_additivity_of_plain_forms, th);
   TestBit.run_ex("CB02_invalid_count_5013", NULL, test_cb02_invalid_count_5013, th);
   TestBit.run_ex("CB03_count_too_large_5014", NULL, test_cb03_count_too_large_5014, th);
   TestBit.run_ex("CB04_no_backtick_after_digits_5005", NULL, test_cb04_no_backtick_after_digits_5005, th);
   TestBit.run_ex("CB05_count_past_end_5015", NULL, test_cb05_count_past_end_5015, th);
   TestBit.run_ex("CB06_count_mismatch_5016", NULL, test_cb06_count_mismatch_5016, th);
   TestBit.run_ex("CB07_valid_payloads", NULL, test_cb07_valid_payloads, th);
   TestBit.run_ex("CB08_valid_in_every_context", NULL, test_cb08_contexts, th);
   TestBit.run_ex("CB09_fragment_errors", NULL, test_cb09_fragment_errors, th);
   TestBit.run_ex("CB10_positions_after_a_blob", NULL, test_cb10_positions_after_a_blob, th);
   TestBit.run_ex("CB11_same_tree_as_plain_blob", NULL, test_cb11_same_tree_as_plain, th);
   TestBit.run_ex("CB12_payload_is_a_zero_copy_slice", NULL, test_cb12_zero_copy_slice, th);
   TestBit.run_ex("CB13_large_payload_48_MiB", NULL, test_cb13_large_payload, th);
   TestBit.run_ex("CB14_count_boundary_2147483647", NULL, test_cb14_count_boundary, th);
   TestBit.run_ex("CB15_writer_counted_roundtrip", NULL, test_cb15_writer_counted, th);
   TestBit.run_ex("CB16_builder_plain_roundtrip", NULL, test_cb16_builder_roundtrip, th);
   TestBit.run_ex("CB17_schema_extra_keeps_backtick_payload", NULL, test_cb17_schema_extra_roundtrip, th);
   TestBit.run_ex("CB18_codes_names_messages", NULL, test_cb18_codes_names_messages, th);
   return TestBit.report();
}
