/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_positions.c - FR-2612-anvl-api-005: where a value, a statement or *
 * an attribute is written (span, position, source), through the public   *
 * flat API only.                                                         *
 * ---------------------------------------------------------------------- *
 * Expected offsets are found with strstr in the very text that is loaded, *
 * so a case reads as "this token, there"; lines and columns are written  *
 * out by hand.                                                           *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "testbit.h"
// ----------------
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void th(void) {}

/* ---- helpers ----------------------------------------------------------------------------------------------------- */

static anvil_document load(const char *src) {
   return anvil_load_buffer(src, strlen(src));
}

static anvil_value value_of(anvil_document doc, const char *name) {
   return anvil_statement_get_value(anvil_document_find_statement(doc, name));
}

static size_t where(const char *src, const char *token) {
   const char *at = strstr(src, token);
   return at ? (size_t)(at - src) : (size_t)-1;
}

/* the span of `v` is exactly `token`, found in `src` */
static void expect_span(const char *msg, anvil_value v, const char *src, const char *token) {
   size_t off = (size_t)-2, len = (size_t)-2;
   bool ok = anvil_value_get_span(v, &off, &len);
   bool good = ok && off == where(src, token) && len == strlen(token);
   if (!good) {
      printf("    %s: want %zu+%zu, got ok=%d %zu+%zu\n", msg, where(src, token), strlen(token), ok, off, len);
   }
   TestBit.is_true(good, msg);
}

static void expect_pos(const char *msg, anvil_value v, size_t off, size_t line, size_t col) {
   size_t o = (size_t)-2, l = (size_t)-2, c = (size_t)-2;
   bool ok = anvil_value_get_position(v, &o, &l, &c);
   bool good = ok && o == off && l == line && c == col;
   if (!good) {
      printf("    %s: want %zu %zu:%zu, got ok=%d %zu %zu:%zu\n", msg, off, line, col, ok, o, l, c);
   }
   TestBit.is_true(good, msg);
}

/* ---------------------------------------------------------------------- *
 * V01 - a scalar's span is its own text
 * ---------------------------------------------------------------------- */
static void test_v01_scalar_spans(void) {
   const char *src = "a := 42;\nb := true;\nc := null;\nd := bareword;\ne := -1.5e3;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V01: loaded");
   if (!doc) {
      return;
   }
   expect_span("V01: number", value_of(doc, "a"), src, "42");
   expect_span("V01: bool", value_of(doc, "b"), src, "true");
   expect_span("V01: null", value_of(doc, "c"), src, "null");
   expect_span("V01: bare word", value_of(doc, "d"), src, "bareword");
   expect_span("V01: float", value_of(doc, "e"), src, "-1.5e3");

   size_t off = 77, len = 77;
   TestBit.is_false(anvil_value_get_span(NULL, &off, &len), "V01: NULL value is false");
   TestBit.is_true(off == 77 && len == 77, "V01: NULL value writes nothing");
   anvil_value a = value_of(doc, "a");
   TestBit.is_true(anvil_value_get_span(a, NULL, &len) && len == 2, "V01: out_offset may be NULL");
   TestBit.is_true(anvil_value_get_span(a, &off, NULL) && off == where(src, "42"), "V01: out_length may be NULL");
   TestBit.is_true(anvil_value_get_span(a, NULL, NULL), "V01: both outs may be NULL");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * V02 - a string's span includes both quotes
 * ---------------------------------------------------------------------- */
static void test_v02_string_spans(void) {
   const char *src = "a := \"hi\";\nb := \"\";\nc := \"q\\\"r\";\nd := \"two\nlines\";\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V02: loaded");
   if (!doc) {
      return;
   }
   expect_span("V02: plain string", value_of(doc, "a"), src, "\"hi\"");
   expect_span("V02: empty string", value_of(doc, "b"), src, "\"\"");
   expect_span("V02: escaped quote inside", value_of(doc, "c"), src, "\"q\\\"r\"");
   expect_span("V02: a string spanning a line break", value_of(doc, "d"), src, "\"two\nlines\"");

   static const char nul[] = "a := \"x\0y\";\nb := 1;\n"; /* a NUL inside: lengths, never strlen */
   anvil_document nd = anvil_load_buffer(nul, sizeof nul - 1);
   if (nd) {
      size_t off = 0, len = 0;
      TestBit.is_true(anvil_value_get_span(value_of(nd, "a"), &off, &len) && off == 5 && len == 5,
                      "V02: a string holding a NUL spans its five bytes");
      TestBit.is_true(anvil_value_get_span(value_of(nd, "b"), &off, &len) && off == 17 && len == 1,
                      "V02: the statement after it is at the right offset");
      anvil_dispose(nd);
   }
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * V03 - a blob's span runs from its @ (or its backtick) through the closing backtick; counted blobs too
 * ---------------------------------------------------------------------- */
static void test_v03_blob_spans(void) {
   const char *src = "a := @date`2026`;\nb := `raw`;\nc := @k#3`abc`;\nd := @#2`xy`;\n"
                     "e := ``;\nf := @t``;\ng := @#0``;\nh := @img#5`a`b`c`;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V03: loaded");
   if (!doc) {
      return;
   }
   expect_span("V03: tagged blob", value_of(doc, "a"), src, "@date`2026`");
   expect_span("V03: untagged blob starts at its backtick", value_of(doc, "b"), src, "`raw`");
   expect_span("V03: counted tagged blob", value_of(doc, "c"), src, "@k#3`abc`");
   expect_span("V03: counted untagged blob starts at its @", value_of(doc, "d"), src, "@#2`xy`");
   expect_span("V03: empty untagged blob", value_of(doc, "e"), src, "``");
   expect_span("V03: empty tagged blob", value_of(doc, "f"), src, "@t``");
   expect_span("V03: empty counted blob", value_of(doc, "g"), src, "@#0``");
   expect_span("V03: counted payload holding backticks", value_of(doc, "h"), src, "@img#5`a`b`c`");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * V04 - collections span bracket to bracket; objects brace to brace, block form included
 * ---------------------------------------------------------------------- */
static void test_v04_collection_spans(void) {
   const char *src = "arr := [1, 2];\ntup := ( 1 , 2 );\nobj := { x := 1; y := 2; };\n"
                     "blk { q := 1; };\nnest := [ [1], { z := (3, 4); } ];\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V04: loaded");
   if (!doc) {
      return;
   }
   expect_span("V04: array", value_of(doc, "arr"), src, "[1, 2]");
   expect_span("V04: tuple", value_of(doc, "tup"), src, "( 1 , 2 )");
   expect_span("V04: object", value_of(doc, "obj"), src, "{ x := 1; y := 2; }");
   expect_span("V04: block form's object", value_of(doc, "blk"), src, "{ q := 1; }");
   expect_span("V04: nested array", value_of(doc, "nest"), src, "[ [1], { z := (3, 4); } ]");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * V05 - a reference handle reports its own site, never its target
 * ---------------------------------------------------------------------- */
static void test_v05_reference_reports_its_site(void) {
   const char *src = "n := 12345;\nr := $n;\nlist := [ $n , 7 ];\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V05: loaded");
   if (!doc) {
      return;
   }
   anvil_value r = value_of(doc, "r");
   TestBit.is_equal_int(ANVIL_VALUE_NUMERIC, anvil_value_get_type(r), "V05: the reference resolves to a number");
   expect_span("V05: a reference spans $ through its name", r, src, "$n");
   size_t off = 0, len = 0;
   TestBit.is_true(anvil_value_get_span(r, &off, &len) && len == 2, "V05: two bytes, not the target's five");
   TestBit.is_true(anvil_value_get_span(anvil_value_get_element(value_of(doc, "list"), 0), &off, &len) &&
                      off == where(src, "[ $n") + 2 && len == 2,
                   "V05: a reference as an element");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * V06 - an element or a field reports where it is written
 * ---------------------------------------------------------------------- */
static void test_v06_element_and_field_spans(void) {
   const char *src = "arr := [10, \"s\", @t`b`];\nobj := { x := 1.5; y := [2]; };\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V06: loaded");
   if (!doc) {
      return;
   }
   anvil_value arr = value_of(doc, "arr");
   expect_span("V06: first element", anvil_value_get_element(arr, 0), src, "10");
   expect_span("V06: string element", anvil_value_get_element(arr, 1), src, "\"s\"");
   expect_span("V06: blob element", anvil_value_get_element(arr, 2), src, "@t`b`");
   anvil_value obj = value_of(doc, "obj");
   expect_span("V06: object field x", anvil_statement_get_value(anvil_value_get_statement(obj, 0)), src, "1.5");
   expect_span("V06: object field y", anvil_statement_get_value(anvil_value_get_statement(obj, 1)), src, "[2]");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * V07 - position: offset, 1-based line, 1-based column in bytes since the last LF
 * ---------------------------------------------------------------------- */
static void test_v07_position_offset_line_column(void) {
   const char *src = "a := 1;\n  b := [1,\n   2];\n\nc := \"x\";\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V07: loaded");
   if (!doc) {
      return;
   }
   expect_pos("V07: first value", value_of(doc, "a"), where(src, "1;"), 1, 6);
   anvil_value b = value_of(doc, "b");
   expect_pos("V07: an array on line 2", b, where(src, "[1,"), 2, 8);
   expect_pos("V07: its second element on line 3", anvil_value_get_element(b, 1), where(src, "2]"), 3, 4);
   expect_pos("V07: after a blank line", value_of(doc, "c"), where(src, "\"x\""), 5, 6);

   size_t line = 0;
   TestBit.is_true(anvil_value_get_position(value_of(doc, "a"), NULL, &line, NULL) && line == 1, "V07: only line asked");
   TestBit.is_true(anvil_value_get_position(value_of(doc, "a"), NULL, NULL, NULL), "V07: all outs NULL is true");
   anvil_dispose(doc);

   /* a long document: the lookup is by binary search over every line */
   enum { LINES = 5000 };
   char *big = malloc((size_t)LINES * 24);
   TestBit.is_not_null(big, "V07: big buffer");
   if (!big) {
      return;
   }
   size_t n = 0;
   for (int i = 0; i < LINES; i++) {
      n += (size_t)sprintf(big + n, "k%d := %d;\n", i, i);
   }
   anvil_document bd = anvil_load_buffer(big, n);
   if (bd) {
      char last[32];
      sprintf(last, "k%d", LINES - 1);
      anvil_value lv = value_of(bd, last);
      size_t off = 0, ln = 0, col = 0;
      bool ok = anvil_value_get_position(lv, &off, &ln, &col);
      TestBit.is_true(ok && ln == (size_t)LINES && col == strlen(last) + 5 && off == n - strlen("4999;\n"),
                      "V07: the last of 5000 lines");
      TestBit.is_true(anvil_value_get_position(value_of(bd, "k0"), &off, &ln, &col) && off == 6 && ln == 1 && col == 7,
                      "V07: the first of 5000 lines");
      anvil_dispose(bd);
   }
   free(big);
}

/* ---------------------------------------------------------------------- *
 * V08 - only LF starts a line: CRLF, a bare CR and a tab
 * ---------------------------------------------------------------------- */
static void test_v08_crlf_cr_and_tab(void) {
   const char *src = "a := 1;\r\nb := 2;\r\n\tc := 3;\rd := 4;\r\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V08: loaded");
   if (!doc) {
      return;
   }
   expect_pos("V08: a CRLF file, the first line", value_of(doc, "a"), 5, 1, 6);
   expect_pos("V08: the CR of CRLF belongs to the line before", value_of(doc, "b"), where(src, "2;"), 2, 6);
   expect_pos("V08: a tab is one column", value_of(doc, "c"), where(src, "3;"), 3, 7);
   expect_pos("V08: a bare CR does not start a line", value_of(doc, "d"), where(src, "4;"), 3, 15);
   anvil_dispose(doc);

   const char *cr = "x := 1;\ry := 2;\rz := 3;\r";
   anvil_document cd = load(cr);
   if (cd) {
      expect_pos("V08: a file of bare CRs is one line", value_of(cd, "z"), where(cr, "3;"), 1, 22);
      anvil_dispose(cd);
   }
}

/* ---------------------------------------------------------------------- *
 * V09 - a fragment is its own source: offsets relative to its text
 * ---------------------------------------------------------------------- */
static void test_v09_fragment_positions(void) {
   const char *text = "[1,\n 22]";
   anvil_document frag = anvil_parse_value_fragment(text, strlen(text));
   TestBit.is_not_null(frag, "V09: fragment parsed");
   if (!frag) {
      return;
   }
   anvil_value v = anvil_document_get_fragment_value(frag);
   expect_pos("V09: the fragment's value starts at 0", v, 0, 1, 1);
   expect_pos("V09: its element on line 2", anvil_value_get_element(v, 1), 5, 2, 2);
   size_t off = 0, len = 0;
   TestBit.is_true(anvil_value_get_span(v, &off, &len) && off == 0 && len == strlen(text), "V09: its span is the text");
   anvil_dispose(frag);
}

/* ---------------------------------------------------------------------- *
 * V10 - the position of a reference is the site
 * ---------------------------------------------------------------------- */
static void test_v10_reference_position_is_the_site(void) {
   const char *src = "n := 1;\n\nr := $n;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V10: loaded");
   if (!doc) {
      return;
   }
   expect_pos("V10: the $ of the reference", value_of(doc, "r"), where(src, "$n"), 3, 6);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * V11 - position with bad arguments
 * ---------------------------------------------------------------------- */
static void test_v11_position_bad_arguments(void) {
   const char *src = "a := 1;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "V11: loaded");
   if (!doc) {
      return;
   }
   size_t o = 77, l = 77, c = 77;
   TestBit.is_true(anvil_value_get_position(value_of(doc, "a"), &o, &l, &c) && o == 5 && l == 1 && c == 6,
                   "V11: control");
   o = l = c = 77;
   TestBit.is_false(anvil_value_get_position(NULL, &o, &l, &c), "V11: NULL value is false");
   TestBit.is_true(o == 77 && l == 77 && c == 77, "V11: NULL value writes nothing");
   anvil_dispose(doc);
}

int main(void) {
   TestBit.run_ex("V01_scalar_spans", NULL, test_v01_scalar_spans, th);
   TestBit.run_ex("V02_string_spans", NULL, test_v02_string_spans, th);
   TestBit.run_ex("V03_blob_spans", NULL, test_v03_blob_spans, th);
   TestBit.run_ex("V04_collection_spans", NULL, test_v04_collection_spans, th);
   TestBit.run_ex("V05_reference_reports_its_site", NULL, test_v05_reference_reports_its_site, th);
   TestBit.run_ex("V06_element_and_field_spans", NULL, test_v06_element_and_field_spans, th);
   TestBit.run_ex("V07_position_offset_line_column", NULL, test_v07_position_offset_line_column, th);
   TestBit.run_ex("V08_crlf_cr_and_tab", NULL, test_v08_crlf_cr_and_tab, th);
   TestBit.run_ex("V09_fragment_positions", NULL, test_v09_fragment_positions, th);
   TestBit.run_ex("V10_reference_position_is_the_site", NULL, test_v10_reference_position_is_the_site, th);
   TestBit.run_ex("V11_position_bad_arguments", NULL, test_v11_position_bad_arguments, th);
   return TestBit.report();
}
