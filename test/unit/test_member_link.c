/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_member_link.c - BR-2612-anvl-resolve-001 phase 3: resolution      *
 * links a derived object to its base's members instead of copying them.  *
 * A derived object's own list stays as parsed; the seam                  *
 * (include/internal/members.h) answers for the whole object from a view. *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "internal/member_view.h"
#include "internal/members.h"
#include "internal/module.h"
#include "internal/source.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <sigma/farray.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void th(void) { (void)reset_context_spec_defaults(NULL); }

typedef struct {
   module_context ctx;
   module_document doc;
} parsed;

static bool parse(const char *src, parsed *p) {
   *p = (parsed){0};
   p->doc = setup_amp_doc(src, &p->ctx);
   anvl_err_code err = ANVL_ERR_NONE;
   bool ok = p->doc && ANVL_RES_OK == doc_parse_body(p->doc, &err);
   TestBit.is_true(ok, "the document parses");
   return ok;
}

static anvl_statement nth(const parsed *p, int i) {
   anvl_statement s = NULL;
   FArray.get(p->doc->body, i, sizeof(anvl_statement), (object *)&s);
   return s;
}

static anvl_err_code resolve(const parsed *p) {
   anvl_err_code err = ANVL_ERR_NONE;
   (void)mod_resolve_context(p->ctx, &err);
   return err;
}

static void unload(parsed *p) {
   if (p->ctx) {
      mod_ctx_dispose(p->ctx);
   }
}

// The names of an object's members by index, comma separated.
static void names(anvl_value obj, char *out, size_t cap) {
   out[0] = '\0';
   size_t at = 0;
   for (usize i = 0; i < anvl_members_count(obj) && at + 40 < cap; i++) {
      anvl_statement s = anvl_members_at(obj, i);
      at += (size_t)snprintf(out + at, cap - at, "%s%.*s", i ? "," : "", s ? (int)Source.slice_length(s->name) : 1,
                             s ? s->name.start : "?");
   }
}

// An object's own list: how many it holds, and whether they are the ones `before` recorded.
static usize own_count(anvl_value obj) { return anvl_member_set_count(anvl_members_own(obj)); }

enum { MAX_OWN = 8 };

static usize record_own(anvl_value obj, anvl_statement *before) {
   usize n = own_count(obj);
   for (usize i = 0; i < n && i < MAX_OWN; i++) {
      before[i] = anvl_member_set_at(anvl_members_own(obj), i);
   }
   return n;
}

static bool own_unchanged(anvl_value obj, const anvl_statement *before, usize n) {
   bool same = own_count(obj) == n;
   for (usize i = 0; same && i < n && i < MAX_OWN; i++) {
      same = anvl_member_set_at(anvl_members_own(obj), i) == before[i];
   }
   return same;
}

static void test_lk01_no_copies(void) {
   parsed p;
   if (parse("#!aml\na := { one := 1; two := 2; three := 3; };\nb : a := { two := 22; four := 4; };\n"
             "c : b := { five := 5; };\n",
             &p)) {
      anvl_statement before[3][MAX_OWN];
      usize n[3];
      for (int i = 0; i < 3; i++) {
         n[i] = record_own(anvl_statement_object(nth(&p, i)), before[i]);
      }
      TestBit.is_equal_int(ANVL_ERR_NONE, resolve(&p), "resolves");
      for (int i = 0; i < 3; i++) {
         TestBit.is_true(own_unchanged(anvl_statement_object(nth(&p, i)), before[i], n[i]), "the own list is as parsed");
      }
      char got[128];
      names(anvl_statement_object(nth(&p, 2)), got, sizeof got);
      TestBit.is_equal_str("five,two,four,one,three", got, "the whole object, nearest level first");
   }
   unload(&p);
}

static void test_lk02_block_form(void) {
   parsed p;
   if (parse("#!aml\na := { x := 1; y := 2; };\nb : a { y := 3; };\n", &p)) {
      anvl_value b = anvl_statement_object(nth(&p, 1));
      anvl_statement before[MAX_OWN];
      usize n = record_own(b, before);
      TestBit.is_equal_int(ANVL_ERR_NONE, resolve(&p), "resolves");
      TestBit.is_true(own_unchanged(b, before, n), "the block's body is as parsed");
      char got[64];
      names(b, got, sizeof got);
      TestBit.is_equal_str("y,x", got, "the whole object");
   }
   unload(&p);
}

static void test_lk03_views_on_derived_only(void) {
   parsed p;
   if (parse("#!aml\na := { n := { m := 1; }; };\nb : a := { x := 1; };\n", &p)) {
      TestBit.is_equal_int(ANVL_ERR_NONE, resolve(&p), "resolves");
      anvl_value a = anvl_statement_object(nth(&p, 0)), b = anvl_statement_object(nth(&p, 1));
      TestBit.is_not_null((void *)anvl_members_view(b), "a derived object reads a view");
      TestBit.is_null((void *)anvl_members_view(a), "a base with no base reads its own list");
      anvl_statement n = anvl_members_at(a, 0);
      TestBit.is_null((void *)anvl_members_view(anvl_statement_object(n)), "a nested object reads its own list");
      TestBit.is_not_null(p.ctx->views, "the context holds the views");
   }
   unload(&p);
}

// grammar-003 allows `b : a := {};`; here the own list is taken away by hand before resolution.
static void test_lk04_empty_own_list(void) {
   parsed p;
   if (parse("#!aml\na := { x := 1; y := 2; };\nb : a := { gone := 0; };\nc : b := { z := 3; };\n", &p)) {
      anvl_value a = anvl_statement_object(nth(&p, 0));
      anvl_value b = nth(&p, 1)->value;
      anvl_members_dispose(b);
      anvl_members_adopt(b, NULL);
      TestBit.is_true(anvl_statement_object(nth(&p, 1)) == b, "an object with no list of its own is still an object");
      TestBit.is_equal_int(ANVL_ERR_NONE, resolve(&p), "resolves");
      TestBit.is_equal_int(2, (long long)anvl_members_count(b), "count is the base's");
      TestBit.is_true(anvl_members_at(b, 0) == anvl_members_at(a, 0), "at is the base's member");
      TestBit.is_true(anvl_members_find(b, "y", 1) == anvl_members_at(a, 1), "find is the base's member");
      anvl_member_cursor c = anvl_members_cursor(b);
      anvl_statement s = NULL;
      usize seen = 0;
      while (anvl_members_next(&c, &s)) {
         seen++;
      }
      TestBit.is_equal_int(2, (long long)seen, "the cursor walks the base's members");
      char got[64];
      names(anvl_statement_object(nth(&p, 2)), got, sizeof got);
      TestBit.is_equal_str("z,x,y", got, "and an object derived from it sees them");
   }
   unload(&p);
}

// A failed document keeps what was inherited before the failure, without copies.
static void failed_keeps(const char *src, anvl_err_code want, int stmt, usize own, const char *members) {
   parsed p;
   if (parse(src, &p)) {
      TestBit.is_equal_int(want, resolve(&p), "the error");
      anvl_value v = anvl_statement_object(nth(&p, stmt));
      TestBit.is_equal_int((long long)own, (long long)own_count(v), "no member was copied");
      char got[64];
      names(v, got, sizeof got);
      TestBit.is_equal_str(members, got, "inherited members show on the failed document");
   }
   unload(&p);
}

static void test_lk05_after_inheritance_cycle(void) {
   failed_keeps("#!aml\na := { x := 1; };\nb : a := { y := 2; };\nc : d := { z := 3; };\nd : c := { w := 4; };\n",
                ANVL_ERR_RESOLVER_CYCLE_DETECTED, 1, 1, "y,x");
}

static void test_lk06_after_reference_cycle(void) {
   failed_keeps("#!aml\na := { x := 1; };\nb : a := { y := 2; };\ns := { me := $s; };\n", ANVL_ERR_RESOLVER_REFERENCE_CYCLE,
                1, 1, "y,x");
}

static void test_lk07_after_expansion_budget(void) {
   static const char *SRC = "#!aml\na := { x := 1; };\nb : a := { y := 2; };\n";
   anvil_load_options opts = {.size = sizeof opts, .max_expanded_nodes = 3};
   anvil_document d = anvil_load_buffer_ex(SRC, strlen(SRC), &opts);
   TestBit.is_true(d && anvil_has_errors(d), "the budget refuses it");
   anvil_statement_iterator it = anvil_document_get_statements(d); // find_statement finds nothing in a failed document
   anvil_statement at = NULL;
   bool found = it && anvil_statement_iterator_next(it, &at) && anvil_statement_iterator_next(it, &at);
   anvil_statement_iterator_dispose(it);
   anvl_statement b = found ? (anvl_statement)at : NULL;
   TestBit.is_not_null(b, "the failed document holds b");
   if (b) {
      TestBit.is_equal_int(1, (long long)own_count(b->value), "no member was copied");
      TestBit.is_equal_int(2, (long long)anvil_value_get_count((anvil_value)b->value), "the public count");
   }
   anvil_dispose(d);
}

static void test_lk08_public_api(void) {
   static const char *SRC = "a := { one := 1; two := 2; };\nb : a := { two := 22; };\n";
   anvil_document d = anvil_load_buffer(SRC, strlen(SRC));
   anvl_statement b = (anvl_statement)anvil_document_find_statement(d, "b");
   TestBit.is_not_null(b, "b");
   if (b) {
      anvil_value v = (anvil_value)b->value;
      TestBit.is_equal_int(1, (long long)own_count(b->value), "no member was copied");
      TestBit.is_equal_int(2, (long long)anvil_value_get_count(v), "count");
      anvil_statement own = anvil_value_get_statement(v, 0), inherited = anvil_value_get_statement(v, 1);
      TestBit.is_true(own && own == anvil_value_find_statement(v, "two"), "the override");
      TestBit.is_true(inherited && inherited == anvil_value_find_statement(v, "one"), "the inherited member");
      anvil_statement a = anvil_document_find_statement(d, "a");
      TestBit.is_true(inherited == anvil_value_get_statement((anvil_value)((anvl_statement)a)->value, 0),
                      "an inherited member is the base's own statement");
      TestBit.is_null(anvil_value_get_statement(v, 2), "past the end");
   }
   anvil_dispose(d);
}

// Every object in a context: the members all own lists hold together, and the bytes the views hold.
static bool load_growth(int n, bool star, size_t *own_total, size_t *view_bytes) {
   size_t cap = (size_t)n * 64 + 64 + (size_t)(star ? n : 0) * 24, at = 0;
   char *t = malloc(cap);
   at += (size_t)snprintf(t, cap, "#!aml\no0 := {");
   for (int i = 0; i < (star ? n : 1); i++) {
      at += (size_t)snprintf(t + at, cap - at, " m%d := 1;", i);
   }
   at += (size_t)snprintf(t + at, cap - at, " };\n");
   for (int i = 1; i < n; i++) {
      at += (size_t)snprintf(t + at, cap - at, "o%d : o%d := { m%d := 1; };\n", i, star ? 0 : i - 1, i);
   }
   parsed p;
   bool ok = parse(t, &p) && resolve(&p) == ANVL_ERR_NONE;
   *own_total = 0;
   *view_bytes = 0;
   if (ok) {
      for (int i = 0; i < n; i++) {
         *own_total += own_count(anvl_statement_object(nth(&p, i)));
      }
      ok = anvl_members_count(anvl_statement_object(nth(&p, n - 1))) == (usize)n;
      *view_bytes = anvl_views_bytes(p.ctx->views);
   }
   unload(&p);
   free(t);
   return ok;
}

static void expect_linear_load(bool star) {
   enum { SMALL = 500, BIG = 4000 };
   size_t own[2], bytes[2];
   TestBit.is_true(load_growth(SMALL, star, &own[0], &bytes[0]), "the small one loads");
   TestBit.is_true(load_growth(BIG, star, &own[1], &bytes[1]), "the big one loads");
   fprintf(stderr, "[growth] load, %s: %zu own members %zu view bytes at %d -> %zu, %zu at %d\n", star ? "derivations" : "chain",
           own[0], bytes[0], SMALL, own[1], bytes[1], BIG);
   TestBit.is_true(own[0] == (size_t)(star ? 2 * SMALL - 1 : SMALL) && own[1] == (size_t)(star ? 2 * BIG - 1 : BIG),
                   "the lists hold what was written, nothing more");
   TestBit.is_true(bytes[0] > 0 && bytes[1] <= 12 * bytes[0], "8 times the input, about 8 times the view memory");
}

static void test_lk09_linear_chain(void) { expect_linear_load(false); }
static void test_lk10_linear_derivations(void) { expect_linear_load(true); }

/* ---------------------------------------------------------------------- *
 * Allocation failure in Resolution: every allocation mod_resolve_context makes is failed in turn (the calls are wrapped
 * at link time). A load then fails with the memory error, or is the load an unfailed one gives: the same error, the same
 * document.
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

typedef struct {
   uint64_t hash;
} digest;

static void mix(digest *d, const void *p, size_t n) {
   for (size_t i = 0; i < n; i++) {
      d->hash = (d->hash ^ ((const unsigned char *)p)[i]) * 1099511628211ull;
   }
}

static void digest_value(digest *d, anvil_value v, int depth);

static void digest_statement(digest *d, anvil_statement s, int depth) {
   anvl_statement in = (anvl_statement)s;
   if (!in) {
      mix(d, "?", 1);
      return;
   }
   mix(d, in->name.start, Source.slice_length(in->name));
   digest_value(d, anvil_statement_get_value(s), depth);
}

// What a reader sees: types, counts, members by index and by name, and what references lead to.
static void digest_value(digest *d, anvil_value v, int depth) {
   int type = v ? (int)anvil_value_get_type(v) : -1;
   size_t count = v ? anvil_value_get_count(v) : 0;
   mix(d, &type, sizeof type);
   mix(d, &count, sizeof count);
   for (size_t i = 0; depth < 3 && i < count; i++) {
      anvil_statement s = anvil_value_get_statement(v, i);
      if (s) {
         digest_statement(d, s, depth + 1);
      } else {
         digest_value(d, anvil_value_get_element(v, i), depth + 1);
      }
   }
   if (v) {
      anvil_statement found = anvil_value_find_statement(v, "x0");
      mix(d, found ? "y" : "n", 1);
   }
}

static digest digest_load(const char *src, const anvil_load_options *opts, anvl_err_code *code) {
   digest d = {1469598103934665603ull};
   anvil_document doc = anvil_load_buffer_ex(src, strlen(src), opts);
   *code = doc && anvil_has_errors(doc) ? (anvl_err_code)anvil_error_get_code(anvil_document_get_error(doc)) : ANVL_ERR_NONE;
   anvil_statement_iterator it = anvil_document_get_statements(doc);
   anvil_statement s = NULL;
   while (it && anvil_statement_iterator_next(it, &s)) {
      digest_statement(&d, s, 0);
   }
   anvil_statement_iterator_dispose(it);
   anvil_dispose(doc);
   return d;
}

static void fail_each_allocation(const char *src, uint64_t budget, anvl_err_code want, const char *what) {
   anvil_load_options opts = {.size = sizeof opts, .max_expanded_nodes = budget};
   anvl_err_code code = ANVL_ERR_NONE;
   alloc_fail = -1;
   digest whole = digest_load(src, &opts, &code);
   TestBit.is_equal_int(want, code, "the unfailed load");
   long points = 0, refused = 0, wrong = 0, first_wrong = -1;
   for (bool reached = true; reached; points++) {
      alloc_fail = points;
      alloc_seen = 0;
      digest got = digest_load(src, &opts, &code);
      reached = alloc_seen > points;
      if (code == ANVL_ERR_MEMORY_ALLOC_FAILED) {
         refused++;
      } else if (code != want || got.hash != whole.hash) {
         wrong++;
         first_wrong = first_wrong < 0 ? points : first_wrong;
      }
   }
   alloc_fail = -1;
   fprintf(stderr, "[inject] %s: %ld allocations failed in turn, %ld memory errors, %ld wrong (first %ld)\n", what, points - 1,
           refused, wrong, first_wrong);
   TestBit.is_true(refused > 0, "failures reach the loader");
   TestBit.is_equal_int(0, (long long)wrong, what);
}

// A chain of n under one root, n / 3 statements derived from its third level, and references into both.
static char *injection_doc(int n) {
   size_t cap = (size_t)n * 96 + 256, at = 0;
   char *t = malloc(cap);
   at += (size_t)snprintf(t, cap, "#!aml\nt := 1;\nc0 := { x0 := $t; y := { z := 1; }; };\n");
   for (int i = 1; i < n; i++) {
      at += (size_t)snprintf(t + at, cap - at, "c%d : c%d := { x%d := %d; x0 := %d; };\n", i, i - 1, i, i, i);
   }
   for (int i = 0; i < n / 3; i++) {
      at += (size_t)snprintf(t + at, cap - at, "d%d : c2 { w := $c%d; };\n", i, i % n);
   }
   return t;
}

static void injected(int n, const char *what) {
   char *t = injection_doc(n);
   fail_each_allocation(t, 0, ANVL_ERR_NONE, what);
   fail_each_allocation(t, UINT64_MAX / 2, ANVL_ERR_NONE, what);
   free(t);
}

static void test_lk11_alloc_failure_small_views(void) { injected(8, "no load is wrong, small views"); }
static void test_lk12_alloc_failure_large_views(void) { injected(60, "no load is wrong, large views"); }
static void test_lk13_alloc_failure_many_names(void) { injected(400, "no load is wrong, many names"); }

// A failed document shows what was linked before the cycle: under a failed allocation it shows exactly that, or the load
// reports memory. Sealing large views allocates after the cycle was found.
static void after_cycle(int n, const char *what) {
   char *t = injection_doc(n);
   const char *cycle = "ca : cb := { y := 1; };\ncb : ca := { z := 1; };\n";
   char *src = malloc(strlen(t) + strlen(cycle) + 1);
   strcpy(src, t);
   strcat(src, cycle);
   fail_each_allocation(src, 0, ANVL_ERR_RESOLVER_CYCLE_DETECTED, what);
   free(src);
   free(t);
}

// The checks fail too: a reference cycle through inheritance, and a budget one below the document's size.
static void failing_checks(int n, const char *what) {
   char *t = injection_doc(n);
   const char *cycle = "ca : c2 { me := $ca; };\n";
   char *src = malloc(strlen(t) + strlen(cycle) + 1);
   strcpy(src, t);
   strcat(src, cycle);
   fail_each_allocation(src, 0, ANVL_ERR_RESOLVER_REFERENCE_CYCLE, what);
   fail_each_allocation(t, 50, ANVL_ERR_RESOLVER_EXPANSION_LIMIT, what);
   free(src);
   free(t);
}

static void test_lk15_alloc_failure_in_the_checks(void) {
   failing_checks(8, "no failed check is wrong, small views");
   failing_checks(60, "no failed check is wrong, large views");
}

static void test_lk14_alloc_failure_after_inheritance_cycle(void) {
   after_cycle(8, "no failed load is wrong, small views");
   after_cycle(60, "no failed load is wrong, large views");
}

int main(void) {
   TestBit.run_ex("LK01_no_copies", NULL, test_lk01_no_copies, th);
   TestBit.run_ex("LK02_block_form", NULL, test_lk02_block_form, th);
   TestBit.run_ex("LK03_views_on_derived_only", NULL, test_lk03_views_on_derived_only, th);
   TestBit.run_ex("LK04_empty_own_list", NULL, test_lk04_empty_own_list, th);
   TestBit.run_ex("LK05_after_inheritance_cycle", NULL, test_lk05_after_inheritance_cycle, th);
   TestBit.run_ex("LK06_after_reference_cycle", NULL, test_lk06_after_reference_cycle, th);
   TestBit.run_ex("LK07_after_expansion_budget", NULL, test_lk07_after_expansion_budget, th);
   TestBit.run_ex("LK08_public_api", NULL, test_lk08_public_api, th);
   TestBit.run_ex("LK09_linear_chain", NULL, test_lk09_linear_chain, th);
   TestBit.run_ex("LK10_linear_derivations", NULL, test_lk10_linear_derivations, th);
   TestBit.run_ex("LK11_alloc_failure_small_views", NULL, test_lk11_alloc_failure_small_views, th);
   TestBit.run_ex("LK12_alloc_failure_large_views", NULL, test_lk12_alloc_failure_large_views, th);
   TestBit.run_ex("LK13_alloc_failure_many_names", NULL, test_lk13_alloc_failure_many_names, th);
   TestBit.run_ex("LK14_alloc_failure_after_inheritance_cycle", NULL, test_lk14_alloc_failure_after_inheritance_cycle, th);
   TestBit.run_ex("LK15_alloc_failure_in_the_checks", NULL, test_lk15_alloc_failure_in_the_checks, th);
   return TestBit.report();
}
