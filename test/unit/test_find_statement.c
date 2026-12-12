/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_find_statement.c - BR-2612-anvl-api-001: anvil_document_find_     *
 * statement answers NULL for every name when the load failed, whatever   *
 * the phase (the header's contract), and is unchanged on a successful    *
 * load. The statements captured before the error stay available through  *
 * anvil_document_get_statements.                                         *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "errors.h"
#include "testbit.h"
// ----------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void th(void) {}

static size_t count_statements(anvil_document d) {
   anvil_statement_iterator it = anvil_document_get_statements(d);
   size_t n = 0;
   anvil_statement s;
   while (it && anvil_statement_iterator_next(it, &s)) {
      n++;
   }
   anvil_statement_iterator_dispose(it);
   return n;
}

/* Loads src, checks it failed with `code`, and that every name finds nothing. */
static void expect_nothing(const char *src, long long code, const char *const *names, const char *what) {
   anvil_document d = anvil_load_buffer(src, strlen(src));
   TestBit.is_true(anvil_has_errors(d), what);
   TestBit.is_equal_int(code, (long long)anvil_error_get_code(anvil_document_get_error(d)), what);
   for (; *names; names++) {
      TestBit.is_null(anvil_document_find_statement(d, *names), *names);
   }
   anvil_dispose(d);
}

static void test_fs01_resolver_failures(void) {
   const char *ab[] = {"a", "b", "c", "d", NULL};
   expect_nothing("a := $x;\nb := 1;\nc : nobase := { q := 1; };\nd := 2;\n", ANVL_ERR_RESOLVER_MISSING_BASE, ab, "4051");
   expect_nothing("a := { x := $c; };\nb : a := { y := 1; };\nc := { z := $b; };\nd := 4;\n", ANVL_ERR_RESOLVER_REFERENCE_CYCLE, ab, "4054");
   expect_nothing("a := 1;\nb : a := { q := 1; };\nc := 3;\n", ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT, ab, "4020");
   anvil_load_options o = {.size = sizeof o, .max_expanded_nodes = 3};
   const char *src = "b := $a;\na := [1];\nc := 2;\n";
   anvil_document d = anvil_load_buffer_ex(src, strlen(src), &o);
   TestBit.is_equal_int(ANVL_ERR_RESOLVER_EXPANSION_LIMIT, (long long)anvil_error_get_code(anvil_document_get_error(d)), "4055");
   for (const char **n = ab; *n; n++) {
      TestBit.is_null(anvil_document_find_statement(d, *n), *n);
   }
   TestBit.is_equal_int(3, (long long)count_statements(d), "4055: the statements stay available");
   anvil_dispose(d);
}

/* FS06 pins 4050 (an inheritance cycle) and 4052 (a base that is an anonymous block): the fix covers them, so these pass as soon as they exist */
static void test_fs06_inheritance_failures(void) {
   const char *ab[] = {"a", "b", "c", NULL};
   expect_nothing("a : b := { x := 1; };\nb : a := { y := 1; };\nc := 3;\n", ANVL_ERR_RESOLVER_CYCLE_DETECTED, ab, "4050");
   expect_nothing("a : a := { x := 1; };\nc := 3;\n", ANVL_ERR_RESOLVER_CYCLE_DETECTED, ab, "4050 self");
   expect_nothing("a { x := 1; };\nb : a := { y := 2; };\nc := 3;\n", ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS, ab, "4052");
}

static void test_fs02_duplicate_name(void) {
   /* before the duplicate, the duplicate itself, and after it: nothing */
   const char *names[] = {"a", "b", "c", NULL};
   expect_nothing("a := 1;\nb := 2;\na := 3;\nc := 4;\n", ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER, names, "4053");
   anvil_document d = anvil_load_buffer("a := 1;\nb := 2;\na := 3;\nc := 4;\n", 32);
   TestBit.is_equal_int(4, (long long)count_statements(d), "4053: the statements stay available");
   anvil_dispose(d);
}

static void test_fs03_parse_failure(void) {
   const char *names[] = {"x", "y", "z", NULL};
   expect_nothing("x := 1;\ny := 2;\nz := 3 3;\n", ANVL_ERR_PARSER_UNTERMINATED_STATEMENT, names, "syntax");
   expect_nothing("x := 1;\n}\ny := 2;\n", ANVL_ERR_PARSER_EXPECTED_IDENTIFIER, names, "unexpected }");
}

static void put(const char *dir, const char *name, const char *text) {
   char p[600];
   snprintf(p, sizeof p, "%s/%s", dir, name);
   FILE *f = fopen(p, "w");
   fputs(text, f);
   fclose(f);
}

static void test_fs04_include_failure_and_child_handles(void) {
   char dir[] = "/tmp/anvl_find_XXXXXX";
   TestBit.is_not_null(mkdtemp(dir), "tmp dir");
   put(dir, "leaf.anvl", "k := 1;\n");
   put(dir, "bad.anvl", "p := 1;\nq := 2 2;\n");
   put(dir, "missing.anvl", "include \"leaf.anvl\";\ninclude \"nope.anvl\";\nx := 1;\n");
   put(dir, "failchild.anvl", "include \"leaf.anvl\";\ninclude \"bad.anvl\";\nx := 1;\n");
   put(dir, "dup.anvl", "include \"leaf.anvl\";\nx := 1;\nx := 2;\ny := 3;\n");
   char path[640];
   /* a resolver failure with an include: the child's handle finds nothing either (the context-wide map is not consulted) */
   snprintf(path, sizeof path, "%s/dup.anvl", dir);
   anvil_document r = anvil_load(path);
   TestBit.is_true(anvil_has_errors(r), "resolver failure with an include");
   anvil_document_iterator ri = anvil_document_get_includes(r);
   anvil_document rc;
   TestBit.is_true(anvil_document_iterator_next(ri, &rc), "leaf resolved");
   TestBit.is_null(anvil_document_find_statement(rc, "k"), "resolver failure: child handle k");
   TestBit.is_null(anvil_document_find_statement(rc, "x"), "resolver failure: child handle x");
   TestBit.is_null(anvil_document_find_statement(r, "k"), "resolver failure: root k");
   anvil_dispose(rc);
   anvil_document_iterator_dispose(ri);
   anvil_dispose(r);
   /* an include failure (header phase) */
   snprintf(path, sizeof path, "%s/missing.anvl", dir);
   anvil_document d = anvil_load(path);
   TestBit.is_true(anvil_has_errors(d), "include failure");
   TestBit.is_null(anvil_document_find_statement(d, "x"), "include failure: x");
   TestBit.is_null(anvil_document_find_statement(d, "k"), "include failure: k");
   /* the handle of an include resolved before the failure looks in the same context */
   anvil_document_iterator di = anvil_document_get_includes(d);
   anvil_document c;
   TestBit.is_true(anvil_document_iterator_next(di, &c), "leaf resolved");
   TestBit.is_null(anvil_document_find_statement(c, "k"), "include failure: child handle");
   anvil_dispose(c);
   anvil_document_iterator_dispose(di);
   anvil_dispose(d);
   /* a failing child: the root and both children answer nothing */
   snprintf(path, sizeof path, "%s/failchild.anvl", dir);
   d = anvil_load(path);
   TestBit.is_true(anvil_has_errors(d), "failing child");
   TestBit.is_null(anvil_document_find_statement(d, "x"), "failing child: x");
   di = anvil_document_get_includes(d);
   int n = 0;
   while (anvil_document_iterator_next(di, &c)) {
      n++;
      TestBit.is_false(anvil_has_errors(c), "child handle reports no error itself");
      TestBit.is_null(anvil_document_find_statement(c, "k"), "failing child: child handle k");
      TestBit.is_null(anvil_document_find_statement(c, "p"), "failing child: child handle p");
      TestBit.is_null(anvil_document_find_statement(c, "x"), "failing child: child handle x");
      anvil_dispose(c);
   }
   TestBit.is_equal_int(2, n, "two children");
   anvil_document_iterator_dispose(di);
   TestBit.is_equal_int(1, (long long)count_statements(d), "the root's statements stay available");
   anvil_dispose(d);
   const char *files[] = {"leaf.anvl", "bad.anvl", "missing.anvl", "failchild.anvl", "dup.anvl", NULL};
   for (const char **f = files; *f; f++) {
      snprintf(path, sizeof path, "%s/%s", dir, *f);
      unlink(path);
   }
   rmdir(dir);
}

static void test_fs05_successful_loads_unchanged(void) {
   const char *src = "a := 1;\nb := { q := 2; };\n";
   anvil_document d = anvil_load_buffer(src, strlen(src));
   TestBit.is_false(anvil_has_errors(d), "loads");
   TestBit.is_not_null(anvil_document_find_statement(d, "a"), "a");
   TestBit.is_not_null(anvil_document_find_statement(d, "b"), "b");
   TestBit.is_null(anvil_document_find_statement(d, "zz"), "unknown name");
   TestBit.is_null(anvil_document_find_statement(d, NULL), "NULL name");
   anvil_dispose(d);
   char dir[] = "/tmp/anvl_find_XXXXXX";
   TestBit.is_not_null(mkdtemp(dir), "tmp dir");
   put(dir, "leaf.anvl", "k := 1;\n");
   put(dir, "root.anvl", "include \"leaf.anvl\";\nx := 1;\n");
   char path[640];
   snprintf(path, sizeof path, "%s/root.anvl", dir);
   d = anvil_load(path);
   TestBit.is_false(anvil_has_errors(d), "include loads");
   anvil_document_iterator di = anvil_document_get_includes(d);
   anvil_document c;
   TestBit.is_true(anvil_document_iterator_next(di, &c), "child");
   TestBit.is_not_null(anvil_document_find_statement(c, "k"), "child handle finds its own");
   TestBit.is_not_null(anvil_document_find_statement(c, "x"), "context-wide lookup from a child handle is unchanged");
   anvil_dispose(c);
   anvil_document_iterator_dispose(di);
   anvil_dispose(d);
   snprintf(path, sizeof path, "%s/root.anvl", dir);
   unlink(path);
   snprintf(path, sizeof path, "%s/leaf.anvl", dir);
   unlink(path);
   rmdir(dir);
}

int main(void) {
   TestBit.run_ex("FS01_resolver_failures", NULL, test_fs01_resolver_failures, th);
   TestBit.run_ex("FS06_inheritance_failures_4050_4052", NULL, test_fs06_inheritance_failures, th);
   TestBit.run_ex("FS02_duplicate_name", NULL, test_fs02_duplicate_name, th);
   TestBit.run_ex("FS03_parse_failure", NULL, test_fs03_parse_failure, th);
   TestBit.run_ex("FS04_include_failure_and_child_handles", NULL, test_fs04_include_failure_and_child_handles, th);
   TestBit.run_ex("FS05_successful_loads_unchanged", NULL, test_fs05_successful_loads_unchanged, th);
   return TestBit.report();
}
