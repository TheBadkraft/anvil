/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_member_view.c - BR-2612-anvl-resolve-001 phase 2: views of        *
 * inherited members (include/internal/member_view.h) against the merge   *
 * ---------------------------------------------------------------------- *
 * A document is parsed; views are built from the unmerged own lists;     *
 * then mod_resolve_context merges the same statements in place. Every    *
 * view must answer count, at, find and cursor as the merged list does,   *
 * statement for statement. ANVL_VIEW_SEED=n changes the random cases.    *
 * ********************************************************************** */

#include "internal/member_view.h"
#include "internal/members.h"
#include "internal/module.h"
#include "internal/source.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <sigma/farray.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void th(void) { (void)reset_context_spec_defaults(NULL); }

/* ---------------------------------------------------------------------- *
 * A forest of objects: what to write, and what was parsed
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

typedef struct {
   int parent; // the base: an object with a lower number, -1 for none
   int block;  // written as `name : base { ... };` (nothing may derive from it)
   int first, count; // its own member names, in forest.names
} node;

typedef struct {
   node *nodes;
   int n, cap;
   int *names; // member name numbers
   int names_n, names_cap;
   const char *prefix; // of a member name
} forest;

static int forest_node(forest *f, int parent) {
   if (f->n == f->cap) {
      f->cap = f->cap ? f->cap * 2 : 64;
      f->nodes = realloc(f->nodes, (size_t)f->cap * sizeof *f->nodes);
   }
   f->nodes[f->n] = (node){parent, 0, f->names_n, 0};
   return f->n++;
}

// Adds a member to the last node.
static void forest_member(forest *f, int name) {
   if (f->names_n == f->names_cap) {
      f->names_cap = f->names_cap ? f->names_cap * 2 : 256;
      f->names = realloc(f->names, (size_t)f->names_cap * sizeof *f->names);
   }
   f->names[f->names_n++] = name;
   f->nodes[f->n - 1].count++;
}

static void forest_free(forest *f) {
   free(f->nodes);
   free(f->names);
   *f = (forest){0};
}

typedef struct {
   module_context ctx;
   anvl_statement *stmts; // by object number
   anvl_views views;
   uint32_t *ids;
   int n;
   anvl_statement **merged; // by object number: the reference merge's list (reference_merge)
   usize *merged_n;
} loaded;

static void unload(loaded *l) {
   anvl_views_dispose(l->views);
   if (l->ctx) {
      mod_ctx_dispose(l->ctx);
   }
   free(l->stmts);
   free(l->ids);
   for (int i = 0; l->merged && i < l->n; i++) {
      free(l->merged[i]);
   }
   free(l->merged);
   free(l->merged_n);
   *l = (loaded){0};
}

// Writes the forest, the statements in the order `order` gives, and parses it without resolving.
static bool parse_forest(const forest *f, const int *order, loaded *l) {
   text t = {0};
   put(&t, "#!aml\n");
   for (int k = 0; k < f->n; k++) {
      int i = order ? order[k] : k;
      const node *nd = &f->nodes[i];
      put(&t, "o%d", i);
      if (nd->parent >= 0) {
         put(&t, " : o%d", nd->parent);
      }
      put(&t, nd->block ? " {" : " := {");
      for (int m = 0; m < nd->count; m++) {
         put(&t, " %s%d := %d;", f->prefix, f->names[nd->first + m], i);
      }
      put(&t, " };\n");
   }
   *l = (loaded){.n = f->n};
   module_document doc = setup_amp_doc(t.p, &l->ctx);
   anvl_err_code err = ANVL_ERR_NONE;
   bool ok = doc && ANVL_RES_OK == doc_parse_body(doc, &err);
   l->stmts = calloc((size_t)f->n, sizeof *l->stmts);
   l->ids = calloc((size_t)f->n, sizeof *l->ids);
   if (ok) {
      ok = (int)FArray.capacity(doc->body, sizeof(anvl_statement)) == f->n;
      for (int k = 0; ok && k < f->n; k++) {
         FArray.get(doc->body, k, sizeof(anvl_statement), (object *)&l->stmts[order ? order[k] : k]);
      }
   }
   free(t.p);
   return ok;
}

// Adds a view for every object, bases first, and seals the set.
static bool build_views(const forest *f, loaded *l) {
   anvl_views_dispose(l->views);
   l->views = anvl_views_new();
   for (int i = 0; i < f->n; i++) {
      int parent = f->nodes[i].parent;
      l->ids[i] = anvl_views_add(l->views, anvl_statement_object(l->stmts[i]), parent < 0 ? ANVL_VIEW_NONE : l->ids[parent]);
   }
   return anvl_views_seal(l->views);
}

static const anvl_view *view_of(const loaded *l, int i) { return anvl_views_get(l->views, l->ids[i]); }

static bool resolve(loaded *l) {
   anvl_err_code err = ANVL_ERR_NONE;
   return ANVL_RES_OK == mod_resolve_context(l->ctx, &err);
}

// The merge the loader used to make, kept here as the reference: an object's own members, then every member of its
// base's merged list whose name it does not declare itself. A base always has a lower number. Before resolution.
static bool reference_merge(const forest *f, loaded *l) {
   l->merged = calloc((size_t)f->n, sizeof *l->merged);
   l->merged_n = calloc((size_t)f->n, sizeof *l->merged_n);
   for (int i = 0; l->merged && l->merged_n && i < f->n; i++) {
      anvl_member_set own = anvl_members_own(anvl_statement_object(l->stmts[i]));
      usize held = anvl_member_set_count(own);
      int parent = f->nodes[i].parent;
      usize from = parent < 0 ? 0 : l->merged_n[parent];
      l->merged[i] = malloc((held + from + 1) * sizeof **l->merged);
      if (!l->merged[i]) {
         return false;
      }
      for (usize k = 0; k < held; k++) {
         l->merged[i][k] = anvl_member_set_at(own, k);
      }
      usize n = held;
      for (usize k = 0; k < from; k++) {
         anvl_statement field = l->merged[parent][k];
         bool have = false;
         for (usize j = 0; !have && j < held; j++) {
            usize len = Source.slice_length(field->name);
            have = Source.slice_length(l->merged[i][j]->name) == len && memcmp(l->merged[i][j]->name.start, field->name.start, len) == 0;
         }
         if (!have) {
            l->merged[i][n++] = field;
         }
      }
      l->merged_n[i] = n;
   }
   return l->merged && l->merged_n;
}

/* ---------------------------------------------------------------------- *
 * Hand-written cases: `spec` is one object per entry, "parent name name ..."
 * ---------------------------------------------------------------------- */
static void forest_of(forest *f, const char *const *spec, int n) {
   *f = (forest){.prefix = "m"};
   for (int i = 0; i < n; i++) {
      char *end = NULL;
      int parent = (int)strtol(spec[i], &end, 10);
      forest_node(f, parent);
      while (*end) {
         char *next = NULL;
         long name = strtol(end, &next, 10);
         if (next == end) {
            break;
         }
         forest_member(f, (int)name);
         end = next;
      }
   }
}

// The names of a view's members by index, as "1,2,3" with each member's defining object: "1@0".
static void describe(const anvl_view *v, char *out, size_t cap) {
   out[0] = '\0';
   size_t len = 0;
   for (usize i = 0; i < anvl_view_count(v) && len + 32 < cap; i++) {
      anvl_statement s = anvl_view_at(v, i);
      if (!s) {
         len += (size_t)snprintf(out + len, cap - len, "%s?", i ? "," : "");
         continue;
      }
      // the value written is the defining object's number
      anvl_slice val = s->value->text;
      len += (size_t)snprintf(out + len, cap - len, "%s%.*s@%.*s", i ? "," : "", (int)(Source.slice_length(s->name) - 1),
                              s->name.start + 1, (int)Source.slice_length(val), val.start);
   }
}

static void expect_view(const loaded *l, int i, const char *want, const char *msg) {
   char got[2048];
   describe(view_of(l, i), got, sizeof got);
   if (strcmp(got, want) != 0) {
      fprintf(stderr, "%s: got \"%s\", want \"%s\"\n", msg, got, want);
   }
   TestBit.is_true(strcmp(got, want) == 0, msg);
}

static bool load_spec(const char *const *spec, int n, forest *f, loaded *l) {
   forest_of(f, spec, n);
   bool ok = parse_forest(f, NULL, l);
   TestBit.is_true(ok, "the document parses");
   if (ok) {
      (void)build_views(f, l);
   }
   return ok;
}

static void test_mv01_unbased(void) {
   const char *spec[] = {"-1 1 2 3"};
   forest f;
   loaded l;
   if (load_spec(spec, 1, &f, &l)) {
      const anvl_view *v = view_of(&l, 0);
      TestBit.is_not_null((void *)v, "a view");
      TestBit.is_equal_int(3, (long long)anvl_view_count(v), "count");
      expect_view(&l, 0, "1@0,2@0,3@0", "own members in order");
      TestBit.is_null(anvl_view_at(v, 3), "one past the end");
      TestBit.is_null(anvl_view_at(v, (usize)-1), "far past the end");
      TestBit.is_true(anvl_view_find(v, "m2", 2) == anvl_members_at(anvl_statement_object(l.stmts[0]), 1), "find");
      TestBit.is_null(anvl_view_find(v, "m4", 2), "missing");
      anvl_view_cursor c = anvl_view_walk(v);
      anvl_statement s = NULL;
      usize n = 0;
      while (anvl_view_next(&c, &s)) {
         TestBit.is_true(s == anvl_view_at(v, n), "cursor order is index order");
         n++;
      }
      TestBit.is_equal_int(3, (long long)n, "every member once");
   }
   unload(&l);
   forest_free(&f);
}

static void test_mv02_add_and_get(void) {
   anvl_views v = anvl_views_new();
   TestBit.is_not_null(v, "a set");
   uint32_t a = anvl_views_add(v, NULL, ANVL_VIEW_NONE);
   TestBit.is_equal_int(0, (long long)a, "first id");
   TestBit.is_equal_int(1, (long long)anvl_views_add(v, NULL, a), "second id");
   TestBit.is_equal_int((long long)ANVL_VIEW_NONE, (long long)anvl_views_add(v, NULL, 2), "a base not added yet");
   TestBit.is_null((void *)anvl_views_get(v, a), "nothing to get before the seal");
   TestBit.is_true(anvl_views_seal(v), "seals");
   TestBit.is_false(anvl_views_seal(v), "only once");
   TestBit.is_equal_int((long long)ANVL_VIEW_NONE, (long long)anvl_views_add(v, NULL, a), "no add after the seal");
   TestBit.is_not_null((void *)anvl_views_get(v, 1), "a view");
   TestBit.is_null((void *)anvl_views_get(v, 2), "unknown id");
   TestBit.is_null((void *)anvl_views_get(v, ANVL_VIEW_NONE), "no id");
   TestBit.is_equal_int(0, (long long)anvl_view_count(anvl_views_get(v, 1)), "no members anywhere");
   TestBit.is_null(anvl_view_at(anvl_views_get(v, 1), 0), "nothing at 0");
   anvl_views_dispose(v);
   anvl_views_dispose(NULL);
}

static void test_mv03_override_and_append(void) {
   const char *spec[] = {"-1 1 2 3", "0 2 4"};
   forest f;
   loaded l;
   if (load_spec(spec, 2, &f, &l)) {
      TestBit.is_equal_int(4, (long long)anvl_view_count(view_of(&l, 1)), "count");
      expect_view(&l, 1, "2@1,4@1,1@0,3@0", "own first, then the base's without the overridden");
      expect_view(&l, 0, "1@0,2@0,3@0", "the base is unchanged");
      TestBit.is_null(anvl_view_at(view_of(&l, 1), 4), "one past the end");
   }
   unload(&l);
   forest_free(&f);
}

static void test_mv04_chain(void) {
   const char *spec[] = {"-1 1 2 3 4", "0 3 5", "1 5 1 6", "2 3"};
   forest f;
   loaded l;
   if (load_spec(spec, 4, &f, &l)) {
      expect_view(&l, 1, "3@1,5@1,1@0,2@0,4@0", "one level");
      expect_view(&l, 2, "5@2,1@2,6@2,3@1,2@0,4@0", "nearest level first");
      expect_view(&l, 3, "3@3,5@2,1@2,6@2,2@0,4@0", "an override of an override");
   }
   unload(&l);
   forest_free(&f);
}

static void test_mv05_siblings(void) {
   const char *spec[] = {"-1 1 2 3", "0 1 4", "0 2 5", "1 6", "2 6"};
   forest f;
   loaded l;
   if (load_spec(spec, 5, &f, &l)) {
      expect_view(&l, 1, "1@1,4@1,2@0,3@0", "first sibling");
      expect_view(&l, 2, "2@2,5@2,1@0,3@0", "second sibling sees none of the first's");
      expect_view(&l, 3, "6@3,1@1,4@1,2@0,3@0", "under the first");
      expect_view(&l, 4, "6@4,2@2,5@2,1@0,3@0", "under the second");
      expect_view(&l, 0, "1@0,2@0,3@0", "the base");
   }
   unload(&l);
   forest_free(&f);
}

static void test_mv06_block_form(void) {
   const char *spec[] = {"-1 1 2", "0 2 3"};
   forest f;
   forest_of(&f, spec, 2);
   f.nodes[1].block = 1;
   loaded l;
   bool ok = parse_forest(&f, NULL, &l);
   TestBit.is_true(ok, "parses");
   if (ok) {
      (void)build_views(&f, &l);
      expect_view(&l, 1, "2@1,3@1,1@0", "a block form derives");
   }
   unload(&l);
   forest_free(&f);
}

static void test_mv07_empty_diff(void) {
   const char *spec[] = {"-1 1 2 3", "0 2"};
   forest f;
   loaded l;
   if (load_spec(spec, 2, &f, &l)) {
      anvl_views v = anvl_views_new();
      uint32_t a = anvl_views_add(v, anvl_statement_object(l.stmts[0]), ANVL_VIEW_NONE);
      uint32_t b = anvl_views_add(v, anvl_statement_object(l.stmts[1]), a);
      uint32_t c = anvl_views_add(v, NULL, b);
      TestBit.is_true(anvl_views_seal(v), "seals");
      const anvl_view *vb = anvl_views_get(v, b), *vc = anvl_views_get(v, c);
      TestBit.is_equal_int(3, (long long)anvl_view_count(vc), "count is the base's");
      for (usize i = 0; i < 3; i++) {
         TestBit.is_true(anvl_view_at(vc, i) != NULL && anvl_view_at(vc, i) == anvl_view_at(vb, i), "the base's members");
      }
      anvl_views_dispose(v);
   }
   unload(&l);
   forest_free(&f);
}

static void test_mv08_cursor(void) {
   const char *spec[] = {"-1 1 2 3 4 5 6 7", "0 4 8", "1 1 7 9"};
   forest f;
   loaded l;
   if (load_spec(spec, 3, &f, &l)) {
      const anvl_view *v = view_of(&l, 2);
      anvl_view_cursor c = anvl_view_walk(v), copy;
      anvl_statement s = NULL;
      usize n = 0;
      while (anvl_view_next(&c, &s)) {
         TestBit.is_true(s == anvl_view_at(v, n), "cursor order is index order");
         n++;
         if (n == 4) { // a cursor is a value: a copy walks on by itself
            copy = c;
         }
      }
      TestBit.is_equal_int(9, (long long)n, "every member once");
      TestBit.is_false(anvl_view_next(&c, &s), "stays at the end");
      TestBit.is_true(n >= 5 && anvl_view_next(&copy, &s) && s == anvl_view_at(v, 4), "the copy goes on from where it was");
   }
   unload(&l);
   forest_free(&f);
}

// A chain where every level overrides m0 and adds one member: the slots are far more than the live members.
static void test_mv09_deep_overrides(void) {
   enum { DEPTH = 300 };
   forest f = {.prefix = "m"};
   for (int i = 0; i < DEPTH; i++) {
      forest_node(&f, i - 1);
      forest_member(&f, 0);
      forest_member(&f, i + 1);
   }
   loaded l;
   bool ok = parse_forest(&f, NULL, &l);
   TestBit.is_true(ok, "parses");
   if (ok) {
      (void)build_views(&f, &l);
      const anvl_view *v = view_of(&l, DEPTH - 1);
      TestBit.is_equal_int(DEPTH + 1, (long long)anvl_view_count(v), "count");
      bool order = anvl_view_at(v, 0) != NULL;
      for (int i = 0; order && i < DEPTH - 1; i++) { // after m0 and m<DEPTH>: m<DEPTH-1> ... m1, each from its level
         int level = DEPTH - 2 - i;
         order = anvl_view_at(v, (usize)i + 2) == anvl_members_at(anvl_statement_object(l.stmts[level]), 1);
      }
      TestBit.is_true(order, "each level's member, nearest first");
   }
   unload(&l);
   forest_free(&f);
}

static size_t chain_bytes(int depth) {
   forest f = {.prefix = "m"};
   for (int i = 0; i < depth; i++) {
      forest_node(&f, i - 1);
      forest_member(&f, i);
   }
   loaded l;
   size_t bytes = 0;
   if (parse_forest(&f, NULL, &l) && build_views(&f, &l) && anvl_view_count(view_of(&l, depth - 1)) == (usize)depth) {
      bytes = anvl_views_bytes(l.views);
   }
   unload(&l);
   forest_free(&f);
   return bytes;
}

static void test_mv10_memory(void) {
   size_t small = chain_bytes(2000), big = chain_bytes(16000);
   fprintf(stderr, "[memory] chain views: %zu bytes at 2000, %zu at 16000 (%.1f per object)\n", small, big, (double)big / 16000);
   TestBit.is_true(small > 0 && big > 0, "both chains build");
   TestBit.is_true(big <= 12 * small, "8 times the chain, about 8 times the memory");
   TestBit.is_true(big <= (size_t)16000 * 600, "a few hundred bytes per derived object, not the inherited members");
}

static void test_mv11_find(void) {
   const char *spec[] = {"-1 1 2 3", "0 2 4", "1 5", "0 6"};
   forest f;
   loaded l;
   if (load_spec(spec, 4, &f, &l)) {
      anvl_value o0 = anvl_statement_object(l.stmts[0]), o1 = anvl_statement_object(l.stmts[1]);
      const anvl_view *v = view_of(&l, 2);
      TestBit.is_true(anvl_view_find(v, "m5", 2) == anvl_members_at(anvl_statement_object(l.stmts[2]), 0), "own");
      TestBit.is_true(anvl_view_find(v, "m2", 2) == anvl_members_at(o1, 0), "the nearest definition");
      TestBit.is_true(anvl_view_find(v, "m4", 2) == anvl_members_at(o1, 1), "the parent's");
      TestBit.is_true(anvl_view_find(v, "m1", 2) == anvl_members_at(o0, 0), "the grandparent's");
      TestBit.is_null(anvl_view_find(v, "m6", 2), "another branch's");
      TestBit.is_true(anvl_view_find(view_of(&l, 3), "m2", 2) == anvl_members_at(o0, 1), "not overridden on this branch");
      TestBit.is_null(anvl_view_find(view_of(&l, 0), "m4", 2), "a base does not see its derived");
   }
   unload(&l);
   forest_free(&f);
}

static void test_mv12_find_length_delimited(void) {
   const char *spec[] = {"-1 1 12 123", "0 2"};
   forest f;
   loaded l;
   if (load_spec(spec, 2, &f, &l)) {
      const anvl_view *v = view_of(&l, 1);
      anvl_value o0 = anvl_statement_object(l.stmts[0]);
      TestBit.is_true(anvl_view_find(v, "m123XX", 4) == anvl_members_at(o0, 2), "the first 4 bytes");
      TestBit.is_true(anvl_view_find(v, "m123", 3) == anvl_members_at(o0, 1), "the first 3 bytes");
      TestBit.is_true(anvl_view_find(v, "m123", 2) == anvl_members_at(o0, 0), "the first 2 bytes");
      TestBit.is_null(anvl_view_find(v, "m", 1), "a prefix of names");
      TestBit.is_null(anvl_view_find(v, "", 0), "empty");
      TestBit.is_null(anvl_view_find(v, "m1\0", 3), "a NUL is a byte of the name");
   }
   unload(&l);
   forest_free(&f);
}

/* ---------------------------------------------------------------------- *
 * The oracle: random forests
 * ---------------------------------------------------------------------- */
static uint64_t rng_state;

static uint32_t rnd(uint32_t below) {
   rng_state ^= rng_state << 13;
   rng_state ^= rng_state >> 7;
   rng_state ^= rng_state << 17;
   return (uint32_t)(rng_state % below);
}

typedef struct {
   int objects, pool, own; // at most
   int chain_percent;      // an object's base is the one before it
   int root_percent;       // an object has no base
} shape;

static void random_forest(forest *f, const shape *s, int *order) {
   *f = (forest){.prefix = "m"};
   int n = 2 + (int)rnd((uint32_t)s->objects - 1);
   int *held = calloc((size_t)s->pool, sizeof *held);
   for (int i = 0; i < n; i++) {
      int parent = -1;
      if (i && (int)rnd(100) >= s->root_percent) {
         parent = (int)rnd(100) < s->chain_percent ? i - 1 : (int)rnd((uint32_t)i);
      }
      forest_node(f, parent);
      int count = 1 + (int)rnd((uint32_t)(s->own < s->pool ? s->own : s->pool));
      for (int m = 0; m < count; m++) {
         int name = (int)rnd((uint32_t)s->pool);
         while (held[name] == i + 1) {
            name = (name + 1) % s->pool;
         }
         held[name] = i + 1;
         forest_member(f, name);
      }
   }
   free(held);
   f->n = n;
   for (int i = 0; i < n; i++) { // a block form may be anything's derived, never its base
      f->nodes[i].block = (int)rnd(100) < 25;
   }
   for (int i = 0; i < n; i++) {
      if (f->nodes[i].parent >= 0) {
         f->nodes[f->nodes[i].parent].block = 0;
      }
   }
   for (int i = 0; i < n; i++) { // the document order: a base may be declared after what derives from it
      int j = (int)rnd((uint32_t)i + 1);
      order[i] = order[j];
      order[j] = i;
   }
}

// Every question a view answers, and the loaded object through the seam, against the reference merge. NULL: all equal.
static const char *differs(const forest *f, const loaded *l, int i, int pool) {
   const anvl_view *v = view_of(l, i);
   anvl_value loaded_obj = anvl_statement_object(l->stmts[i]);
   anvl_statement *merged = l->merged[i];
   usize count = l->merged_n[i];
   if (!v || anvl_view_count(v) != count) {
      return "count";
   }
   if (anvl_members_count(loaded_obj) != count) {
      return "loaded count";
   }
   anvl_member_cursor lc = anvl_members_cursor(loaded_obj);
   anvl_view_cursor c = anvl_view_walk(v);
   anvl_statement s = NULL;
   for (usize k = 0; k < count; k++) {
      if (anvl_view_at(v, k) != merged[k]) {
         return "at";
      }
      if (!anvl_view_next(&c, &s) || s != merged[k]) {
         return "cursor";
      }
      if (anvl_members_at(loaded_obj, k) != merged[k]) {
         return "loaded at";
      }
      if (!anvl_members_next(&lc, &s) || s != merged[k]) {
         return "loaded cursor";
      }
   }
   if (anvl_view_next(&c, &s) || anvl_view_at(v, count) || anvl_view_at(v, count + rnd(1000))) {
      return "past the end";
   }
   for (int name = 0; name < pool + 2; name++) {
      char key[32];
      int len = snprintf(key, sizeof key, "%s%d", f->prefix, name);
      anvl_statement want = NULL;
      for (usize k = 0; !want && k < count; k++) {
         if (Source.slice_length(merged[k]->name) == (usize)len && memcmp(merged[k]->name.start, key, (size_t)len) == 0) {
            want = merged[k];
         }
      }
      if (anvl_view_find(v, key, (usize)len) != want) {
         return "find";
      }
      if (anvl_members_find(loaded_obj, key, (usize)len) != want) {
         return "loaded find";
      }
   }
   return NULL;
}

static void oracle(const char *what, const shape *s, int cases, uint64_t seed) {
   const char *override = getenv("ANVL_VIEW_SEED");
   seed = override ? strtoull(override, NULL, 0) : seed;
   int *order = calloc((size_t)s->objects + 2, sizeof *order);
   long long objects = 0, members = 0;
   const char *failed = NULL;
   int k = 0, at = 0;
   for (; !failed && k < cases; k++) {
      rng_state = (seed + (uint64_t)k) * 0x9E3779B97F4A7C15ull | 1;
      forest f;
      random_forest(&f, s, order);
      loaded l;
      if (!parse_forest(&f, order, &l)) {
         failed = "parse";
      } else if (!build_views(&f, &l)) {
         failed = "build";
      } else if (!reference_merge(&f, &l)) {
         failed = "reference";
      } else if (!resolve(&l)) {
         failed = "resolve";
      }
      for (at = 0; !failed && at < f.n; at++) {
         failed = differs(&f, &l, at, s->pool);
         objects++;
         members += failed ? 0 : (long long)l.merged_n[at];
      }
      unload(&l);
      forest_free(&f);
   }
   if (failed) {
      fprintf(stderr, "[oracle] %s FAILED: %s, seed %llu case %d (ANVL_VIEW_SEED=%llu), object o%d\n", what, failed,
              (unsigned long long)seed, k - 1, (unsigned long long)(seed + (uint64_t)(k - 1)), at - 1);
   } else {
      fprintf(stderr, "[oracle] %s: seed %llu, %d forests, %lld objects, %lld resolved members, all equal\n", what,
              (unsigned long long)seed, k, objects, members);
   }
   TestBit.is_true(!failed, what);
   free(order);
}

static void test_mv13_oracle_random(void) {
   oracle("small forests", &(shape){12, 8, 5, 40, 20}, 3000, 0x5eed0001);
   oracle("bushy forests, few names", &(shape){40, 5, 4, 10, 5}, 600, 0x5eed0002);
   oracle("forests, many names", &(shape){25, 60, 6, 40, 15}, 600, 0x5eed0003);
}

// Wide objects (the merge's hashed path, above 16 members) and deep chains with overrides at every level.
static void test_mv14_oracle_wide_and_deep(void) {
   oracle("wide objects", &(shape){10, 90, 70, 50, 15}, 250, 0x5eed0004);
   oracle("deep chains", &(shape){150, 12, 4, 97, 1}, 100, 0x5eed0005);
   oracle("deep chains, sparse overrides", &(shape){150, 500, 3, 97, 1}, 60, 0x5eed0006);
   oracle("wide base, many derived", &(shape){80, 40, 40, 0, 2}, 60, 0x5eed0007);
}

/* ---------------------------------------------------------------------- *
 * Growth: CPU time, best of up to three (as test_builder's B31)
 * ---------------------------------------------------------------------- */
static double cpu_now(void) {
   struct timespec t;
   clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
   return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static double build_seconds(const forest *f, loaded *l, int runs) {
   double best = 1e9;
   for (int r = 0; r < runs; r++) {
      anvl_views_dispose(l->views);
      l->views = NULL;
      double t = cpu_now();
      (void)build_views(f, l);
      t = cpu_now() - t;
      best = t < best ? t : best;
   }
   return best;
}

// A chain of `depth` objects of one member each, or `depth` objects derived from one of `depth` members.
static void growth_forest(forest *f, int depth, bool star) {
   *f = (forest){.prefix = "m"};
   forest_node(f, -1);
   for (int i = 0; i < (star ? depth : 1); i++) {
      forest_member(f, i);
   }
   for (int i = 1; i < depth; i++) {
      forest_node(f, star ? 0 : i - 1);
      forest_member(f, i);
   }
}

// The reference merge of a chain: CPU seconds (best of `runs`) and the members the merged lists hold.
static double merge_seconds(int depth, int runs, long long *held) {
   forest f;
   growth_forest(&f, depth, false);
   double best = 1e9;
   for (int r = 0; r < runs; r++) {
      loaded l;
      if (parse_forest(&f, NULL, &l)) {
         double t = cpu_now();
         bool ok = reference_merge(&f, &l);
         t = cpu_now() - t;
         best = ok && t < best ? t : best;
         *held = 0;
         for (int i = 0; ok && i < depth; i++) {
            *held += (long long)l.merged_n[i];
         }
      }
      unload(&l);
   }
   forest_free(&f);
   return best;
}

static void expect_linear_views(bool star, const char *what) {
   enum { SMALL = 4000, BIG = 32000 };
   double seconds[2] = {0};
   size_t bytes[2] = {0};
   bool right = true;
   for (int big = 0; big < 2; big++) {
      int n = big ? BIG : SMALL;
      forest f;
      growth_forest(&f, n, star);
      loaded l;
      if (!parse_forest(&f, NULL, &l)) {
         right = false;
      } else {
         seconds[big] = build_seconds(&f, &l, 3);
         const anvl_view *v = view_of(&l, n - 1);
         // the last object of a chain has every name; a derived object of the star only overrides one
         right = right && anvl_view_count(v) == (usize)n &&
                 anvl_view_find(v, "m1", 2) == anvl_members_at(anvl_statement_object(l.stmts[star ? (n - 1 == 1) : 1]), star ? 1 : 0);
         bytes[big] = anvl_views_bytes(l.views);
      }
      unload(&l);
      forest_free(&f);
   }
   double limit = 24.0 * (seconds[0] > 0.01 ? seconds[0] : 0.01); // 8 times the input; quadratic would be 64
   fprintf(stderr, "[growth] views, %s: %.4f s %zu bytes at %d -> %.4f s %zu bytes at %d\n", what, seconds[0], bytes[0], SMALL,
           seconds[1], bytes[1], BIG);
   TestBit.is_true(right, "the views answer");
   TestBit.is_true(seconds[1] < limit, "time is near-linear");
   TestBit.is_true(bytes[0] > 0 && bytes[1] <= 12 * bytes[0], "memory is near-linear");
}

static void test_mv15_growth_chain(void) {
   expect_linear_views(false, "chain");
   // the same method on the merge as the quadratic reference
   enum { SMALL = 750, BIG = 6000 };
   long long held_small = 0, held_big = 0;
   double small = merge_seconds(SMALL, 3, &held_small), big = merge_seconds(BIG, 1, &held_big);
   forest f;
   growth_forest(&f, BIG, false);
   loaded l;
   double view_time = 1e9;
   size_t view_bytes = 0;
   if (parse_forest(&f, NULL, &l)) {
      view_time = build_seconds(&f, &l, 3);
      view_bytes = anvl_views_bytes(l.views);
   }
   unload(&l);
   forest_free(&f);
   fprintf(stderr, "[growth] merge: %.4f s %lld members at %d -> %.4f s %lld members at %d (%.1fx); views at %d: %.4f s %zu bytes\n",
           small, held_small, SMALL, big, held_big, BIG, big / (small > 0 ? small : 1e-9), BIG, view_time, view_bytes);
   TestBit.is_true(held_big > 40 * held_small, "the merge's members grow quadratically");
   TestBit.is_true(big > 24 * small, "the merge's time grows quadratically");
   TestBit.is_true(view_bytes > 0 && view_bytes < (size_t)held_big * sizeof(anvl_statement) / 8,
                   "the views hold a fraction of what the merge holds");
   TestBit.is_true(view_time < big, "the views are built faster than the merge runs");
}

static void test_mv16_growth_derivations(void) { expect_linear_views(true, "derivations of one wide base"); }

// Tiny views (the common shape: many small objects derived from a small one) need no name index: find walks the few
// members. Their memory is the views, the members and the tree alone.
static void test_mv17_small_views(void) {
   enum { N = 2000 };
   forest f = {.prefix = "m"};
   forest_node(&f, -1);
   forest_member(&f, 0);
   forest_member(&f, 1);
   for (int i = 1; i < N; i++) {
      forest_node(&f, 0);
      forest_member(&f, 2);
   }
   loaded l;
   bool ok = parse_forest(&f, NULL, &l) && build_views(&f, &l);
   TestBit.is_true(ok, "builds");
   size_t bytes = ok ? anvl_views_bytes(l.views) : 0;
   fprintf(stderr, "[memory] small views: %zu bytes, %.1f per object\n", bytes, (double)bytes / N);
   TestBit.is_true(bytes > 0 && bytes <= (size_t)N * 90, "no name index for tiny views");
   TestBit.is_true(ok && anvl_view_find(view_of(&l, N - 1), "m0", 2) == anvl_members_at(anvl_statement_object(l.stmts[0]), 0),
                   "find an inherited member");
   TestBit.is_true(ok && !anvl_view_find(view_of(&l, N - 1), "m3", 2), "missing");
   unload(&l);
   forest_free(&f);
   // around the limit: some sets are all tiny, some are not; every answer is the merge's
   oracle("tiny forests", &(shape){5, 6, 3, 60, 20}, 2000, 0x5eed0008);
   oracle("forests around the small limit", &(shape){9, 12, 4, 70, 10}, 2000, 0x5eed0009);
}

// The members below `ref`, highest slot first, appended to out.
static usize tree_members(const anvl_view *v, uint32_t ref, anvl_statement *out, usize n, usize cap) {
   anvl_statement leaf = anvl_view_leaf(v, ref);
   if (leaf) {
      if (n < cap) {
         out[n] = leaf;
      }
      return n + 1;
   }
   uint32_t child[2] = {0, 0};
   anvl_view_children(v, ref, child);
   if (!child[0] || !child[1]) {
      return cap + 1;
   }
   n = tree_members(v, child[1], out, n, cap);
   return n > cap ? n : tree_members(v, child[0], out, n, cap);
}

// Whether the tree below `ref` holds the node or leaf `want`.
static bool holds_ref(const anvl_view *v, uint32_t ref, uint32_t want) {
   if (!ref || !want) {
      return false;
   }
   if (ref == want) {
      return true;
   }
   if (anvl_view_leaf(v, ref)) {
      return false;
   }
   uint32_t child[2] = {0, 0};
   anvl_view_children(v, ref, child);
   return holds_ref(v, child[0], want) || holds_ref(v, child[1], want);
}

static void test_mv18_nodes(void) {
   enum { N = 40 };
   forest f = {.prefix = "m"};
   forest_node(&f, -1);
   for (int i = 0; i < 30; i++) {
      forest_member(&f, i);
   }
   forest_node(&f, 0);
   forest_member(&f, 30);
   forest_node(&f, 0);
   forest_member(&f, 3);
   loaded l;
   bool ok = parse_forest(&f, NULL, &l) && build_views(&f, &l);
   TestBit.is_true(ok, "builds");
   for (int i = 0; ok && i < 3; i++) {
      const anvl_view *v = view_of(&l, i);
      anvl_statement got[N];
      uint32_t root = anvl_view_root(v);
      usize n = root ? tree_members(v, root, got, 0, N) : 0;
      bool same = n == anvl_view_count(v);
      for (usize k = 0; same && k < n; k++) {
         same = got[k] == anvl_view_at(v, k);
      }
      TestBit.is_true(same, "the tree holds the view's members in index order");
   }
   if (ok) { // o1 adds one member to o0: its tree holds o0's whole tree as one node
      uint32_t base = anvl_view_root(view_of(&l, 0)), child[2] = {0, 0};
      anvl_view_children(view_of(&l, 1), anvl_view_root(view_of(&l, 1)), child);
      anvl_view_children(view_of(&l, 0), base, child); // the insert copied one path: the base's other half is shared
      const anvl_view *d = view_of(&l, 1);
      TestBit.is_true(base && (holds_ref(d, anvl_view_root(d), child[0]) || holds_ref(d, anvl_view_root(d), child[1])),
                      "the derived tree shares the base's");
      usize nodes = anvl_views_node_count(l.views);
      TestBit.is_true(base && base < nodes && nodes < 3 * 32, "inner refs are dense");
   }
   unload(&l);
   forest_free(&f);
   const char *small[] = {"-1 1 2", "0 3"};
   forest g;
   if (load_spec(small, 2, &g, &l)) {
      TestBit.is_equal_int(0, (long long)anvl_view_root(view_of(&l, 1)), "a small view has no tree");
      TestBit.is_equal_int(0, (long long)anvl_views_node_count(l.views), "a small set has no nodes");
   }
   unload(&l);
   forest_free(&g);
}

int main(void) {
   TestBit.run_ex("MV01_unbased", NULL, test_mv01_unbased, th);
   TestBit.run_ex("MV02_add_and_get", NULL, test_mv02_add_and_get, th);
   TestBit.run_ex("MV03_override_and_append", NULL, test_mv03_override_and_append, th);
   TestBit.run_ex("MV04_chain", NULL, test_mv04_chain, th);
   TestBit.run_ex("MV05_siblings", NULL, test_mv05_siblings, th);
   TestBit.run_ex("MV06_block_form", NULL, test_mv06_block_form, th);
   TestBit.run_ex("MV07_empty_diff", NULL, test_mv07_empty_diff, th);
   TestBit.run_ex("MV08_cursor", NULL, test_mv08_cursor, th);
   TestBit.run_ex("MV09_deep_overrides", NULL, test_mv09_deep_overrides, th);
   TestBit.run_ex("MV10_memory", NULL, test_mv10_memory, th);
   TestBit.run_ex("MV11_find", NULL, test_mv11_find, th);
   TestBit.run_ex("MV12_find_length_delimited", NULL, test_mv12_find_length_delimited, th);
   TestBit.run_ex("MV13_oracle_random", NULL, test_mv13_oracle_random, th);
   TestBit.run_ex("MV14_oracle_wide_and_deep", NULL, test_mv14_oracle_wide_and_deep, th);
   TestBit.run_ex("MV15_growth_chain", NULL, test_mv15_growth_chain, th);
   TestBit.run_ex("MV16_growth_derivations", NULL, test_mv16_growth_derivations, th);
   TestBit.run_ex("MV17_small_views", NULL, test_mv17_small_views, th);
   TestBit.run_ex("MV18_nodes", NULL, test_mv18_nodes, th);
   return TestBit.report();
}
