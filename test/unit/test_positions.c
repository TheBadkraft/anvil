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
#include "internal/module.h"
#include "internal/source.h"
#include "testbit.h"
// ----------------
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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

/* ---- statement and attribute helpers ---------------------------------------------------------------------------- */

static void expect_stmt_span(const char *msg, anvil_statement s, const char *src, const char *token) {
   size_t off = (size_t)-2, len = (size_t)-2;
   bool ok = anvil_statement_get_span(s, &off, &len);
   bool good = ok && off == where(src, token) && len == strlen(token);
   if (!good) {
      printf("    %s: want %zu+%zu, got ok=%d %zu+%zu\n", msg, where(src, token), strlen(token), ok, off, len);
   }
   TestBit.is_true(good, msg);
}

static void expect_stmt_pos(const char *msg, anvil_statement s, size_t off, size_t line, size_t col) {
   size_t o = (size_t)-2, l = (size_t)-2, c = (size_t)-2;
   bool ok = anvil_statement_get_position(s, &o, &l, &c);
   bool good = ok && o == off && l == line && c == col;
   if (!good) {
      printf("    %s: want %zu %zu:%zu, got ok=%d %zu %zu:%zu\n", msg, off, line, col, ok, o, l, c);
   }
   TestBit.is_true(good, msg);
}

static void expect_attr_span(const char *msg, anvil_attribute a, const char *src, const char *token) {
   size_t off = (size_t)-2, len = (size_t)-2;
   bool ok = anvil_attribute_get_span(a, &off, &len);
   bool good = ok && off == where(src, token) && len == strlen(token);
   if (!good) {
      printf("    %s: want %zu+%zu, got ok=%d %zu+%zu\n", msg, where(src, token), strlen(token), ok, off, len);
   }
   TestBit.is_true(good, msg);
}

static void expect_attr_pos(const char *msg, anvil_attribute a, size_t off, size_t line, size_t col) {
   size_t o = (size_t)-2, l = (size_t)-2, c = (size_t)-2;
   bool ok = anvil_attribute_get_position(a, &o, &l, &c);
   bool good = ok && o == off && l == line && c == col;
   if (!good) {
      printf("    %s: want %zu %zu:%zu, got ok=%d %zu %zu:%zu\n", msg, off, line, col, ok, o, l, c);
   }
   TestBit.is_true(good, msg);
}

static anvil_statement stmt_of(anvil_document doc, const char *name) {
   return anvil_document_find_statement(doc, name);
}

/* ---------------------------------------------------------------------- *
 * S01 - a statement spans from its name through its value, without the ;
 * ---------------------------------------------------------------------- */
static void test_s01_statement_spans(void) {
   const char *src = "a := 1;\nb2 := { m := 1; };\nb : b2 := { n := 2; };\nc @[k=1, f] := \"x\";\n"
                     "d : b2 @[z] := { o := [1]; };\ne   :=   5  ;\nr := $a;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S01: loaded");
   if (!doc) {
      return;
   }
   expect_stmt_span("S01: plain assignment", stmt_of(doc, "a"), src, "a := 1");
   expect_stmt_span("S01: with a base", stmt_of(doc, "b"), src, "b : b2 := { n := 2; }");
   expect_stmt_span("S01: with attributes", stmt_of(doc, "c"), src, "c @[k=1, f] := \"x\"");
   expect_stmt_span("S01: with a base and attributes", stmt_of(doc, "d"), src, "d : b2 @[z] := { o := [1]; }");
   expect_stmt_span("S01: spaces inside, none counted after the value", stmt_of(doc, "e"), src, "e   :=   5");
   expect_stmt_span("S01: a reference value", stmt_of(doc, "r"), src, "r := $a");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S02 - a block form ends at its }, and a nested statement spans like a top-level one
 * ---------------------------------------------------------------------- */
static void test_s02_block_form_and_nested_statement_spans(void) {
   const char *src = "base := { v := 0; };\nblk { q := 1; r := [2, 3]; };\nblk2 : base @[m=1] { w := 2; };\no := { x := 1; y := { z := 2; }; };\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S02: loaded");
   if (!doc) {
      return;
   }
   expect_stmt_span("S02: block form through its }", stmt_of(doc, "blk"), src, "blk { q := 1; r := [2, 3]; }");
   expect_stmt_span("S02: block form with base and attributes", stmt_of(doc, "blk2"), src, "blk2 : base @[m=1] { w := 2; }");
   anvil_value blk = value_of(doc, "blk");
   expect_stmt_span("S02: a statement of a block", anvil_value_get_statement(blk, 1), src, "r := [2, 3]");
   anvil_value o = value_of(doc, "o");
   expect_stmt_span("S02: a field of an object", anvil_value_get_statement(o, 0), src, "x := 1");
   anvil_statement y = anvil_value_get_statement(o, 1);
   expect_stmt_span("S02: a field holding an object", y, src, "y := { z := 2; }");
   expect_stmt_span("S02: a field two levels down", anvil_value_get_statement(anvil_statement_get_value(y), 0), src, "z := 2");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S03 - a statement's position is its name's
 * ---------------------------------------------------------------------- */
static void test_s03_statement_positions(void) {
   const char *src = "a := 1;\r\n\r\n\tb := 2;\nblk\n{ q := 1; };\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S03: loaded");
   if (!doc) {
      return;
   }
   expect_stmt_pos("S03: first statement", stmt_of(doc, "a"), 0, 1, 1);
   expect_stmt_pos("S03: after CRLF CRLF and a tab", stmt_of(doc, "b"), where(src, "b :="), 3, 2);
   expect_stmt_pos("S03: a block form", stmt_of(doc, "blk"), where(src, "blk"), 4, 1);
   expect_stmt_pos("S03: a statement inside its block", anvil_value_get_statement(value_of(doc, "blk"), 0),
                   where(src, "q :="), 5, 3);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S04 - bad arguments
 * ---------------------------------------------------------------------- */
static void test_s04_statement_bad_arguments(void) {
   const char *src = "a := 1;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S04: loaded");
   if (!doc) {
      return;
   }
   anvil_statement a = stmt_of(doc, "a");
   size_t o = 77, l = 77, c = 77;
   TestBit.is_true(anvil_statement_get_span(a, &o, &l) && o == 0 && l == 6, "S04: control span");
   TestBit.is_true(anvil_statement_get_span(a, NULL, NULL) && anvil_statement_get_position(a, NULL, NULL, NULL),
                   "S04: NULL outs are fine");
   o = l = c = 77;
   TestBit.is_false(anvil_statement_get_span(NULL, &o, &l), "S04: NULL statement, span");
   TestBit.is_false(anvil_statement_get_position(NULL, &o, &l, &c), "S04: NULL statement, position");
   TestBit.is_true(o == 77 && l == 77 && c == 77, "S04: nothing written");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S05 - an attribute spans from its key through the end of its value
 * ---------------------------------------------------------------------- */
static void test_s05_attribute_spans(void) {
   const char *src = "x @[flag, k=1, s=\"a b\", t = bare , u=1.5] := 1;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S05: loaded");
   if (!doc) {
      return;
   }
   anvil_statement x = stmt_of(doc, "x");
   expect_attr_span("S05: a flag", anvil_statement_get_attribute(x, 0), src, "flag");
   expect_attr_span("S05: key=value", anvil_statement_get_attribute(x, 1), src, "k=1");
   expect_attr_span("S05: a quoted value through its closing quote", anvil_statement_get_attribute(x, 2), src, "s=\"a b\"");
   expect_attr_span("S05: spaces around the =", anvil_statement_get_attribute(x, 3), src, "t = bare");
   expect_attr_span("S05: a float", anvil_statement_get_attribute(x, 4), src, "u=1.5");
   expect_stmt_span("S05: the attributes lie inside the statement", x, src, "x @[flag, k=1, s=\"a b\", t = bare , u=1.5] := 1");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S06 - an attribute's position is its key's
 * ---------------------------------------------------------------------- */
static void test_s06_attribute_positions(void) {
   const char *src = "x @[a=1,\n  b=2,\n\tc] := 1;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S06: loaded");
   if (!doc) {
      return;
   }
   anvil_statement x = stmt_of(doc, "x");
   expect_attr_pos("S06: first key", anvil_statement_get_attribute(x, 0), where(src, "a=1"), 1, 5);
   expect_attr_pos("S06: key on the next line", anvil_statement_get_attribute(x, 1), where(src, "b=2"), 2, 3);
   expect_attr_pos("S06: a tab is one column", anvil_statement_get_attribute(x, 2), where(src, "c]"), 3, 2);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S07 - document-level attributes have positions too
 * ---------------------------------------------------------------------- */
static void test_s07_document_attribute_spans(void) {
   const char *src = "#!aml\n@[doc_level, is_mixed=true]\nx := 1;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S07: loaded");
   if (!doc) {
      return;
   }
   expect_attr_span("S07: a document flag", anvil_document_get_attribute(doc, 0), src, "doc_level");
   expect_attr_span("S07: a document key=value", anvil_document_get_attribute(doc, 1), src, "is_mixed=true");
   expect_attr_pos("S07: its position", anvil_document_get_attribute(doc, 1), where(src, "is_mixed"), 2, 14);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S08 - an attribute's value read as a value reports where the value is written
 * ---------------------------------------------------------------------- */
static void test_s08_attribute_value_handle_positions(void) {
   const char *src = "x @[s=\"a b\", n=42, f] := 1;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S08: loaded");
   if (!doc) {
      return;
   }
   anvil_statement x = stmt_of(doc, "x");
   expect_attr_span("S08: the attribute itself", anvil_statement_get_attribute(x, 0), src, "s=\"a b\"");
   anvil_value s = anvil_attribute_get_value_handle(anvil_statement_get_attribute(x, 0));
   expect_span("S08: a quoted value, with its quotes", s, src, "\"a b\"");
   expect_pos("S08: its position", s, where(src, "\"a b\""), 1, 7);
   expect_span("S08: a number", anvil_attribute_get_value_handle(anvil_statement_get_attribute(x, 1)), src, "42");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S09 - bad arguments
 * ---------------------------------------------------------------------- */
static void test_s09_attribute_bad_arguments(void) {
   const char *src = "x @[k=1] := 1;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S09: loaded");
   if (!doc) {
      return;
   }
   anvil_attribute k = anvil_statement_get_attribute(stmt_of(doc, "x"), 0);
   size_t o = 77, l = 77, c = 77;
   TestBit.is_true(anvil_attribute_get_span(k, &o, &l) && o == 4 && l == 3, "S09: control span");
   TestBit.is_true(anvil_attribute_get_span(k, NULL, NULL) && anvil_attribute_get_position(k, NULL, NULL, NULL),
                   "S09: NULL outs are fine");
   o = l = c = 77;
   TestBit.is_false(anvil_attribute_get_span(NULL, &o, &l), "S09: NULL attribute, span");
   TestBit.is_false(anvil_attribute_get_position(NULL, &o, &l, &c), "S09: NULL attribute, position");
   TestBit.is_true(o == 77 && l == 77 && c == 77, "S09: nothing written");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * S10 - an inherited field reports where its text is written: the base's own statement
 * ---------------------------------------------------------------------- */
static void test_s10_inherited_field_is_where_written(void) {
   const char *src = "base := { x := 1; w @[k=2] := 3; };\n\nd : base := { y := 2; };\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "S10: loaded");
   if (!doc) {
      return;
   }
   anvil_value d = value_of(doc, "d");
   expect_stmt_span("S10: its own field", anvil_value_get_statement(d, 0), src, "y := 2");
   anvil_statement inherited = anvil_value_get_statement(d, 1);
   expect_stmt_span("S10: an inherited field is the base's text", inherited, src, "x := 1");
   expect_stmt_pos("S10: and its position is in the base", inherited, where(src, "x := 1"), 1, 11);
   expect_span("S10: and so is its value", anvil_statement_get_value(inherited), src, "1");
   expect_stmt_pos("S10: the deriving statement is where it is written", stmt_of(doc, "d"), where(src, "d : base"), 3, 1);
   anvil_dispose(doc);
}

/* ---- source helpers: documents written to a scratch directory -------------------------------------------------- */

static char scratch[64];
static char made[8][256];
static int made_count;

static void scratch_begin(void) {
   snprintf(scratch, sizeof scratch, "/tmp/anvl-positions-XXXXXX");
   if (!mkdtemp(scratch)) {
      scratch[0] = '\0';
   }
   made_count = 0;
}

static void scratch_put(const char *rel, const char *text) {
   char path[256];
   snprintf(path, sizeof path, "%s/%s", scratch, rel);
   char *slash = strrchr(path, '/');
   if (strchr(rel, '/')) { /* one directory level, made once */
      *slash = '\0';
      if (mkdir(path, 0700) == 0) {
         snprintf(made[made_count++], sizeof made[0], "%s", path);
      }
      *slash = '/';
   }
   FILE *f = fopen(path, "wb");
   if (f) {
      fputs(text, f);
      fclose(f);
      snprintf(made[made_count++], sizeof made[0], "%s", path);
   }
}

static void scratch_end(void) { /* only the files and directories this test made, newest first */
   while (made_count > 0) {
      const char *p = made[--made_count];
      if (remove(p) != 0) {
         rmdir(p);
      }
   }
   if (scratch[0]) {
      rmdir(scratch);
   }
}

static char *source_of_value(anvil_value v) {
   static char buf[512];
   buf[0] = '?';
   anvil_value_get_source(v, buf, sizeof buf);
   return buf;
}

static anvil_document first_include(anvil_document doc) {
   anvil_document_iterator it = anvil_document_get_includes(doc);
   anvil_document inc = NULL;
   if (it) {
      anvil_document_iterator_next(it, &inc);
      anvil_document_iterator_dispose(it);
   }
   return inc;
}

/* ---------------------------------------------------------------------- *
 * C02 - a node of an included document reports that document's path, as the document itself does
 * ---------------------------------------------------------------------- */
static void test_c02_included_document_source(void) {
   scratch_begin();
   scratch_put("root.anvl", "include \"b.anvl\";\nr := 1;\n");
   scratch_put("b.anvl", "\n\nb1 @[m=2] := \"in b\";\n");
   char root[256], want[256];
   snprintf(root, sizeof root, "%s/root.anvl", scratch);
   snprintf(want, sizeof want, "%s/b.anvl", scratch);
   anvil_document doc = anvil_load(root);
   TestBit.is_not_null(doc, "C02: loaded");
   anvil_document inc = doc ? first_include(doc) : NULL;
   TestBit.is_not_null(inc, "C02: the include is reachable");
   if (doc && inc) {
      char buf[256];
      anvil_statement b1 = stmt_of(inc, "b1");
      TestBit.is_equal_int((long long)strlen(want), (long long)anvil_statement_get_source(b1, buf, sizeof buf), "C02: statement source length");
      TestBit.is_true(strcmp(buf, want) == 0, "C02: statement source is the include path");
      TestBit.is_true(strcmp(source_of_value(anvil_statement_get_value(b1)), want) == 0, "C02: value source");
      anvil_attribute_get_source(anvil_statement_get_attribute(b1, 0), buf, sizeof buf);
      TestBit.is_true(strcmp(buf, want) == 0, "C02: attribute source");
      anvil_document_get_path(inc, buf, sizeof buf);
      TestBit.is_true(strcmp(buf, want) == 0, "C02: the same string the included document's path gives");
      expect_stmt_pos("C02: positions count inside the included document", b1, 2, 3, 1);
      TestBit.is_true(strcmp(source_of_value(value_of(doc, "r")), "") == 0, "C02: the root's own value stays empty");
      anvil_statement r = stmt_of(doc, "r");
      buf[0] = '?';
      TestBit.is_equal_int(0, (long long)anvil_statement_get_source(r, buf, sizeof buf), "C02: a root statement, length 0");
      TestBit.is_true(buf[0] == '\0', "C02: a root statement, an empty string is written");
   }
   if (inc) {
      anvil_dispose(inc);
   }
   if (doc) {
      anvil_dispose(doc);
   }
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * C03 - an inherited field reports the document its text is written in
 * ---------------------------------------------------------------------- */
static void test_c03_inherited_field_reports_the_base_document(void) {
   scratch_begin();
   scratch_put("root.anvl", "include \"base.anvl\";\n\nd : base := { y := 2; };\n");
   scratch_put("base.anvl", "base := {\n   x := 1;\n};\n");
   char root[256], want[256];
   snprintf(root, sizeof root, "%s/root.anvl", scratch);
   snprintf(want, sizeof want, "%s/base.anvl", scratch);
   anvil_document doc = anvil_load(root);
   TestBit.is_not_null(doc, "C03: loaded");
   if (doc) {
      anvil_value d = value_of(doc, "d");
      char buf[256];
      anvil_statement own = anvil_value_get_statement(d, 0), inherited = anvil_value_get_statement(d, 1);
      TestBit.is_equal_int((long long)strlen(want), (long long)anvil_statement_get_source(inherited, buf, sizeof buf), "C03: the inherited field's source length");
      TestBit.is_true(strcmp(buf, want) == 0, "C03: the inherited field is in the base's document");
      TestBit.is_true(strcmp(source_of_value(anvil_statement_get_value(inherited)), want) == 0, "C03: and so is its value");
      expect_stmt_pos("C03: its position counts in the base's text", inherited, 13, 2, 4);
      anvil_statement_get_source(own, buf, sizeof buf);
      TestBit.is_true(strcmp(buf, "") == 0, "C03: the field written in the root is the root's");
      anvil_statement_get_source(stmt_of(doc, "d"), buf, sizeof buf);
      TestBit.is_true(strcmp(buf, "") == 0, "C03: so is the deriving statement");
      anvil_dispose(doc);
   }
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * C04 - the buffer convention of every text getter in the API
 * ---------------------------------------------------------------------- */
static void test_c04_source_buffer_convention(void) {
   scratch_begin();
   scratch_put("root.anvl", "include \"sub/leaf.anvl\";\nr := 1;\n");
   scratch_put("sub/leaf.anvl", "leaf := 7;\n");
   char root[256], want[256];
   snprintf(root, sizeof root, "%s/root.anvl", scratch);
   snprintf(want, sizeof want, "%s/sub/leaf.anvl", scratch);
   anvil_document doc = anvil_load(root);
   anvil_document inc = doc ? first_include(doc) : NULL;
   TestBit.is_not_null(inc, "C04: the include is reachable");
   if (inc) {
      anvil_value leaf = value_of(inc, "leaf");
      size_t full = strlen(want);
      TestBit.is_equal_int((long long)full, (long long)anvil_value_get_source(leaf, NULL, 0), "C04: a NULL buffer queries the length");
      char small[8];
      memset(small, 'X', sizeof small);
      TestBit.is_equal_int((long long)full, (long long)anvil_value_get_source(leaf, small, sizeof small), "C04: the full length whatever the buffer");
      TestBit.is_true(memcmp(small, want, 7) == 0 && small[7] == '\0', "C04: copied up to buflen - 1, NUL-terminated");
      char one[1] = {'X'};
      TestBit.is_equal_int((long long)full, (long long)anvil_value_get_source(leaf, one, 1), "C04: a one-byte buffer still reports the length");
      TestBit.is_true(one[0] == '\0', "C04: and holds the NUL");
      TestBit.is_equal_int(0, (long long)anvil_value_get_source(NULL, small, sizeof small), "C04: NULL value, length 0");
      TestBit.is_true(small[0] == '\0', "C04: NULL value writes an empty string");
      TestBit.is_equal_int(0, (long long)anvil_statement_get_source(NULL, small, sizeof small), "C04: NULL statement");
      TestBit.is_equal_int(0, (long long)anvil_attribute_get_source(NULL, small, sizeof small), "C04: NULL attribute");
   }
   const char *text = "[1, 2]"; /* a fragment is its own root: an empty source */
   anvil_document frag = anvil_parse_value_fragment(text, strlen(text));
   if (frag) {
      anvil_value fv = anvil_document_get_fragment_value(frag);
      char fb[16];
      memset(fb, 'X', sizeof fb);
      TestBit.is_true(anvil_value_get_span(fv, NULL, NULL) && anvil_value_get_source(fv, fb, sizeof fb) == 0 && fb[0] == '\0',
                      "C04: a fragment's source is empty");
      anvil_dispose(frag);
   }
   if (inc) {
      anvil_dispose(inc);
   }
   if (doc) {
      anvil_dispose(doc);
   }
   scratch_end();
}

/* ---- targets ------------------------------------------------------------------------------------------------------ */

static void expect_target(const char *msg, anvil_value v, size_t off, size_t line, size_t col) {
   size_t o = (size_t)-2, l = (size_t)-2, c = (size_t)-2;
   bool ok = anvil_value_get_target_position(v, &o, &l, &c);
   bool good = ok && o == off && l == line && c == col;
   if (!good) {
      printf("    %s: want %zu %zu:%zu, got ok=%d %zu %zu:%zu\n", msg, off, line, col, ok, o, l, c);
   }
   TestBit.is_true(good, msg);
}

static char *target_source_of(anvil_value v) {
   static char buf[512];
   buf[0] = '?';
   anvil_value_get_target_source(v, buf, sizeof buf);
   return buf;
}

/* ---------------------------------------------------------------------- *
 * T01 - a reference's position is its site; its target position is where the target value is written
 * ---------------------------------------------------------------------- */
static void test_t01_reference_site_and_target(void) {
   const char *src = "n := 12345;\n\nr := $n;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "T01: loaded");
   if (!doc) {
      return;
   }
   anvil_value r = value_of(doc, "r");
   expect_pos("T01: the site", r, where(src, "$n"), 3, 6);
   expect_target("T01: the target", r, where(src, "12345"), 1, 6);
   size_t off = 0, len = 0;
   TestBit.is_true(anvil_value_get_span(r, &off, &len) && off == where(src, "$n") && len == 2, "T01: the span stays the site");
   TestBit.is_true(strcmp(target_source_of(r), "") == 0, "T01: a target in the root has an empty source");
   TestBit.is_equal_int(0, (long long)anvil_value_get_target_source(r, NULL, 0), "T01: length 0");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * T02 - a reference to a value in another document: the site is here, the target there
 * ---------------------------------------------------------------------- */
static void test_t02_target_in_another_document(void) {
   scratch_begin();
   scratch_put("root.anvl", "include \"b.anvl\";\nr := $shared;\n");
   scratch_put("b.anvl", "\n// comment\nshared := \"value\";\n");
   char root[256], want[256];
   snprintf(root, sizeof root, "%s/root.anvl", scratch);
   snprintf(want, sizeof want, "%s/b.anvl", scratch);
   anvil_document doc = anvil_load(root);
   TestBit.is_not_null(doc, "T02: loaded");
   if (doc) {
      anvil_value r = value_of(doc, "r");
      expect_pos("T02: the site is in the root", r, 23, 2, 6);
      TestBit.is_true(strcmp(source_of_value(r), "") == 0, "T02: the site's source is the root");
      expect_target("T02: the target is in b.anvl, counted there", r, 22, 3, 11);
      TestBit.is_true(strcmp(target_source_of(r), want) == 0, "T02: the target's source is b.anvl");
      char small[6];
      TestBit.is_equal_int((long long)strlen(want), (long long)anvil_value_get_target_source(r, small, sizeof small), "T02: the full length");
      TestBit.is_true(strlen(small) == 5 && memcmp(small, want, 5) == 0, "T02: cut at buflen - 1");
      anvil_dispose(doc);
   }
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * T03 - a chain of references gives the end of the chain
 * ---------------------------------------------------------------------- */
static void test_t03_chain_of_references(void) {
   const char *src = "a := 99;\nb := $a;\nc := $b;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "T03: loaded");
   if (!doc) {
      return;
   }
   anvil_value c = value_of(doc, "c");
   expect_pos("T03: the site of c", c, where(src, "$b"), 3, 6);
   expect_target("T03: the target of c is a's value", c, where(src, "99"), 1, 6);
   expect_target("T03: the target of b is the same", value_of(doc, "b"), where(src, "99"), 1, 6);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * T04 - a reference with no target: the site is known, the target is not
 * ---------------------------------------------------------------------- */
static void test_t04_unresolved_reference(void) {
   const char *src = "n := 1;\nr := $missing;\nok := $n;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "T04: loaded");
   if (!doc) {
      return;
   }
   anvil_value r = value_of(doc, "r");
   expect_pos("T04: the site", r, where(src, "$missing"), 2, 6);
   expect_target("T04: control: a reference that resolves has its target", value_of(doc, "ok"), 5, 1, 6);
   size_t o = 77, l = 77, c = 77;
   TestBit.is_false(anvil_value_get_target_position(r, &o, &l, &c), "T04: no target position");
   TestBit.is_true(o == 77 && l == 77 && c == 77, "T04: nothing written");
   char buf[8];
   memset(buf, 'X', sizeof buf);
   TestBit.is_equal_int(0, (long long)anvil_value_get_target_source(r, buf, sizeof buf), "T04: no target source");
   TestBit.is_true(buf[0] == '\0', "T04: an empty string is written");
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * T05 - for a value that is not a reference the target is the value itself
 * ---------------------------------------------------------------------- */
static void test_t05_non_reference_target_is_the_position(void) {
   scratch_begin();
   scratch_put("root.anvl", "include \"b.anvl\";\nn := 5;\ns := \"x\";\nlist := [ 1, [2] ];\n");
   scratch_put("b.anvl", "\nbs := `blob`;\n");
   char root[256], want[256];
   snprintf(root, sizeof root, "%s/root.anvl", scratch);
   snprintf(want, sizeof want, "%s/b.anvl", scratch);
   anvil_document doc = anvil_load(root);
   TestBit.is_not_null(doc, "T05: loaded");
   anvil_document inc = doc ? first_include(doc) : NULL;
   if (doc && inc) {
      anvil_value n = value_of(doc, "n");
      size_t o1, l1, c1, o2, l2, c2;
      TestBit.is_true(anvil_value_get_position(n, &o1, &l1, &c1) && anvil_value_get_target_position(n, &o2, &l2, &c2) &&
                         o1 == o2 && l1 == l2 && c1 == c2 && o1 == 23 && l1 == 2 && c1 == 6,
                      "T05: a number");
      expect_target("T05: a string", value_of(doc, "s"), 31, 3, 6);
      anvil_value inner = anvil_value_get_element(value_of(doc, "list"), 1);
      expect_target("T05: a nested array", inner, 49, 4, 14);
      anvil_value bs = value_of(inc, "bs");
      expect_target("T05: a blob of another document", bs, 7, 2, 7);
      TestBit.is_true(strcmp(target_source_of(bs), want) == 0, "T05: its target source is its source");
      TestBit.is_true(strcmp(target_source_of(n), "") == 0, "T05: and the root's is empty");
   }
   if (inc) {
      anvil_dispose(inc);
   }
   if (doc) {
      anvil_dispose(doc);
   }
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * T06 - references to collections and block forms, and references inside collections
 * ---------------------------------------------------------------------- */
static void test_t06_reference_to_collections(void) {
   const char *src = "blk { q := 1; };\narr := [1, 2];\nr := $blk;\nlist := [ $arr, $blk ];\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "T06: loaded");
   if (!doc) {
      return;
   }
   expect_target("T06: a block form's object", value_of(doc, "r"), where(src, "{ q := 1; }"), 1, 5);
   anvil_value list = value_of(doc, "list");
   anvil_value first = anvil_value_get_element(list, 0), second = anvil_value_get_element(list, 1);
   expect_pos("T06: an element reference, the site", first, where(src, "$arr"), 4, 11);
   expect_target("T06: an element reference to an array", first, where(src, "[1, 2]"), 2, 8);
   expect_target("T06: an element reference to a block form", second, where(src, "{ q := 1; }"), 1, 5);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * T07 - bad arguments
 * ---------------------------------------------------------------------- */
static void test_t07_target_bad_arguments(void) {
   const char *src = "n := 1;\nr := $n;\n";
   anvil_document doc = load(src);
   TestBit.is_not_null(doc, "T07: loaded");
   if (!doc) {
      return;
   }
   anvil_value r = value_of(doc, "r");
   TestBit.is_true(anvil_value_get_target_position(r, NULL, NULL, NULL), "T07: NULL outs are fine");
   size_t o = 77, l = 77, c = 77;
   TestBit.is_false(anvil_value_get_target_position(NULL, &o, &l, &c), "T07: NULL value");
   TestBit.is_true(o == 77 && l == 77 && c == 77, "T07: nothing written");
   char buf[4] = {'X', 0, 0, 0};
   TestBit.is_equal_int(0, (long long)anvil_value_get_target_source(NULL, buf, sizeof buf), "T07: NULL value, source length 0");
   TestBit.is_true(buf[0] == '\0', "T07: an empty string is written");
   anvil_dispose(doc);
}

/* ---- the positions mode of anvil-dump ---------------------------------------------------------------------------- */

#define DUMP "../../build/tools/anvil-dump"

static char dump_out[16384];

/* Runs anvil-dump with `args`, captures stdout (and the exit status in *rc). */
static const char *run_dump(const char *args, int *rc) {
   static bool built;
   if (!built) {
      built = true;
      FILE *p = popen("make -s -C ../.. anvil-dump >/dev/null 2>&1", "r");
      if (p) {
         pclose(p);
      }
   }
   char cmd[1024];
   snprintf(cmd, sizeof cmd, "%s %s 2>/dev/null", DUMP, args);
   FILE *p = popen(cmd, "r");
   size_t n = 0;
   dump_out[0] = '\0';
   if (p) {
      size_t got;
      while (n + 1 < sizeof dump_out && (got = fread(dump_out + n, 1, sizeof dump_out - 1 - n, p)) > 0) {
         n += got;
      }
      dump_out[n] = '\0';
      int st = pclose(p);
      if (rc) {
         *rc = st == -1 ? -1 : (st >> 8) & 0xff;
      }
   }
   return dump_out;
}

static void expect_dump(const char *msg, const char *args, const char *want) {
   int rc = -1;
   const char *got = run_dump(args, &rc);
   bool good = rc == 0 && strcmp(got, want) == 0;
   if (!good) {
      printf("    %s: rc=%d\n--- want\n%s--- got\n%s---\n", msg, rc, want, got);
   }
   TestBit.is_true(good, msg);
}

/* ---------------------------------------------------------------------- *
 * D01 - positions mode: every statement, attribute and value, with its span, position and source, and a reference's target
 * ---------------------------------------------------------------------- */
static void test_d01_positions_mode_lists_every_node(void) {
   scratch_begin();
   scratch_put("one.anvl", "a := 1;\nb @[k=\"v\"] := [ \"x\", $a ];\n");
   char args[512];
   snprintf(args, sizeof args, "--positions %s/one.anvl", scratch);
   expect_dump("D01: the records of a small document", args,
               "anvil-positions 1\n"
               "mode document\n"
               "input-bytes 35\n"
               "status ok\n"
               "doc 0 path=\"<root>\"\n"
               "  stmt name=\"a\" span=0+6 pos=0:1:1 source=\"\"\n"
               "    value type=NUMERIC span=5+1 pos=5:1:6 source=\"\" target=5:1:6 target-source=\"\"\n"
               "  stmt name=\"b\" span=8+25 pos=8:2:1 source=\"\"\n"
               "    attr key=\"k\" span=12+5 pos=12:2:5 source=\"\"\n"
               "      value type=STRING span=14+3 pos=14:2:7 source=\"\" target=14:2:7 target-source=\"\"\n"
               "    value type=ARRAY span=22+11 pos=22:2:15 source=\"\" target=22:2:15 target-source=\"\"\n"
               "      value type=STRING span=24+3 pos=24:2:17 source=\"\" target=24:2:17 target-source=\"\"\n"
               "      value type=NUMERIC span=29+2 pos=29:2:22 source=\"\" target=5:1:6 target-source=\"\"\n");
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * D02 - a fragment: one value record, offsets relative to the fragment
 * ---------------------------------------------------------------------- */
static void test_d02_positions_mode_fragment(void) {
   scratch_begin();
   scratch_put("f.frag", "[1,\n 22]");
   char args[512];
   snprintf(args, sizeof args, "--positions --fragment %s/f.frag", scratch);
   expect_dump("D02: a fragment", args,
               "anvil-positions 1\n"
               "mode fragment\n"
               "input-bytes 8\n"
               "status ok\n"
               "value type=ARRAY span=0+8 pos=0:1:1 source=\"\" target=0:1:1 target-source=\"\"\n"
               "  value type=NUMERIC span=1+1 pos=1:1:2 source=\"\" target=1:1:2 target-source=\"\"\n"
               "  value type=NUMERIC span=5+2 pos=5:2:2 source=\"\" target=5:2:2 target-source=\"\"\n");
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * D03 - includes and inheritance: a document record per document, an inherited field in the base's source
 * ---------------------------------------------------------------------- */
static void test_d03_positions_mode_includes_and_inheritance(void) {
   scratch_begin();
   scratch_put("root.anvl", "include \"b.anvl\";\nd : base := { y := 2; };\n");
   scratch_put("b.anvl", "base := {\n  x := 1;\n};\n");
   char args[512];
   snprintf(args, sizeof args, "--positions %s/root.anvl", scratch);
   expect_dump("D03: two documents, an inherited field", args,
               "anvil-positions 1\n"
               "mode document\n"
               "input-bytes 43\n"
               "status ok\n"
               "doc 0 path=\"<root>\"\n"
               "  stmt name=\"d\" span=18+23 pos=18:2:1 source=\"\"\n"
               "    value type=OBJECT span=30+11 pos=30:2:13 source=\"\" target=30:2:13 target-source=\"\"\n"
               "      stmt name=\"y\" span=32+6 pos=32:2:15 source=\"\"\n"
               "        value type=NUMERIC span=37+1 pos=37:2:20 source=\"\" target=37:2:20 target-source=\"\"\n"
               "      stmt name=\"x\" span=12+6 pos=12:2:3 source=\"b.anvl\"\n"
               "        value type=NUMERIC span=17+1 pos=17:2:8 source=\"b.anvl\" target=17:2:8 target-source=\"b.anvl\"\n"
               "doc 1 path=\"b.anvl\"\n"
               "  stmt name=\"base\" span=0+21 pos=0:1:1 source=\"b.anvl\"\n"
               "    value type=OBJECT span=8+13 pos=8:1:9 source=\"b.anvl\" target=8:1:9 target-source=\"b.anvl\"\n"
               "      stmt name=\"x\" span=12+6 pos=12:2:3 source=\"b.anvl\"\n"
               "        value type=NUMERIC span=17+1 pos=17:2:8 source=\"b.anvl\" target=17:2:8 target-source=\"b.anvl\"\n");
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * D04 - a document that fails to load prints the error record the plain dump prints, and nothing else
 * ---------------------------------------------------------------------- */
static void test_d04_positions_mode_error(void) {
   scratch_begin();
   scratch_put("bad.anvl", "a := ;\n");
   char args[512];
   snprintf(args, sizeof args, "--positions %s/bad.anvl", scratch);
   int rc = -1;
   char got[2048];
   snprintf(got, sizeof got, "%s", run_dump(args, &rc));
   snprintf(args, sizeof args, "%s/bad.anvl", scratch);
   const char *plain = run_dump(args, &rc);
   const char *error_line = strstr(plain, "error code=");
   TestBit.is_not_null(error_line, "D04: the plain dump has its error record");
   char want[2048];
   snprintf(want, sizeof want, "anvil-positions 1\nmode document\ninput-bytes 7\nstatus error\n%s", error_line ? error_line : "");
   bool same = strcmp(got, want) == 0;
   if (!same) {
      printf("--- want\n%s--- got\n%s---\n", want, got);
   }
   TestBit.is_true(same, "D04: the version, mode, size, status and the same error record");
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * D05 - --positions combines only with --fragment
 * ---------------------------------------------------------------------- */
static void test_d05_positions_mode_usage(void) {
   int rc = -1;
   scratch_begin();
   scratch_put("one.anvl", "a := 1;\n");
   char args[512];
   snprintf(args, sizeof args, "--positions %s/one.anvl", scratch);
   run_dump(args, &rc);
   TestBit.is_equal_int(0, rc, "D05: --positions alone works");
   TestBit.is_true(strncmp(dump_out, "anvil-positions 1\nmode document\n", 32) == 0, "D05: and is the positions format");
   snprintf(args, sizeof args, "--positions --identity %s/one.anvl", scratch);
   run_dump(args, &rc);
   TestBit.is_equal_int(2, rc, "D05: with --identity it is a usage error");
   snprintf(args, sizeof args, "--positions --max-expanded 5 %s/one.anvl", scratch);
   run_dump(args, &rc);
   TestBit.is_equal_int(2, rc, "D05: with --max-expanded too");
   TestBit.is_true(dump_out[0] == '\0', "D05: and prints nothing");
   scratch_end();
}

/* ---------------------------------------------------------------------- *
 * H01 - a source keeps a pointer to the start of its allocation (the head), so a leak check sees the block as reachable
 * ---------------------------------------------------------------------- */
static void test_h01_source_keeps_its_block_start(void) {
   anvl_source src = NULL;
   anvl_err_code err = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, Source.create(&src, &err), "H01: created");
   TestBit.is_equal_int(ANVL_RES_OK, Source.from_buffer(&src, "a := 1;\n", 8, &err), "H01: loaded");
   const char *text = Source.data(src);
   TestBit.is_true(text && src->buffer.block == (void *)anvl_source_head_of(text), "H01: block is the start of the allocation, the head");
   TestBit.is_true(anvl_source_head_of(text)->src == src, "H01: and the head names the source");
   Source.dispose(src);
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
   TestBit.run_ex("S01_statement_spans", NULL, test_s01_statement_spans, th);
   TestBit.run_ex("S02_block_form_and_nested_statement_spans", NULL, test_s02_block_form_and_nested_statement_spans, th);
   TestBit.run_ex("S03_statement_positions", NULL, test_s03_statement_positions, th);
   TestBit.run_ex("S04_statement_bad_arguments", NULL, test_s04_statement_bad_arguments, th);
   TestBit.run_ex("S05_attribute_spans", NULL, test_s05_attribute_spans, th);
   TestBit.run_ex("S06_attribute_positions", NULL, test_s06_attribute_positions, th);
   TestBit.run_ex("S07_document_attribute_spans", NULL, test_s07_document_attribute_spans, th);
   TestBit.run_ex("S08_attribute_value_handle_positions", NULL, test_s08_attribute_value_handle_positions, th);
   TestBit.run_ex("S09_attribute_bad_arguments", NULL, test_s09_attribute_bad_arguments, th);
   TestBit.run_ex("S10_inherited_field_is_where_written", NULL, test_s10_inherited_field_is_where_written, th);
   TestBit.run_ex("C02_included_document_source", NULL, test_c02_included_document_source, th);
   TestBit.run_ex("C03_inherited_field_reports_the_base_document", NULL, test_c03_inherited_field_reports_the_base_document, th);
   TestBit.run_ex("C04_source_buffer_convention", NULL, test_c04_source_buffer_convention, th);
   TestBit.run_ex("T01_reference_site_and_target", NULL, test_t01_reference_site_and_target, th);
   TestBit.run_ex("T02_target_in_another_document", NULL, test_t02_target_in_another_document, th);
   TestBit.run_ex("T03_chain_of_references", NULL, test_t03_chain_of_references, th);
   TestBit.run_ex("T04_unresolved_reference", NULL, test_t04_unresolved_reference, th);
   TestBit.run_ex("T05_non_reference_target_is_the_position", NULL, test_t05_non_reference_target_is_the_position, th);
   TestBit.run_ex("T06_reference_to_collections", NULL, test_t06_reference_to_collections, th);
   TestBit.run_ex("T07_target_bad_arguments", NULL, test_t07_target_bad_arguments, th);
   TestBit.run_ex("D01_positions_mode_lists_every_node", NULL, test_d01_positions_mode_lists_every_node, th);
   TestBit.run_ex("D02_positions_mode_fragment", NULL, test_d02_positions_mode_fragment, th);
   TestBit.run_ex("D03_positions_mode_includes_and_inheritance", NULL, test_d03_positions_mode_includes_and_inheritance, th);
   TestBit.run_ex("D04_positions_mode_error", NULL, test_d04_positions_mode_error, th);
   TestBit.run_ex("D05_positions_mode_usage", NULL, test_d05_positions_mode_usage, th);
   TestBit.run_ex("H01_source_keeps_its_block_start", NULL, test_h01_source_keeps_its_block_start, th);
   return TestBit.report();
}
