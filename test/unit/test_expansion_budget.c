/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_expansion_budget.c - FR-2611-anvl-js-v014-002 (c): the opt-in     *
 * expansion budget (anvil_load_options.max_expanded_nodes).              *
 * ---------------------------------------------------------------------- *
 * The expanded size of a document is the number of value nodes a walker  *
 * visits when every `$` reference is replaced by a copy of the value it   *
 * refers to and every derived statement holds a copy of the fields it     *
 * inherits (docs/language-reference.md, section 12). A load whose option  *
 * is set refuses a document over it with ANVL_ERR_RESOLVER_EXPANSION_LIMIT*
 * (4055). Counting is by memoised DAG counting, never by walking.        *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_schema.h"
#include "anvil_vtable.h"
#include "errors.h"
#include "internal/module.h"
#include "../utilities/helpers.h"
#include "testbit.h"
// ----------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void th(void) {}

#define LIMIT_CODE ((long long)ANVL_ERR_RESOLVER_EXPANSION_LIMIT)

static anvil_document load_with(const char *src, uint64_t budget) {
   anvil_load_options opts = {.size = sizeof opts, .max_expanded_nodes = budget};
   return anvil_load_buffer_ex(src, strlen(src), &opts);
}

/* The specific code of the first error, 0 when the document loaded clean. */
static long long code_of(anvil_document doc) {
   return doc && anvil_has_errors(doc) ? (long long)anvil_error_get_code(anvil_document_get_error(doc)) : 0;
}

/* Loads src under the budget and checks it loads (expect_code 0) or fails with that code. */
static void expect_load(const char *src, uint64_t budget, long long expect_code, const char *what) {
   anvil_document doc = load_with(src, budget);
   TestBit.is_not_null(doc, what);
   TestBit.is_equal_int(expect_code, code_of(doc), what);
   if (doc && expect_code) {
      TestBit.is_equal_int(ANVIL_ERR_RESOLVE, anvil_get_error(doc), what);
   }
   anvil_dispose(doc);
}

/* A document is exactly `size` expanded nodes: it loads at `size` and is refused at `size - 1`. */
static void expect_size(const char *src, uint64_t size, const char *what) {
   expect_load(src, size, 0, what);
   expect_load(src, size + 1000, 0, what);
   if (size > 1) {
      expect_load(src, size - 1, LIMIT_CODE, what);
   }
}

/* w0 := { a := 1; }; w1 := { and := [ $w0, $w0 ]; }; ... wN; where := $wN; Expanded: E(wk) = 2^(k+2) - 2. */
static char *doubling(int n, uint64_t *total) {
   char *s = malloc(64 + (size_t)(n + 1) * 48);
   char *p = s + sprintf(s, "#!aml\nw0 := { a := 1; };\n");
   uint64_t e = 2, sum = 2;
   for (int k = 1; k <= n; k++) {
      p += sprintf(p, "w%d := { and := [ $w%d, $w%d ]; };\n", k, k - 1, k - 1);
      e = e < (UINT64_MAX - 2) / 2 ? 2 * e + 2 : UINT64_MAX;
      sum = sum > UINT64_MAX - e ? UINT64_MAX : sum + e;
   }
   sprintf(p, "where := $w%d;\n", n);
   *total = sum > UINT64_MAX - e ? UINT64_MAX : sum + e;
   return s;
}

/* c0 := { v := 1; }; ck : c(k-1) := { rk := $c(k-1); };  E(ck) = 2^(k+1): the doubling goes through inherited fields. */
static char *inherited_doubling(int n, uint64_t *total) {
   char *s = malloc(64 + (size_t)(n + 1) * 64);
   char *p = s + sprintf(s, "#!aml\nc0 := { v := 1; };\n");
   uint64_t e = 2, sum = 2;
   for (int k = 1; k <= n; k++) {
      p += sprintf(p, "c%d : c%d := { r%d := $c%d; };\n", k, k - 1, k, k - 1);
      e = e <= UINT64_MAX / 2 ? 2 * e : UINT64_MAX;
      sum = sum > UINT64_MAX - e ? UINT64_MAX : sum + e;
   }
   *total = sum;
   return s;
}

static void test_eb01_the_code(void) {
   TestBit.is_equal_int(4055, LIMIT_CODE, "EB01: the code is 4055");
   TestBit.is_equal_str("ANVL_ERR_RESOLVER_EXPANSION_LIMIT", anvl_error_code_name(ANVL_ERR_RESOLVER_EXPANSION_LIMIT), "EB01: the name");
   TestBit.is_equal_str("The document expands to more values than the load option allows",
                        anvl_error_code_message(ANVL_ERR_RESOLVER_EXPANSION_LIMIT), "EB01: the message");
}

static void test_eb02_no_option_no_work(void) {
   uint64_t total;
   char *src = doubling(40, &total);
   anvil_load_options zero = {.size = sizeof zero}, tiny = {.size = sizeof(size_t), .max_expanded_nodes = 1},
                      empty = {0};
   const anvil_load_options *variants[] = {NULL, &zero, &tiny, &empty};
   for (size_t i = 0; i < 4; i++) {
      anvl_expansion_last_work = 0;
      anvil_document doc = anvil_load_buffer_ex(src, strlen(src), variants[i]);
      TestBit.is_not_null(doc, "EB02: loads");
      TestBit.is_false(anvil_has_errors(doc), "EB02: no error without a limit, also at depth 40");
      TestBit.is_equal_int(0, (long long)anvl_expansion_last_work, "EB02: nothing was counted without a limit");
      anvil_dispose(doc);
   }
   anvl_expansion_last_work = 0;
   anvil_document plain = anvil_load_buffer(src, strlen(src));
   TestBit.is_false(anvil_has_errors(plain), "EB02: anvil_load_buffer is unchanged");
   TestBit.is_equal_int(0, (long long)anvl_expansion_last_work, "EB02: anvil_load_buffer counts nothing");
   anvil_dispose(plain);
   anvl_expansion_last_work = 0;
   anvil_document limited = load_with(src, 1);
   TestBit.is_true(anvl_expansion_last_work > 0, "EB02: a limit makes the resolver count");
   anvil_dispose(limited);
   free(src);
}

static void test_eb03_the_doubling_shape(void) {
   for (int n = 10; n <= 40; n += 10) {
      uint64_t total;
      char *src = doubling(n, &total);
      char what[64];
      snprintf(what, sizeof what, "EB03: doubling depth %d", n);
      TestBit.is_equal_int((long long)((1ull << (n + 3)) - 4 - 2 * (n + 1) + (1ull << (n + 2)) - 2), (long long)total, "EB03: the closed form");
      expect_size(src, total, what);
      expect_load(src, 100, LIMIT_CODE, what);
      free(src);
   }
}

static void test_eb04_what_counts(void) {
   expect_size("a := 1;", 1, "EB04: a number");
   expect_size("a := \"s\";", 1, "EB04: a string");
   expect_size("a := null;", 1, "EB04: null");
   expect_size("a := [1, 2, 3];", 4, "EB04: an array counts itself and its elements");
   expect_size("a := (1, 2);", 3, "EB04: a tuple");
   expect_size("a := { x := 1; y := [1, 2]; };", 5, "EB04: an object counts its values, not its field names");
   expect_size("a { x := 1; };", 2, "EB04: block form");
   expect_size("a := [ [1], [2, 3] ];", 6, "EB04: nesting");
   expect_size("a := 1; b := [ 1, 2 ];", 4, "EB04: every statement counts");
   expect_size("a := [1, 2]; b := $a;", 6, "EB04: a reference counts as its target, not as itself");
   expect_size("a := [1, 2]; b := [ $a, $a, 7 ];", 11, "EB04: a container of references");
   expect_size("a := { x := 1; }; b := $a; c := $b;", 6, "EB04: a chain of references");
   expect_size("b := $a; a := [1];", 4, "EB04: a forward reference");
   expect_size("b := $missing;", 1, "EB04: an unresolved reference counts as one value");
   expect_size("a := [ $nope, $nope ];", 3, "EB04: unresolved references in a container");
   expect_size("a := $b; b := $a;", 2, "EB04: a plain reference chain cycle stays unresolved and counts one each");
}

static void test_eb05_inherited_fields_multiply(void) {
   expect_size("base := { x := 1; y := [1, 2]; };\nd : base := { z := 3; };", 11, "EB05: a derived statement counts its inherited fields");
   expect_size("base := { x := 1; y := [1, 2]; };\nd : base := { x := 9; };", 10, "EB05: an overridden field counts once");
   expect_size("a := { v := 1; }; b : a := { w := 2; }; c : b := { z := 3; };", 9, "EB05: a chain of bases");
   expect_size("t := [1, 2]; base := { r := $t; }; d : base := { z := 1; };", 12, "EB05: an inherited reference expands in the derived statement");
   for (int n = 10; n <= 40; n += 10) {
      uint64_t total;
      char *src = inherited_doubling(n, &total);
      char what[64];
      snprintf(what, sizeof what, "EB05: inherited doubling depth %d", n);
      TestBit.is_equal_int((long long)((1ull << (n + 2)) - 2), (long long)total, "EB05: the closed form");
      expect_size(src, total, what);
      free(src);
   }
}

static void test_eb06_saturation(void) {
   int depths[] = {61, 62, 64, 100, 300};
   for (size_t i = 0; i < 5; i++) {
      uint64_t total;
      char *src = doubling(depths[i], &total);
      char what[64];
      snprintf(what, sizeof what, "EB06: depth %d", depths[i]);
      expect_load(src, UINT64_MAX, LIMIT_CODE, what);
      expect_load(src, 1ull << 62, LIMIT_CODE, what);
      free(src);
      src = inherited_doubling(depths[i], &total);
      expect_load(src, UINT64_MAX, depths[i] >= 63 ? LIMIT_CODE : 0, what);
      free(src);
   }
}

static void test_eb07_a_cycle_wins(void) {
   uint64_t total;
   char *big = doubling(20, &total);
   char *src = malloc(strlen(big) + 128);
   sprintf(src, "%sloop := { x := $loop; };\n", big);
   expect_load(src, 1, 4054, "EB07: a cycle after an over-budget statement is 4054");
   sprintf(src, "loop := { x := $loop; };\n%s", big + 6);
   expect_load(src, 1, 4054, "EB07: a cycle before it is 4054");
   expect_load("b := { x := $d; }; d : b := { y := 1; };", 1, 4054, "EB07: a cycle through an inherited field is 4054");
   expect_load("a := { x := $b; }; b := { y := $a; }; c := [1, 2, 3];", 2, 4054, "EB07: two statements that refer to each other");
   expect_load(big, 1, LIMIT_CODE, "EB07: the same document without the cycle is the limit");
   free(src);
   free(big);
}

static void expect_position(const char *src, uint64_t budget, size_t line, size_t col, const char *what) {
   anvil_document doc = load_with(src, budget);
   anvil_error err = doc ? anvil_document_get_error(doc) : NULL;
   TestBit.is_not_null(err, what);
   if (err) {
      TestBit.is_equal_int(LIMIT_CODE, (long long)anvil_error_get_code(err), what);
      TestBit.is_equal_int((long long)line, (long long)anvil_error_get_line(err), what);
      TestBit.is_equal_int((long long)col, (long long)anvil_error_get_column(err), what);
   }
   anvil_dispose(doc);
}

static void test_eb08_position(void) {
   const char *three = "a := 1;\nb := [1, 2, 3];\nc := 1;\n";
   expect_position(three, 3, 2, 1, "EB08: the statement that takes the running total over");
   expect_position(three, 5, 3, 1, "EB08: the last statement");
   expect_position(three, 1, 2, 1, "EB08: the first statement alone is within it");
   expect_position("a := 1;\n  b := [1, 2, 3, 4];\n", 2, 2, 3, "EB08: column of the statement");
   uint64_t total;
   char *src = doubling(20, &total);
   expect_position(src, 100, 6, 1, "EB08: doubling, w4 takes the total from 52 to 114");
   expect_position(src, total - 1, 23, 1, "EB08: doubling, only the last reference takes it over");
   free(src);
}

static char *dir_with(const char *root, const char *child) {
   char *dir = strdup("/tmp/anvl-eb-XXXXXX");
   TestBit.is_not_null(mkdtemp(dir), "EB09: a scratch directory");
   char path[256];
   const char *names[] = {"root.anvl", "child.anvl"};
   const char *texts[] = {root, child};
   for (int i = 0; i < 2; i++) {
      snprintf(path, sizeof path, "%s/%s", dir, names[i]);
      FILE *f = fopen(path, "wb");
      if (f) {
         fputs(texts[i], f);
         fclose(f);
      }
   }
   return dir;
}

static void remove_dir(char *dir) {
   char path[256];
   snprintf(path, sizeof path, "%s/root.anvl", dir);
   remove(path);
   snprintf(path, sizeof path, "%s/child.anvl", dir);
   remove(path);
   rmdir(dir);
   free(dir);
}

static void test_eb09_across_includes(void) {
   char *dir = dir_with("#!aml\ninclude \"child.anvl\";\nr := $c;\n", "c := [1, 2, 3];\n");
   char path[256];
   snprintf(path, sizeof path, "%s/root.anvl", dir);
   anvil_load_options opts = {.size = sizeof opts, .max_expanded_nodes = 8};
   anvil_document doc = anvil_load_ex(path, &opts);
   TestBit.is_not_null(doc, "EB09: loads");
   TestBit.is_false(anvil_has_errors(doc), "EB09: a reference into an included document counts: 4 + 4 = 8 fits 8");
   anvil_dispose(doc);
   opts.max_expanded_nodes = 7;
   doc = anvil_load_ex(path, &opts);
   anvil_error err = doc ? anvil_document_get_error(doc) : NULL;
   TestBit.is_not_null(err, "EB09: 7 is over");
   if (err) {
      char source[256] = {0};
      TestBit.is_equal_int(LIMIT_CODE, (long long)anvil_error_get_code(err), "EB09: the code");
      anvil_error_get_source(err, source, sizeof source);
      char want[256];
      snprintf(want, sizeof want, "%s/child.anvl", dir);
      TestBit.is_equal_str(want, source, "EB09: the included document holds the statement that takes it over");
      TestBit.is_equal_int(1, (long long)anvil_error_get_line(err), "EB09: its line");
   }
   anvil_dispose(doc);
   doc = anvil_load_ex(path, NULL);
   TestBit.is_false(anvil_has_errors(doc), "EB09: no options");
   anvil_dispose(doc);
   remove_dir(dir);
}

static void test_eb10_schema_documents(void) {
   const char *path = fixture_path("schema_basic.anvl");
   anvil_load_options opts = {.size = sizeof opts, .max_expanded_nodes = 16};
   anvil_document doc = anvil_load_ex(path, &opts);
   TestBit.is_false(anvil_has_errors(doc), "EB10: the schema document is 16 nodes");
   anvil_schema schema = anvil_schema_load(doc);
   TestBit.is_not_null(schema, "EB10: and still loads as a schema");
   anvil_schema_dispose(schema);
   anvil_dispose(doc);
   opts.max_expanded_nodes = 15;
   doc = anvil_load_ex(path, &opts);
   TestBit.is_equal_int(LIMIT_CODE, code_of(doc), "EB10: one less is refused");
   anvil_dispose(doc);
}

static void test_eb11_fragments_have_no_references(void) {
   anvil_document frag = anvil_parse_value_fragment("[ 1, 2, 3 ]", 11);
   TestBit.is_false(anvil_has_errors(frag), "EB11: a fragment parses as before");
   anvil_dispose(frag);
   frag = anvil_parse_value_fragment("[ $a, $a ]", 10);
   TestBit.is_equal_int(ANVL_ERR_PARSER_VARREF_NOT_ALLOWED_IN_FRAGMENT, code_of(frag), "EB11: a reference in a fragment is still refused");
   anvil_dispose(frag);
}

static void test_eb12_the_options_struct_grows(void) {
   anvil_load_options old_caller = {.size = offsetof(anvil_load_options, max_expanded_nodes), .max_expanded_nodes = 1};
   anvil_document doc = anvil_load_buffer_ex("a := [1, 2, 3];", 15, &old_caller);
   TestBit.is_false(anvil_has_errors(doc), "EB12: a caller compiled without the member never sets a limit");
   anvil_dispose(doc);
   anvil_load_options newer = {.size = sizeof(anvil_load_options) + 64, .max_expanded_nodes = 3};
   doc = anvil_load_buffer_ex("a := [1, 2, 3];", 15, &newer);
   TestBit.is_equal_int(LIMIT_CODE, code_of(doc), "EB12: a caller with a larger struct is read up to what is known");
   anvil_dispose(doc);
}

static void test_eb13_through_the_vtable(void) {
   anvil_load_options opts = {.size = sizeof opts, .max_expanded_nodes = 3};
   anvil_document doc = Anvil.load_buffer_ex("a := [1, 2, 3];", 15, &opts);
   TestBit.is_equal_int(LIMIT_CODE, code_of(doc), "EB13: Anvil.load_buffer_ex");
   Anvil.dispose(doc);
   TestBit.is_true(Anvil.load_ex == anvil_load_ex && Anvil.load_buffer_ex == anvil_load_buffer_ex, "EB13: the vtable slots are the flat functions");
}

static void test_eb14_counting_is_linear(void) {
   uint64_t total;
   char *src = doubling(40, &total);
   anvl_expansion_last_work = 0;
   anvil_dispose(load_with(src, 1));
   TestBit.is_true(anvl_expansion_last_work > 0 && anvl_expansion_last_work < 1000, "EB14: depth 40 is counted in a few hundred steps, not 2^42");
   free(src);
   /* one base with a field of 1000 elements, 200 statements derived from it: the field is counted once, not 200 times */
   size_t cap = 1000 * 3 + 200 * 40 + 100;
   char *big = malloc(cap), *p = big + sprintf(big, "#!aml\nbase := { big := [");
   for (int i = 0; i < 1000; i++) {
      p += sprintf(p, "1, ");
   }
   p += sprintf(p, "2]; };\n");
   for (int i = 0; i < 200; i++) {
      p += sprintf(p, "d%d : base := { z%d := 1; };\n", i, i);
   }
   anvl_expansion_last_work = 0;
   anvil_document doc = load_with(big, UINT64_MAX / 2);
   TestBit.is_false(anvil_has_errors(doc), "EB14: loads");
   TestBit.is_true(anvl_expansion_last_work > 0 && anvl_expansion_last_work < 6000, "EB14: an inherited field is counted once, not once per derived statement");
   anvil_dispose(doc);
   free(big);
}

int main(void) {
   TestBit.run_ex("EB01_the_code", NULL, test_eb01_the_code, th);
   TestBit.run_ex("EB02_no_option_no_work", NULL, test_eb02_no_option_no_work, th);
   TestBit.run_ex("EB03_the_doubling_shape", NULL, test_eb03_the_doubling_shape, th);
   TestBit.run_ex("EB04_what_counts", NULL, test_eb04_what_counts, th);
   TestBit.run_ex("EB05_inherited_fields_multiply", NULL, test_eb05_inherited_fields_multiply, th);
   TestBit.run_ex("EB06_saturation", NULL, test_eb06_saturation, th);
   TestBit.run_ex("EB07_a_cycle_wins", NULL, test_eb07_a_cycle_wins, th);
   TestBit.run_ex("EB08_position", NULL, test_eb08_position, th);
   TestBit.run_ex("EB09_across_includes", NULL, test_eb09_across_includes, th);
   TestBit.run_ex("EB10_schema_documents", NULL, test_eb10_schema_documents, th);
   TestBit.run_ex("EB11_fragments_have_no_references", NULL, test_eb11_fragments_have_no_references, th);
   TestBit.run_ex("EB12_the_options_struct_grows", NULL, test_eb12_the_options_struct_grows, th);
   TestBit.run_ex("EB13_through_the_vtable", NULL, test_eb13_through_the_vtable, th);
   TestBit.run_ex("EB14_counting_is_linear", NULL, test_eb14_counting_is_linear, th);
   return TestBit.report();
}
