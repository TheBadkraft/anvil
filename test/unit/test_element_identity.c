/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_element_identity.c - anvil_value_same_as and anvil_value_get_id   *
 * ---------------------------------------------------------------------- *
 * FR-2611-anvl-api-001. The cases restate anvil.js's same-as.test.js and  *
 * node-id.test.js for the C handle: SA* test the sameness question, ID*  *
 * the id, WK* the memoising walkers. Everything goes through the public  *
 * flat API only.                                                         *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void th(void) {
   (void)reset_context_spec_defaults(NULL);
}

static anvil_document load(const char *text) {
   anvil_document d = anvil_load_buffer(text, strlen(text));
   TestBit.is_not_null(d, "document handle allocated");
   if (d) {
      TestBit.is_false(anvil_has_errors(d), "document loads clean");
   }
   return d;
}

// The value of a top-level statement.
static anvil_value top(anvil_document d, const char *name) {
   return anvil_statement_get_value(anvil_document_find_statement(d, name));
}

// The value of the field `name` of an object value.
static anvil_value fld(anvil_value obj, const char *name) {
   return anvil_statement_get_value(anvil_value_find_statement(obj, name));
}

// The id of a handle. Every id read here must also be a masked number: never the address of the handle
// or of the node it resolves to (a resolved reference's handle is its own node; its target is read through
// anvil_value_same_as's partner, the id of the first handle that is the same value and is not a reference).
static uint64_t id_of(anvil_value v) {
   uint64_t id = 0;
   TestBit.is_true(anvil_value_get_id(v, &id), "the handle has an id");
   TestBit.is_true(id != (uint64_t)(uintptr_t)v, "the id is not the address of the handle");
   TestBit.is_true((id & 0xFFFFFFFFULL) != ((uint64_t)(uintptr_t)v & 0xFFFFFFFFULL) ||
                      (id >> 32) != ((uint64_t)(uintptr_t)v >> 32),
                   "the id is not the address in any half-way disguise");
   return id;
}

/* ---------------------------------------------------------------------- *
 * SA - anvil_value_same_as
 * ---------------------------------------------------------------------- */

static void test_sa01_two_references_to_one_target(void) {
   anvil_document d = load("#!aml\nt := { k := 1; };\nu := { a := $t; b := $t; };\n");
   if (!d) {
      return;
   }
   anvil_value u = top(d, "u"), a = fld(u, "a"), b = fld(u, "b"), t = top(d, "t");
   TestBit.is_true(anvil_value_same_as(a, b), "SA01: two references to one target are the same");
   TestBit.is_true(anvil_value_same_as(b, a), "SA01: symmetric");
   TestBit.is_true(anvil_value_same_as(a, t), "SA01: a reference is the same as its target");
   TestBit.is_true(anvil_value_same_as(t, a), "SA01: the target is the same as a reference");
   TestBit.is_false(anvil_value_same_as(a, u), "SA01: the reference is not the object holding it");
   anvil_dispose(d);
}

static void test_sa02_arrays_and_tuples(void) {
   anvil_document d =
      load("#!aml\nt := { k := 1; };\nl := [ $t, $t, { x := $t; } ];\nr := ( $t, 5 );\n");
   if (!d) {
      return;
   }
   anvil_value l = top(d, "l"), r = top(d, "r");
   anvil_value l0 = anvil_value_get_element(l, 0), l1 = anvil_value_get_element(l, 1),
               l2 = anvil_value_get_element(l, 2);
   TestBit.is_true(anvil_value_same_as(l0, l1), "SA02: two array elements to one target");
   TestBit.is_true(anvil_value_same_as(fld(l2, "x"), l0), "SA02: a reference nested in an inline object");
   TestBit.is_true(anvil_value_same_as(anvil_value_get_element(r, 0), l1), "SA02: a tuple element");
   TestBit.is_false(anvil_value_same_as(l0, l2), "SA02: the inline object is another value");
   TestBit.is_false(anvil_value_same_as(anvil_value_get_element(r, 1), l0), "SA02: a scalar is another value");
   anvil_dispose(d);
}

static void test_sa03_reference_to_reference_and_scalar_target(void) {
   anvil_document d = load("#!aml\nn := 7;\nm := $n;\no := $m;\narr := [ $n, $o ];\n");
   if (!d) {
      return;
   }
   anvil_value arr = top(d, "arr");
   TestBit.is_true(anvil_value_same_as(top(d, "o"), top(d, "n")), "SA03: a reference to a reference");
   TestBit.is_true(anvil_value_same_as(anvil_value_get_element(arr, 0), anvil_value_get_element(arr, 1)),
                   "SA03: scalar target through one and two hops");
   TestBit.is_true(anvil_value_same_as(anvil_value_get_element(arr, 1), top(d, "m")),
                   "SA03: the middle reference");
   anvil_dispose(d);
}

static void test_sa04_inherited_fields(void) {
   anvil_document d = load("#!aml\nshared := { z := 1; };\nbase := { s := $shared; p := { q := 2; }; };\n"
                           "d1 : base := { own := 3; };\nd2 : base := { own2 := 4; };\n");
   if (!d) {
      return;
   }
   anvil_value d1 = top(d, "d1"), d2 = top(d, "d2"), base = top(d, "base");
   TestBit.is_true(anvil_value_same_as(fld(d1, "s"), fld(d2, "s")), "SA04: an inherited reference");
   TestBit.is_true(anvil_value_same_as(fld(d1, "s"), fld(base, "s")), "SA04: derived and base");
   TestBit.is_true(anvil_value_same_as(fld(d1, "s"), top(d, "shared")), "SA04: and the shared target");
   TestBit.is_true(anvil_value_same_as(fld(d1, "p"), fld(d2, "p")), "SA04: an inherited inline object");
   TestBit.is_false(anvil_value_same_as(fld(d1, "own"), fld(d2, "s")), "SA04: an own field is another value");
   anvil_dispose(d);
}

static void test_sa05_every_kind_and_the_root(void) {
   anvil_document d = load("#!aml\no := { a := 1; };\nl := [ 1, 2 ];\nt := ( 1, 2 );\ns := \"x\";\nb := true;\n");
   if (!d) {
      return;
   }
   const char *names[] = {"o", "l", "t", "s", "b"};
   for (size_t i = 0; i < 5; i++) {
      anvil_value x = top(d, names[i]), y = top(d, names[i]);
      TestBit.is_true(anvil_value_same_as(x, y), names[i]);
      TestBit.is_true(anvil_value_same_as(x, x), names[i]);
   }
   TestBit.is_false(anvil_value_same_as(top(d, "o"), top(d, "l")), "SA05: different values");
   anvil_dispose(d);
   // The root: the value of a fragment document.
   anvil_document f = anvil_parse_value_fragment("[ 1, 2 ]", 8);
   TestBit.is_not_null(f, "SA05: fragment parsed");
   if (f) {
      anvil_value root = anvil_document_get_fragment_value(f);
      TestBit.is_true(anvil_value_same_as(root, anvil_document_get_fragment_value(f)), "SA05: the root is itself");
      TestBit.is_false(anvil_value_same_as(root, anvil_value_get_element(root, 0)), "SA05: root is not its element");
      anvil_dispose(f);
   }
}

static void test_sa06_equal_but_distinct_values(void) {
   anvil_document d = load("#!aml\na := 5;\nb := 5;\nc := { k := 5; };\ne := { k := 5; };\nn1 := null;\nn2 := null;\n");
   if (!d) {
      return;
   }
   TestBit.is_true(anvil_value_same_as(top(d, "a"), top(d, "a")), "SA06: a value is itself");
   TestBit.is_false(anvil_value_same_as(top(d, "a"), top(d, "b")), "SA06: equal scalars");
   TestBit.is_false(anvil_value_same_as(top(d, "c"), top(d, "e")), "SA06: equal objects");
   TestBit.is_false(anvil_value_same_as(fld(top(d, "c"), "k"), fld(top(d, "e"), "k")), "SA06: equal fields");
   TestBit.is_true(anvil_value_same_as(top(d, "n1"), top(d, "n1")), "SA06: a null is itself");
   TestBit.is_false(anvil_value_same_as(top(d, "n1"), top(d, "n2")), "SA06: two nulls");
   anvil_dispose(d);
}

static void test_sa07_value_less_handles(void) {
   anvil_document d = load("#!aml\nt := { k := 1; };\nlost := $nothere;\nlost2 := $nothere;\nloop1 := $loop2;\nloop2 := $loop1;\n");
   if (!d) {
      return;
   }
   anvil_value lost = top(d, "lost");
   TestBit.is_not_null(lost, "SA07: the unresolved reference has a handle");
   TestBit.is_true(anvil_value_same_as(lost, lost), "SA07: it is the same as itself");
   TestBit.is_false(anvil_value_same_as(lost, top(d, "lost2")), "SA07: two unresolved references");
   TestBit.is_false(anvil_value_same_as(lost, top(d, "t")), "SA07: not a real value");
   TestBit.is_false(anvil_value_same_as(top(d, "t"), lost), "SA07: not a real value, reversed");
   TestBit.is_false(anvil_value_same_as(top(d, "loop1"), top(d, "loop2")), "SA07: a plain reference cycle");
   anvil_dispose(d);
}

static void test_sa08_two_documents_and_two_loads(void) {
   const char *text = "#!aml\nt := { k := 1; };\nu := $t;\n";
   anvil_document d1 = load(text), d2 = load(text), d3 = load("#!aml\nt := { k := 1; };\n");
   if (!d1 || !d2 || !d3) {
      return;
   }
   TestBit.is_false(anvil_value_same_as(top(d1, "t"), top(d2, "t")), "SA08: two loads of one text");
   TestBit.is_false(anvil_value_same_as(top(d1, "t"), top(d3, "t")), "SA08: two documents");
   TestBit.is_false(anvil_value_same_as(top(d1, "u"), top(d2, "u")), "SA08: references in two loads");
   anvil_dispose(d2);
   anvil_dispose(d3);
   TestBit.is_true(anvil_value_same_as(top(d1, "u"), top(d1, "t")), "SA08: the first load is undisturbed");
   anvil_dispose(d1);
}

static void test_sa09_null_arguments(void) {
   anvil_document d = load("#!aml\nt := { k := 1; };\n");
   if (!d) {
      return;
   }
   anvil_value t = top(d, "t");
   TestBit.is_false(anvil_value_same_as(NULL, NULL), "SA09: both NULL");
   TestBit.is_false(anvil_value_same_as(t, NULL), "SA09: second NULL");
   TestBit.is_false(anvil_value_same_as(NULL, t), "SA09: first NULL");
   TestBit.is_true(Value.same_as(t, t), "SA09: through the vtable");
   anvil_dispose(d);
}

/* ---------------------------------------------------------------------- *
 * ID - anvil_value_get_id
 * ---------------------------------------------------------------------- */

static void test_id01_shared_targets(void) {
   anvil_document d = load("#!aml\nt := { k := 1; };\nu := { a := $t; b := $t; };\n"
                           "l := [ $t, $t, { x := $t; } ];\nr := ( $t, 5 );\n");
   if (!d) {
      return;
   }
   anvil_value u = top(d, "u"), l = top(d, "l"), r = top(d, "r");
   uint64_t t = id_of(top(d, "t"));
   TestBit.is_true(id_of(fld(u, "a")) == id_of(fld(u, "b")), "ID01: two fields");
   TestBit.is_true(id_of(fld(u, "a")) == t, "ID01: a reference has its target's id");
   TestBit.is_true(id_of(anvil_value_get_element(l, 1)) == t, "ID01: an array element");
   TestBit.is_true(id_of(fld(anvil_value_get_element(l, 2), "x")) == t, "ID01: nested in an inline object");
   TestBit.is_true(id_of(anvil_value_get_element(r, 0)) == t, "ID01: a tuple element");
   TestBit.is_true(id_of(anvil_value_get_element(l, 2)) != t, "ID01: the inline object is another value");
   TestBit.is_true(id_of(anvil_value_get_element(r, 1)) != t, "ID01: a scalar is another value");
   anvil_dispose(d);
}

static void test_id02_reference_chains_and_inheritance(void) {
   anvil_document d = load("#!aml\nn := 7;\nm := $n;\no := $m;\nshared := { z := 1; };\nbase := { s := $shared; p := { q := 2; }; };\n"
                           "d1 : base := { own := 3; };\nd2 : base := { own2 := 4; };\n");
   if (!d) {
      return;
   }
   TestBit.is_true(id_of(top(d, "o")) == id_of(top(d, "n")), "ID02: a reference to a reference");
   TestBit.is_true(id_of(top(d, "m")) == id_of(top(d, "n")), "ID02: the middle one");
   anvil_value d1 = top(d, "d1"), d2 = top(d, "d2");
   TestBit.is_true(id_of(fld(d1, "s")) == id_of(fld(d2, "s")), "ID02: an inherited reference");
   TestBit.is_true(id_of(fld(d1, "s")) == id_of(top(d, "shared")), "ID02: its target");
   TestBit.is_true(id_of(fld(d1, "p")) == id_of(fld(d2, "p")), "ID02: an inherited inline object");
   TestBit.is_true(id_of(fld(d1, "own")) != id_of(fld(d2, "s")), "ID02: an own field");
   anvil_dispose(d);
}

static void test_id03_distinct_values_and_the_root(void) {
   anvil_document d = load("#!aml\na := 5;\nb := 5;\nc := { k := 5; };\ne := { k := 5; };\nn1 := null;\nn2 := null;\n");
   if (!d) {
      return;
   }
   TestBit.is_true(id_of(top(d, "a")) != id_of(top(d, "b")), "ID03: equal scalars");
   TestBit.is_true(id_of(top(d, "c")) != id_of(top(d, "e")), "ID03: equal objects");
   TestBit.is_true(id_of(fld(top(d, "c"), "k")) != id_of(fld(top(d, "e"), "k")), "ID03: equal fields");
   TestBit.is_true(id_of(top(d, "n1")) == id_of(top(d, "n1")), "ID03: a null is stable");
   TestBit.is_true(id_of(top(d, "n1")) != id_of(top(d, "n2")), "ID03: two nulls");
   anvil_dispose(d);
   anvil_document f = anvil_parse_value_fragment("[ 1, 2 ]", 8);
   if (f) {
      anvil_value root = anvil_document_get_fragment_value(f);
      TestBit.is_true(id_of(root) == id_of(anvil_document_get_fragment_value(f)), "ID03: the root has an id");
      TestBit.is_true(id_of(root) != id_of(anvil_value_get_element(root, 0)), "ID03: root differs from its element");
      anvil_dispose(f);
   }
}

static void test_id04_value_less_and_null_arguments(void) {
   anvil_document d = load("#!aml\nt := { k := 1; };\nlost := $nothere;\nloop1 := $loop2;\nloop2 := $loop1;\n");
   if (!d) {
      return;
   }
   uint64_t sentinel = 0xDEADBEEFCAFEF00DULL, out = sentinel;
   TestBit.is_false(anvil_value_get_id(top(d, "lost"), &out), "ID04: an unresolved reference has no id");
   TestBit.is_true(out == sentinel, "ID04: nothing written for it");
   TestBit.is_false(anvil_value_get_id(top(d, "loop1"), &out), "ID04: a reference cycle has no id");
   TestBit.is_true(out == sentinel, "ID04: nothing written for the cycle");
   TestBit.is_false(anvil_value_get_id(NULL, &out), "ID04: NULL handle");
   TestBit.is_true(out == sentinel, "ID04: nothing written for NULL");
   TestBit.is_false(anvil_value_get_id(top(d, "t"), NULL), "ID04: NULL out");
   anvil_value tv = top(d, "t");
   TestBit.is_true(Value.get_id(tv, &out) && out != sentinel, "ID04: through the vtable");
   TestBit.is_true(out != (uint64_t)(uintptr_t)tv, "ID04: the id is not the node address");
   anvil_dispose(d);
}

static void test_id05_ids_are_stable(void) {
   anvil_document d = load("#!aml\nt := { k := 1; };\nu := [ $t, $t ];\n");
   anvil_document other = load("#!aml\nt := { k := 1; };\nu := [ $t, $t ];\n");
   if (!d || !other) {
      return;
   }
   uint64_t first = id_of(top(d, "t")), u0 = id_of(anvil_value_get_element(top(d, "u"), 0));
   anvil_dispose(other);
   anvil_document more = load("#!aml\nx := [ 1, 2, 3 ];\n");
   for (int i = 0; i < 5; i++) {
      TestBit.is_true(id_of(top(d, "t")) == first, "ID05: repeated reads");
   }
   TestBit.is_true(id_of(anvil_value_get_element(top(d, "u"), 1)) == u0, "ID05: unchanged by other loads");
   anvil_dispose(more);
   anvil_dispose(d);
}

static void test_id06_two_live_documents_do_not_collide(void) {
   const char *text = "#!aml\nt := { k := 1; };\nu := $t;\n";
   anvil_document d1 = load(text), d2 = load(text);
   if (!d1 || !d2) {
      return;
   }
   TestBit.is_true(id_of(top(d1, "t")) != id_of(top(d2, "t")), "ID06: two live loads of one text");
   TestBit.is_false(anvil_value_same_as(top(d1, "t"), top(d2, "t")),
                    "ID06: not the same value across two loads (today's rule: a load owns its values)");
   TestBit.is_true(id_of(top(d1, "u")) == id_of(top(d1, "t")), "ID06: within a load a reference has its target's id");
   anvil_dispose(d1);
   anvil_dispose(d2);
}

#define PAIR_CAP 512
static anvil_value g_all[PAIR_CAP];
static size_t g_all_n;

static void collect(anvil_value v) {
   if (!v || g_all_n >= PAIR_CAP) {
      return;
   }
   g_all[g_all_n++] = v;
   anvil_value_type t = anvil_value_get_type(v);
   if (t == ANVIL_VALUE_ARRAY || t == ANVIL_VALUE_TUPLE) {
      for (size_t i = 0; i < anvil_value_get_count(v); i++) {
         collect(anvil_value_get_element(v, i));
      }
   } else if (t == ANVIL_VALUE_OBJECT) {
      for (size_t i = 0; i < anvil_value_get_count(v); i++) {
         collect(anvil_statement_get_value(anvil_value_get_statement(v, i)));
      }
   }
}

static void test_id07_id_equality_is_same_as_for_every_pair(void) {
   anvil_document d = load("#!aml\nshared := { z := 1; };\nbase := { s := $shared; p := { q := 2; }; };\n"
                           "d1 : base := { own := 3; };\nl := [ $shared, $shared, 5, 5, [ 1 ], ( 1, 2 ) ];\n"
                           "n := 7;\nm := $n;\nr := ( $m, $n, $l );\nlost := $nothere;\n");
   if (!d) {
      return;
   }
   g_all_n = 0;
   anvil_statement_iterator it = anvil_document_get_statements(d);
   anvil_statement s = NULL;
   while (anvil_statement_iterator_next(it, &s)) {
      collect(anvil_statement_get_value(s));
   }
   anvil_statement_iterator_dispose(it);
   TestBit.is_true(g_all_n > 20, "ID07: a document of more than twenty handles");
   size_t bad = 0, same = 0, addr_leaks = 0;
   for (size_t i = 0; i < g_all_n; i++) {
      for (size_t j = 0; j < g_all_n; j++) {
         uint64_t a = 0, b = 0;
         bool ha = anvil_value_get_id(g_all[i], &a), hb = anvil_value_get_id(g_all[j], &b);
         bool sa = anvil_value_same_as(g_all[i], g_all[j]);
         if (ha && j == 0) {
            addr_leaks += a == (uint64_t)(uintptr_t)g_all[i];
         }
         if (ha && hb) {
            bad += (a == b) != sa;
         } else if (g_all[i] != g_all[j]) {
            bad += sa; // a value-less handle is only the same as itself
         }
         same += sa && i != j;
      }
   }
   TestBit.is_equal_int(0, (long long)bad, "ID07: id equality is same_as for every pair");
   TestBit.is_true(same > 4, "ID07: the document does share values");
   TestBit.is_equal_int(0, (long long)addr_leaks, "ID07: no id is the address of its handle");
   anvil_dispose(d);
}

/* ---------------------------------------------------------------------- *
 * WK - memoising walkers on the doubling shape
 * ---------------------------------------------------------------------- */

#define MEMO_CAP 4096
static uint64_t g_memo[MEMO_CAP];
static bool g_used[MEMO_CAP];
static size_t g_visits, g_distinct;

static bool memo_insert(uint64_t id) { // false when already present
   size_t h = (size_t)((id >> 4) * 0x9E3779B97F4A7C15ULL) & (MEMO_CAP - 1);
   while (g_used[h]) {
      if (g_memo[h] == id) {
         return false;
      }
      h = (h + 1) & (MEMO_CAP - 1);
   }
   g_used[h] = true;
   g_memo[h] = id;
   g_distinct++;
   return true;
}

static void walk(anvil_value v) {
   if (++g_visits > 100000) {
      return;
   }
   uint64_t id;
   if (!anvil_value_get_id(v, &id) || !memo_insert(id)) {
      return;
   }
   anvil_value_type t = anvil_value_get_type(v);
   if (t == ANVIL_VALUE_ARRAY) {
      for (size_t i = 0; i < anvil_value_get_count(v); i++) {
         walk(anvil_value_get_element(v, i));
      }
   } else if (t == ANVIL_VALUE_OBJECT) {
      for (size_t i = 0; i < anvil_value_get_count(v); i++) {
         walk(anvil_statement_get_value(anvil_value_get_statement(v, i)));
      }
   }
}

static anvil_document doubling(int n) {
   char *text = malloc(64 + (size_t)n * 64);
   size_t len = (size_t)sprintf(text, "#!aml\nw0 := { leaf := 1; };\n");
   for (int k = 1; k <= n; k++) {
      len += (size_t)sprintf(text + len, "w%d := { and := [ $w%d, $w%d ]; };\n", k, k - 1, k - 1);
   }
   len += (size_t)sprintf(text + len, "where := $w%d;\n", n);
   anvil_document d = load(text);
   free(text);
   return d;
}

static void test_wk01_the_doubling_shape_walks_in_linear_work(void) {
   const int depth = 20;
   anvil_document d = doubling(depth);
   if (!d) {
      return;
   }
   memset(g_used, 0, sizeof g_used);
   g_visits = g_distinct = 0;
   walk(top(d, "where"));
   TestBit.is_equal_int(2 * depth + 2, (long long)g_distinct, "WK01: each w<k> and its array, then w0 and its leaf");
   TestBit.is_true(g_visits < 4 * (size_t)(depth + 2), "WK01: visits stay linear");
   anvil_dispose(d);
}

static size_t sameas_seen_n;
static anvil_value sameas_seen[256];

static void walk_same_as(anvil_value v) {
   if (++g_visits > 100000) {
      return;
   }
   for (size_t i = 0; i < sameas_seen_n; i++) {
      if (anvil_value_same_as(sameas_seen[i], v)) {
         return;
      }
   }
   if (sameas_seen_n >= 256) {
      return;
   }
   sameas_seen[sameas_seen_n++] = v;
   anvil_value_type t = anvil_value_get_type(v);
   if (t == ANVIL_VALUE_ARRAY) {
      for (size_t i = 0; i < anvil_value_get_count(v); i++) {
         walk_same_as(anvil_value_get_element(v, i));
      }
   } else if (t == ANVIL_VALUE_OBJECT) {
      for (size_t i = 0; i < anvil_value_get_count(v); i++) {
         walk_same_as(anvil_statement_get_value(anvil_value_get_statement(v, i)));
      }
   }
}

static void test_wk02_the_doubling_shape_walks_in_linear_work_with_same_as(void) {
   const int depth = 20;
   anvil_document d = doubling(depth);
   if (!d) {
      return;
   }
   sameas_seen_n = 0;
   g_visits = 0;
   walk_same_as(top(d, "where"));
   TestBit.is_equal_int(2 * depth + 2, (long long)sameas_seen_n, "WK02: the same distinct values");
   TestBit.is_true(g_visits < 4 * (size_t)(depth + 2), "WK02: visits stay linear");
   anvil_dispose(d);
}

int main(void) {
   TestBit.run_ex("SA01_two_references_to_one_target", NULL, test_sa01_two_references_to_one_target, th);
   TestBit.run_ex("SA02_arrays_and_tuples", NULL, test_sa02_arrays_and_tuples, th);
   TestBit.run_ex("SA03_reference_to_reference_and_scalar_target", NULL,
                  test_sa03_reference_to_reference_and_scalar_target, th);
   TestBit.run_ex("SA04_inherited_fields", NULL, test_sa04_inherited_fields, th);
   TestBit.run_ex("SA05_every_kind_and_the_root", NULL, test_sa05_every_kind_and_the_root, th);
   TestBit.run_ex("SA06_equal_but_distinct_values", NULL, test_sa06_equal_but_distinct_values, th);
   TestBit.run_ex("SA07_value_less_handles", NULL, test_sa07_value_less_handles, th);
   TestBit.run_ex("SA08_two_documents_and_two_loads", NULL, test_sa08_two_documents_and_two_loads, th);
   TestBit.run_ex("SA09_null_arguments", NULL, test_sa09_null_arguments, th);
   TestBit.run_ex("ID01_shared_targets", NULL, test_id01_shared_targets, th);
   TestBit.run_ex("ID02_reference_chains_and_inheritance", NULL, test_id02_reference_chains_and_inheritance, th);
   TestBit.run_ex("ID03_distinct_values_and_the_root", NULL, test_id03_distinct_values_and_the_root, th);
   TestBit.run_ex("ID04_value_less_and_null_arguments", NULL, test_id04_value_less_and_null_arguments, th);
   TestBit.run_ex("ID05_ids_are_stable", NULL, test_id05_ids_are_stable, th);
   TestBit.run_ex("ID06_two_live_documents_do_not_collide", NULL, test_id06_two_live_documents_do_not_collide, th);
   TestBit.run_ex("ID07_id_equality_is_same_as_for_every_pair", NULL,
                  test_id07_id_equality_is_same_as_for_every_pair, th);
   TestBit.run_ex("WK01_the_doubling_shape_walks_in_linear_work", NULL,
                  test_wk01_the_doubling_shape_walks_in_linear_work, th);
   TestBit.run_ex("WK02_the_doubling_shape_walks_in_linear_work_with_same_as", NULL,
                  test_wk02_the_doubling_shape_walks_in_linear_work_with_same_as, th);
   return TestBit.report();
}
