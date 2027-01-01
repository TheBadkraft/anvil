/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_statement_form.c - FR-2612-anvl-api-008: a reader sees a          *
 * statement's form (anvil_statement_get_form) and the name of its base   *
 * as written (anvil_statement_get_base, _base_span, _base_position).     *
 * ---------------------------------------------------------------------- */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "internal/module.h"
#include "internal/source.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <sigma/farray.h>
#include <stdio.h>
#include <string.h>

static void th(void) { (void)reset_context_spec_defaults(NULL); }

static anvil_document load(const char *src) {
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   TestBit.is_not_null(doc, "the document loads");
   TestBit.is_false(anvil_has_errors(doc), "without errors");
   return doc;
}

static anvil_statement stmt_of(anvil_document doc, const char *name) {
   anvil_statement s = anvil_document_find_statement(doc, name);
   TestBit.is_not_null(s, name);
   return s;
}

static void expect_form(anvil_statement s, anvil_statement_form want, const char *what) {
   TestBit.is_equal_int(want, anvil_statement_get_form(s), what);
   TestBit.is_equal_int(want, Statement.get_form(s), what);
}

static void expect_base(anvil_statement s, const char *want, const char *what) {
   char name[64] = "junk";
   TestBit.is_equal_int((long long)strlen(want), (long long)anvil_statement_get_base(s, name, sizeof name), what);
   TestBit.is_equal_str(want, name, what);
}

static const char *SRC = "#!aml\n"
                         "a := { x := 1; in { y := 2; }; };\n"
                         "blk { z := 1; };\n"
                         "b : a := { o := 3; };\n"
                         "c : a { q := 4; };\n"
                         "s := 5;\n";

static void test_f01_assign_and_block(void) {
   anvil_document doc = load(SRC);
   expect_form(stmt_of(doc, "a"), ANVIL_STATEMENT_ASSIGN, "an object value is the assign form");
   expect_form(stmt_of(doc, "blk"), ANVIL_STATEMENT_OBJECT_BLOCK, "a block");
   expect_form(stmt_of(doc, "s"), ANVIL_STATEMENT_ASSIGN, "a scalar");
   anvil_value a = anvil_statement_get_value(stmt_of(doc, "a"));
   expect_form(anvil_value_find_statement(a, "x"), ANVIL_STATEMENT_ASSIGN, "nested assign");
   expect_form(anvil_value_find_statement(a, "in"), ANVIL_STATEMENT_OBJECT_BLOCK, "nested block");
   expect_form(NULL, ANVIL_STATEMENT_NONE, "NULL");
   anvil_dispose(doc);
}

static void test_f02_based_and_inherited(void) {
   anvil_document doc = load(SRC);
   expect_form(stmt_of(doc, "b"), ANVIL_STATEMENT_ASSIGN, "a based assign");
   expect_form(stmt_of(doc, "c"), ANVIL_STATEMENT_OBJECT_BLOCK, "a based block");
   anvil_value b = anvil_statement_get_value(stmt_of(doc, "b"));
   expect_form(anvil_value_find_statement(b, "in"), ANVIL_STATEMENT_OBJECT_BLOCK, "an inherited block keeps its form");
   expect_form(anvil_value_find_statement(b, "x"), ANVIL_STATEMENT_ASSIGN, "an inherited assign keeps its form");
   anvil_dispose(doc);
}

// AnvilScript is refused on a public load, so the function statement is read as the gate tests read it.
static void test_f03_function_is_its_own_form(void) {
   const char *text = "#!asl\nfn (a) => { return a; };\nx := 1;\n";
   module_context ctx = NULL;
   module_document doc = NULL;
   anvl_err_code err = ANVL_ERR_NONE;
   bool ok = ANVL_RES_OK == mod_ctx_initialize(NULL, &ctx, &err) && ANVL_RES_OK == doc_initialize(&doc, &err) &&
             ANVL_RES_OK == doc_load_source(doc, ANVL_SOURCE_FROM_BUFFER, text, strlen(text), &err) &&
             ANVL_RES_OK == mod_ctx_register_doc(ctx, doc, "<buffer>", &err);
   if (ok) {
      ctx->allow_script = true;
      ok = ANVL_RES_OK == doc_scan_header(doc, &err) &&
           ANVL_RES_OK == mod_ctx_create_arena(ctx, mod_ctx_arena_size_hint(strlen(text)), &err) &&
           ANVL_RES_OK == doc_parse_body(doc, &err);
   }
   TestBit.is_true(ok, "the script parses");
   anvl_statement fn = NULL, x = NULL;
   if (ok) {
      FArray.get(doc->body, 0, sizeof(anvl_statement), (object *)&fn);
      FArray.get(doc->body, 1, sizeof(anvl_statement), (object *)&x);
   }
   expect_form((anvil_statement)fn, ANVIL_STATEMENT_FUNCTION, "a function is reported as one");
   expect_form((anvil_statement)x, ANVIL_STATEMENT_ASSIGN, "its neighbour is not");
   expect_base((anvil_statement)fn, "", "a function has no base");
   mod_ctx_dispose(ctx);
}

static void test_b01_base_as_written(void) {
   anvil_document doc = load(SRC);
   expect_base(stmt_of(doc, "b"), "a", "assign form");
   expect_base(stmt_of(doc, "c"), "a", "block form");
   expect_base(stmt_of(doc, "a"), "", "none");
   expect_base(NULL, "", "NULL");
   char name[64] = "";
   TestBit.is_equal_int(1, (long long)Statement.get_base(stmt_of(doc, "b"), name, sizeof name), "through the vtable");
   anvil_dispose(doc);
}

static void test_b02_base_buffer_sizing(void) {
   anvil_document doc = load("#!aml\nlong_base_name := { x := 1; };\nb : long_base_name := { y := 1; };\n");
   anvil_statement b = stmt_of(doc, "b");
   TestBit.is_equal_int(14, (long long)anvil_statement_get_base(b, NULL, 0), "length query");
   char small[5] = "????";
   TestBit.is_equal_int(14, (long long)anvil_statement_get_base(b, small, sizeof small), "full length");
   TestBit.is_equal_str("long", small, "truncated");
   anvil_dispose(doc);
}

// A nearer name is not what is written; a failed load still shows what was written.
static void test_b03_as_written_even_when_missing(void) {
   const char *src = "#!aml\nb : nowhere := { y := 1; };\n";
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   TestBit.is_true(anvil_has_errors(doc), "a missing base");
   anvil_statement_iterator it = anvil_document_get_statements(doc);
   anvil_statement s = NULL;
   TestBit.is_true(it && anvil_statement_iterator_next(it, &s), "the statement is captured");
   expect_base(s, "nowhere", "the base as written");
   anvil_statement_iterator_dispose(it);
   anvil_dispose(doc);
}

static void test_b04_base_span_and_position(void) {
   anvil_document doc = load("#!aml\na := { x := 1; };\n  b  :  a  := { y := 1; };\n");
   anvil_statement b = stmt_of(doc, "b");
   size_t off = 99, len = 99, line = 0, col = 0, pos = 0;
   TestBit.is_true(anvil_statement_get_base_span(b, &off, &len), "span");
   TestBit.is_equal_int(1, (long long)len, "the name only");
   TestBit.is_equal_int(32, (long long)off, "its offset");
   TestBit.is_true(Statement.get_base_position(b, &pos, &line, &col), "position");
   TestBit.is_equal_int(32, (long long)pos, "the same offset");
   TestBit.is_equal_int(3, (long long)line, "line");
   TestBit.is_equal_int(9, (long long)col, "column");
   TestBit.is_true(Statement.get_base_span(b, NULL, NULL), "NULL outputs");
   TestBit.is_false(anvil_statement_get_base_span(stmt_of(doc, "a"), &off, &len), "no base: false");
   TestBit.is_false(anvil_statement_get_base_position(NULL, &pos, &line, &col), "NULL: false");
   anvil_dispose(doc);
}

int main(void) {
   TestBit.run_ex("F01_assign_and_block", NULL, test_f01_assign_and_block, th);
   TestBit.run_ex("F02_based_and_inherited", NULL, test_f02_based_and_inherited, th);
   TestBit.run_ex("F03_function_is_its_own_form", NULL, test_f03_function_is_its_own_form, th);
   TestBit.run_ex("B01_base_as_written", NULL, test_b01_base_as_written, th);
   TestBit.run_ex("B02_base_buffer_sizing", NULL, test_b02_base_buffer_sizing, th);
   TestBit.run_ex("B03_as_written_even_when_missing", NULL, test_b03_as_written_even_when_missing, th);
   TestBit.run_ex("B04_base_span_and_position", NULL, test_b04_base_span_and_position, th);
   return TestBit.report();
}
