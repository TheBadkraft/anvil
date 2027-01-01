/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_attr_inherit.c - FR-2612-anvl-spec-007: a based statement         *
 * inherits its base's attributes (Part I 9.1, 9.3, 9.4), and the reader  *
 * says which statement writes each (anvil_statement_get_attribute_from). *
 * ---------------------------------------------------------------------- */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "internal/members.h"
#include "internal/module.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void th(void) { (void)reset_context_spec_defaults(NULL); }

/* ---------------------------------------------------------------------- *
 * Helpers
 * ---------------------------------------------------------------------- */
typedef struct {
   char *p;
   size_t len, cap;
} text;

static void put(text *t, const char *fmt, ...) {
   va_list ap;
   for (;;) {
      va_start(ap, fmt);
      int n = vsnprintf(t->p + t->len, t->cap - t->len, fmt, ap);
      va_end(ap);
      if ((size_t)n < t->cap - t->len) {
         t->len += (size_t)n;
         return;
      }
      t->cap = t->cap * 2 + (size_t)n + 64;
      t->p = realloc(t->p, t->cap);
      if (!t->p) {
         abort();
      }
   }
}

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

// The attributes of `s` by index: "k=2,n,m" (with `from`: "m<a" for an inherited one).
static const char *render(anvil_statement s, bool from) {
   static char out[4096];
   size_t at = 0, n = anvil_statement_get_attribute_count(s);
   out[0] = '\0';
   for (size_t i = 0; i < n && at + 200 < sizeof out; i++) {
      anvil_attribute a = anvil_statement_get_attribute(s, i);
      char key[64] = "?", val[64] = "", who[64] = "";
      anvil_attribute_get_key(a, key, sizeof key);
      size_t vlen = anvil_attribute_get_value(a, val, sizeof val);
      size_t wlen = from ? anvil_statement_get_attribute_from(s, a, who, sizeof who) : 0;
      at += (size_t)snprintf(out + at, sizeof out - at, "%s%s%s%s%s%s", i ? "," : "", key, vlen ? "=" : "",
                             vlen ? val : "", wlen ? "<" : "", wlen ? who : "");
   }
   return out;
}

static void expect(anvil_document doc, const char *name, const char *attrs, bool from) {
   TestBit.is_equal_str(attrs, render(stmt_of(doc, name), from), name);
}

// The value text of the attribute found by name; "-" when there is none.
static const char *found(anvil_statement s, const char *key) {
   static char val[64];
   anvil_attribute a = anvil_statement_find_attribute(s, key);
   if (!a) {
      return "-";
   }
   val[0] = '\0';
   anvil_attribute_get_value(a, val, sizeof val);
   return val;
}

/* Two files: main includes base. */
typedef struct {
   char dir[64], main[96], base[96];
} tree;

static bool write_file(const char *path, const char *s) {
   FILE *f = fopen(path, "wb");
   if (!f) {
      return false;
   }
   fputs(s, f);
   return fclose(f) == 0;
}

static anvil_document load_tree(tree *t, const char *base, const char *main_text) {
   snprintf(t->dir, sizeof t->dir, "/tmp/anvl_attr_XXXXXX");
   TestBit.is_not_null(mkdtemp(t->dir), "temp dir");
   snprintf(t->main, sizeof t->main, "%s/main.anvl", t->dir);
   snprintf(t->base, sizeof t->base, "%s/base.anvl", t->dir);
   TestBit.is_true(write_file(t->main, main_text) && write_file(t->base, base), "files written");
   anvil_document doc = anvil_load(t->main);
   TestBit.is_not_null(doc, "the document loads");
   TestBit.is_false(anvil_has_errors(doc), "without errors");
   return doc;
}

static void drop_tree(tree *t) {
   unlink(t->main);
   unlink(t->base);
   rmdir(t->dir);
}

/* ---------------------------------------------------------------------- *
 * Inheritance
 * ---------------------------------------------------------------------- */
static void test_a01_own_then_base(void) {
   anvil_document doc = load("#!aml\na @[k=1, p] := { x := 1; };\nb : a @[q] := { y := 2; };\n");
   expect(doc, "b", "q,k=1,p", false);
   expect(doc, "a", "k=1,p", false);
   anvil_statement b = stmt_of(doc, "b");
   TestBit.is_equal_str("1", found(b, "k"), "an inherited value is found");
   TestBit.is_equal_str("", found(b, "p"), "an inherited flag is found");
   TestBit.is_equal_str("-", found(b, "zz"), "an absent key is not");
   TestBit.is_null(anvil_statement_get_attribute(b, 3), "past the end is NULL");
   TestBit.is_true(Statement.get_attribute_count(b) == 3, "through the vtable too");
   anvil_dispose(doc);
}

static void test_a02_no_block_has_the_bases(void) {
   anvil_document doc = load("#!aml\na @[k=1] := { x := 1; };\nb : a := { y := 2; };\n");
   expect(doc, "b", "k=1", false);
   TestBit.is_equal_str("1", found(stmt_of(doc, "b"), "k"), "found");
   anvil_dispose(doc);
}

static void test_a03_flag_and_value_are_one_key(void) {
   anvil_document doc = load("#!aml\na @[f, v=1, z] := { x := 1; };\nb : a @[f=2, v] := { y := 2; };\n");
   expect(doc, "b", "f=2,v,z", false);
   anvil_dispose(doc);
}

static void test_a04_null_hides_the_bases(void) {
   anvil_document doc = load("#!aml\na @[k=1, m] := { x := 1; };\nb : a @[k=null] := { y := 2; };\n");
   expect(doc, "b", "k=null,m", false);
   anvil_attribute k = anvil_statement_find_attribute(stmt_of(doc, "b"), "k");
   TestBit.is_equal_int(ANVIL_VALUE_NULL, anvil_value_get_type(anvil_attribute_get_value_handle(k)), "the value is null");
   anvil_dispose(doc);
}

static void test_a05_block_form_child(void) {
   anvil_document doc = load("#!aml\na @[k=1, m] := { x := 1; };\nb : a { y := 2; };\nc : a @[m=3] { z := 1; };\n");
   expect(doc, "b", "k=1,m", false);
   expect(doc, "c", "m=3,k=1", false);
   anvil_dispose(doc);
}

static void test_a06_chain_nearest_wins(void) {
   anvil_document doc = load("#!aml\na @[k=1, p] := { x := 1; };\nb : a @[k=2, q] := { y := 2; };\n"
                             "c : b @[r] := { z := 3; };\nd : c := { w := 4; };\n");
   expect(doc, "c", "r,k=2,q,p", false);
   expect(doc, "d", "r,k=2,q,p", false);
   TestBit.is_equal_str("2", found(stmt_of(doc, "d"), "k"), "nearest value");
   anvil_dispose(doc);
}

static void test_a07_order_and_includes(void) {
   anvil_document doc = load("#!aml\nc : b := { z := 3; };\nb : a @[n] := { y := 2; };\na @[k=9] := { x := 1; };\n");
   expect(doc, "c", "n,k=9", false);
   anvil_dispose(doc);
   tree t;
   doc = load_tree(&t, "#!aml\na @[k=9, m] := { x := 1; };\n", "#!aml\ninclude \"base.anvl\";\nb : a @[m=1] := { y := 2; };\n");
   expect(doc, "b", "m=1,k=9", false);
   anvil_dispose(doc);
   drop_tree(&t);
}

static void test_a08_what_is_not_inherited(void) {
   anvil_document doc = load("#!aml\n@[mod]\na @[k] := { f @[own=1] := 1; g @[gg] := 2; };\nb : a := { g := 3; };\nc := $a;\n");
   expect(doc, "b", "k", false); // and no module attribute
   expect(doc, "c", "", false);  // a reference is not a base
   anvil_value b = anvil_statement_get_value(stmt_of(doc, "b"));
   anvil_statement f = anvil_value_find_statement(b, "f"), g = anvil_value_find_statement(b, "g");
   TestBit.is_equal_str("own=1", render(f, false), "an inherited field keeps its attributes");
   TestBit.is_equal_str("", render(g, false), "an override replaces the field with its attributes");
   anvil_dispose(doc);
}

static void test_a09_wide_base(void) {
   enum { N = 2000 };
   text t = {0};
   put(&t, "#!aml\na @[k0=0");
   for (int i = 1; i < N; i++) {
      put(&t, ",k%d=%d", i, i);
   }
   put(&t, "] := { x := 1; };\nb : a @[k10=ten, extra] := { y := 2; };\n");
   anvil_document doc = load(t.p);
   anvil_statement b = stmt_of(doc, "b");
   TestBit.is_equal_int(N + 1, (long long)anvil_statement_get_attribute_count(b), "one more than the base");
   TestBit.is_equal_str("ten", found(b, "k10"), "own wins");
   TestBit.is_equal_str("1999", found(b, "k1999"), "the last inherited");
   bool ordered = true;
   for (int i = 2; ordered && i < N + 1; i++) { // after k10=ten and extra: the base's order, k10 left out
      int want = i - 2 < 10 ? i - 2 : i - 1;
      char key[32] = "", name[32];
      snprintf(name, sizeof name, "k%d", want);
      anvil_attribute_get_key(anvil_statement_get_attribute(b, (size_t)i), key, sizeof key);
      ordered = strcmp(key, name) == 0;
   }
   TestBit.is_true(ordered, "inherited keys keep the base's order");
   anvil_dispose(doc);
   free(t.p);
}

static void test_a10_long_chain(void) {
   enum { N = 3000 };
   text t = {0};
   put(&t, "#!aml\ns0 @[root] := { x := 1; };\n");
   for (int i = 1; i < N; i++) {
      put(&t, "s%d : s%d @[k%d=%d] := { y := 1; };\n", i, i - 1, i % 7, i);
   }
   anvil_document doc = load(t.p);
   char name[32];
   snprintf(name, sizeof name, "s%d", N - 1);
   anvil_statement last = stmt_of(doc, name);
   TestBit.is_equal_int(8, (long long)anvil_statement_get_attribute_count(last), "seven keys and the root's");
   TestBit.is_equal_str("", found(last, "root"), "the root's flag");
   TestBit.is_equal_str("2999", found(last, "k3"), "nearest: 2999 % 7 is 3");
   TestBit.is_equal_str("2998", found(last, "k2"), "and the one before it");
   anvil_dispose(doc);
   free(t.p);
}

// A based statement whose chain of bases writes nothing reads its own list: no view is built for it.
static bool has_view(anvil_document doc, const char *name) {
   return anvl_members_attribute_view((anvl_value)anvil_statement_get_value(stmt_of(doc, name))) != NULL;
}

static void test_a11_nothing_inherited_costs_nothing(void) {
   anvil_document doc = load("#!aml\na := { x := 1; };\nb : a @[q] := { y := 2; };\nc : b @[r] := { z := 3; };\n"
                             "d : c := { w := 4; };\ne : a := { v := 5; };\n");
   TestBit.is_false(has_view(doc, "b"), "own attributes over a base with none: no view");
   TestBit.is_false(has_view(doc, "e"), "none at all: no view");
   TestBit.is_true(has_view(doc, "c"), "it inherits from b: a view");
   TestBit.is_true(has_view(doc, "d"), "and so does what derives from it");
   expect(doc, "b", "q", true);
   expect(doc, "c", "r,q<b", true);
   expect(doc, "d", "r<c,q<b", true);
   expect(doc, "e", "", true);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * Provenance
 * ---------------------------------------------------------------------- */
static void test_p01_own_and_inherited(void) {
   anvil_document doc = load("#!aml\na @[k=1, p] := { x := 1; };\nb : a @[q] := { y := 2; };\n");
   expect(doc, "b", "q,k=1<a,p<a", true);
   expect(doc, "a", "k=1,p", true);
   anvil_statement b = stmt_of(doc, "b");
   char who[8] = "?";
   TestBit.is_true(Statement.get_attribute_from(b, anvil_statement_find_attribute(b, "p"), who, sizeof who) == 1 &&
                      strcmp(who, "a") == 0, "found attributes too, through the vtable");
   anvil_dispose(doc);
}

static void test_p02_the_nearest_writer(void) {
   anvil_document doc = load("#!aml\na @[k=1, p] := { x := 1; };\nb : a @[k=2, q] := { y := 2; };\n"
                             "c : b @[r] := { z := 3; };\nm : c := { z := 4; };\n");
   expect(doc, "c", "r,k=2<b,q<b,p<a", true);
   expect(doc, "m", "r<c,k=2<b,q<b,p<a", true);
   anvil_dispose(doc);
}

static void test_p03_across_includes(void) {
   tree t;
   anvil_document doc = load_tree(&t, "#!aml\na @[k=9] := { x := 1; };\n", "#!aml\ninclude \"base.anvl\";\nb : a := { y := 2; };\n");
   expect(doc, "b", "k=9<a", true);
   anvil_statement b = stmt_of(doc, "b");
   char source[96] = "";
   anvil_attribute_get_source(anvil_statement_find_attribute(b, "k"), source, sizeof source);
   TestBit.is_equal_str(t.base, source, "and it is where it is written"); // an included document: its path
   anvil_dispose(doc);
   drop_tree(&t);
}

static void test_p04_buffers_and_nulls(void) {
   anvil_document doc = load("#!aml\n@[mod]\nlong_base_name @[k] := { x := 1; };\nb : long_base_name @[own] := { y := 2; };\n");
   anvil_statement b = stmt_of(doc, "b");
   anvil_attribute k = anvil_statement_find_attribute(b, "k"), own = anvil_statement_find_attribute(b, "own");
   TestBit.is_equal_int(14, (long long)anvil_statement_get_attribute_from(b, k, NULL, 0), "the length, no buffer");
   char small[5] = "????";
   TestBit.is_equal_int(14, (long long)anvil_statement_get_attribute_from(b, k, small, sizeof small), "the full length");
   TestBit.is_equal_str("long", small, "truncated and terminated");
   char out[32] = "junk";
   TestBit.is_equal_int(0, (long long)anvil_statement_get_attribute_from(b, own, out, sizeof out), "own: 0");
   TestBit.is_equal_str("", out, "own: empty");
   strcpy(out, "junk");
   TestBit.is_equal_int(0, (long long)anvil_statement_get_attribute_from(NULL, k, out, sizeof out), "NULL statement");
   TestBit.is_equal_str("", out, "NULL statement: empty");
   TestBit.is_equal_int(0, (long long)anvil_statement_get_attribute_from(b, NULL, out, sizeof out), "NULL attribute");
   anvil_attribute mod = anvil_document_find_attribute(doc, "mod");
   TestBit.is_equal_int(0, (long long)anvil_statement_get_attribute_from(b, mod, out, sizeof out), "a module attribute");
   anvil_dispose(doc);
}

static void test_p05_null_override_is_own(void) {
   anvil_document doc = load("#!aml\na @[k=1, m] := { x := 1; };\nb : a @[k=null] := { y := 2; };\nc : b := { y := 3; };\n");
   expect(doc, "b", "k=null,m<a", true);
   expect(doc, "c", "k=null<b,m<a", true);
   anvil_dispose(doc);
}

static void test_p06_large_chain(void) {
   enum { N = 100, D = 50 };
   text t = {0};
   put(&t, "#!aml\na @[k0");
   for (int i = 1; i < N; i++) {
      put(&t, ",k%d", i);
   }
   put(&t, "] := { x := 1; };\n");
   for (int d = 0; d < D; d++) {
      put(&t, "d%d : %s", d, d ? "d" : "a");
      if (d) {
         put(&t, "%d", d - 1);
      }
      put(&t, " @[k%d=%d, own%d] := { y := 1; };\n", d, d, d);
   }
   anvil_document doc = load(t.p);
   anvil_statement last = stmt_of(doc, "d49");
   TestBit.is_equal_int(N + D, (long long)anvil_statement_get_attribute_count(last), "the keys of all levels");
   bool right = true;
   for (int i = 0; right && i < N; i++) {
      char key[32], want[32] = "a", who[32] = "?";
      snprintf(key, sizeof key, "k%d", i);
      if (i < D) {
         snprintf(want, sizeof want, "d%d", i);
      }
      if (i == D - 1) {
         want[0] = '\0'; // its own
      }
      anvil_statement_get_attribute_from(last, anvil_statement_find_attribute(last, key), who, sizeof who);
      right = strcmp(who, want) == 0;
   }
   TestBit.is_true(right, "each key is from the nearest level that writes it");
   anvil_dispose(doc);
   free(t.p);
}

static void test_p07_block_form(void) {
   anvil_document doc = load("#!aml\na @[k=1] := { x := 1; };\nb : a @[q] { y := 2; };\n");
   expect(doc, "b", "q,k=1<a", true);
   anvil_dispose(doc);
}

// A failed load finds nothing by name; the statements it captured are in the iterator.
static anvil_statement captured(anvil_document doc, const char *name) {
   anvil_statement_iterator it = anvil_document_get_statements(doc);
   anvil_statement s = NULL, at = NULL;
   while (it && anvil_statement_iterator_next(it, &s)) {
      char n[64] = "";
      anvil_statement_get_name(s, n, sizeof n);
      at = strcmp(n, name) == 0 ? s : at;
   }
   anvil_statement_iterator_dispose(it);
   TestBit.is_not_null(at, name);
   return at;
}

static void expect_captured(anvil_document doc, const char *name, const char *attrs, bool from) {
   TestBit.is_equal_str(attrs, render(captured(doc, name), from), name);
}

// What was linked shows on a failed document (a reference cycle is found after); a missing base links nothing.
static void test_p08_failed_documents(void) {
   const char *cycle = "#!aml\na @[k=1] := { x := 1; };\nb : a := { y := 2; };\nc := { s := $c; };\n";
   anvil_document doc = anvil_load_buffer(cycle, strlen(cycle));
   TestBit.is_true(anvil_has_errors(doc), "a reference cycle");
   expect_captured(doc, "b", "k=1<a", true);
   anvil_dispose(doc);
   const char *missing = "#!aml\na @[k=1] := { x := 1; };\nb : a := { y := 2; };\nc : nowhere @[own] := { z := 1; };\n";
   doc = anvil_load_buffer(missing, strlen(missing));
   TestBit.is_true(anvil_has_errors(doc), "a missing base");
   expect_captured(doc, "c", "own", true);
   expect_captured(doc, "b", "", true);
   anvil_dispose(doc);
   const char *loop = "#!aml\na @[k=1] := { x := 1; };\nb : a := { y := 2; };\np : q @[pp] := { z := 1; };\n"
                      "q : p @[qq] := { z := 1; };\n";
   doc = anvil_load_buffer(loop, strlen(loop));
   TestBit.is_true(anvil_has_errors(doc), "an inheritance cycle");
   expect_captured(doc, "b", "k=1<a", true);
   expect_captured(doc, "p", "pp", true);
   anvil_dispose(doc);
}

/* ---------------------------------------------------------------------- *
 * Allocation failure in Resolution: every allocation mod_resolve_context makes is failed in turn (the calls are
 * wrapped at link time). The load fails with the memory error, or is the unfailed load.
 * ---------------------------------------------------------------------- */
extern void *__real_malloc(size_t);
extern void *__real_calloc(size_t, size_t);
extern void *__real_realloc(void *, size_t);
extern anvl_result __real_mod_resolve_context(module_context, anvl_err_code *);

static long alloc_armed, alloc_seen, alloc_fail = -1;
static int alloc_refused(void) { return alloc_armed && alloc_seen++ == alloc_fail; }
void *__wrap_malloc(size_t n) { return alloc_refused() ? NULL : __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t m) { return alloc_refused() ? NULL : __real_calloc(n, m); }
void *__wrap_realloc(void *p, size_t n) { return alloc_refused() ? NULL : __real_realloc(p, n); }
anvl_result __wrap_mod_resolve_context(module_context c, anvl_err_code *e) {
   alloc_armed = 1;
   anvl_result r = __real_mod_resolve_context(c, e);
   alloc_armed = 0;
   return r;
}

static void sweep(const char *src, const char *name, const char *want) {
   long refused = 0;
   for (long k = 0;; k++) {
      alloc_fail = k;
      alloc_seen = 0;
      anvil_document doc = anvil_load_buffer(src, strlen(src));
      alloc_fail = -1;
      bool memory = doc && anvil_has_errors(doc) &&
                    anvil_error_get_code(anvil_document_get_error(doc)) == ANVL_ERR_MEMORY_ALLOC_FAILED;
      bool reached = alloc_seen > k;
      if (!memory) {
         TestBit.is_false(anvil_has_errors(doc), "else the load is right");
         expect(doc, name, want, true);
      }
      refused += memory;
      anvil_dispose(doc);
      if (!reached) {
         break;
      }
   }
   TestBit.is_true(refused > 3, "refusals were reached and reported");
}

static void test_p09_allocation_failures(void) {
   sweep("#!aml\na @[k=1] := { x := 1; };\nb : a @[q] := { y := 2; };\n", "b", "q,k=1<a");
   text t = {0};
   put(&t, "#!aml\na @[k0");
   for (int i = 1; i < 40; i++) {
      put(&t, ",k%d", i);
   }
   put(&t, "] := { x := 1; };\nb : a @[k1=1] := { y := 2; };\n");
   text want = {0};
   put(&want, "k1=1<?");
   anvil_document doc = load(t.p);
   static char whole[4096];
   snprintf(whole, sizeof whole, "%s", render(stmt_of(doc, "b"), true));
   anvil_dispose(doc);
   TestBit.is_true(strstr(whole, "k0<a") != NULL, "the large set inherits");
   sweep(t.p, "b", whole);
   free(t.p);
   free(want.p);
}

int main(void) {
   TestBit.run_ex("A01_own_then_base", NULL, test_a01_own_then_base, th);
   TestBit.run_ex("A02_no_block_has_the_bases", NULL, test_a02_no_block_has_the_bases, th);
   TestBit.run_ex("A03_flag_and_value_are_one_key", NULL, test_a03_flag_and_value_are_one_key, th);
   TestBit.run_ex("A04_null_hides_the_bases", NULL, test_a04_null_hides_the_bases, th);
   TestBit.run_ex("A05_block_form_child", NULL, test_a05_block_form_child, th);
   TestBit.run_ex("A06_chain_nearest_wins", NULL, test_a06_chain_nearest_wins, th);
   TestBit.run_ex("A07_order_and_includes", NULL, test_a07_order_and_includes, th);
   TestBit.run_ex("A08_what_is_not_inherited", NULL, test_a08_what_is_not_inherited, th);
   TestBit.run_ex("A09_wide_base", NULL, test_a09_wide_base, th);
   TestBit.run_ex("A10_long_chain", NULL, test_a10_long_chain, th);
   TestBit.run_ex("A11_nothing_inherited_costs_nothing", NULL, test_a11_nothing_inherited_costs_nothing, th);
   TestBit.run_ex("P01_own_and_inherited", NULL, test_p01_own_and_inherited, th);
   TestBit.run_ex("P02_the_nearest_writer", NULL, test_p02_the_nearest_writer, th);
   TestBit.run_ex("P03_across_includes", NULL, test_p03_across_includes, th);
   TestBit.run_ex("P04_buffers_and_nulls", NULL, test_p04_buffers_and_nulls, th);
   TestBit.run_ex("P05_null_override_is_own", NULL, test_p05_null_override_is_own, th);
   TestBit.run_ex("P06_large_chain", NULL, test_p06_large_chain, th);
   TestBit.run_ex("P07_block_form", NULL, test_p07_block_form, th);
   TestBit.run_ex("P08_failed_documents", NULL, test_p08_failed_documents, th);
   TestBit.run_ex("P09_allocation_failures", NULL, test_p09_allocation_failures, th);
   return TestBit.report();
}
