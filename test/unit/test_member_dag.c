/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_member_dag.c - BR-2612-anvl-resolve-001 phase 4: the reference-   *
 * cycle check (4054) and the expansion budget (4055) run over the shared *
 * view structure. Their answers are those of a walker over the resolved  *
 * document (checked by brute force), and their cost is linear in what    *
 * the document writes, not in what it resolves to.                       *
 * ANVL_DAG_SEED=n changes the random cases.                              *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "internal/members.h"
#include "internal/module.h"
#include "internal/source.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <sigma/farray.h>
#include <sigma/list.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void th(void) { (void)reset_context_spec_defaults(NULL); }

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

static uint64_t rng_state;

static uint32_t rnd(uint32_t below) {
   rng_state ^= rng_state << 13;
   rng_state ^= rng_state >> 7;
   rng_state ^= rng_state << 17;
   return (uint32_t)(rng_state % below);
}

/* ---------------------------------------------------------------------- *
 * Random documents: objects o0..o(n-1), each maybe derived from a lower one, with overrides, references, nested objects
 * and arrays. `forward`: a reference may name any object (cycles), else only a lower one (none).
 * ---------------------------------------------------------------------- */
typedef struct {
   int objects, pool, own; // at most
   int chain_percent, ref_percent;
   bool forward;
} shape;

static void put_value(text *t, const shape *s, int i, int depth);

static void put_members(text *t, const shape *s, int i, int depth, int count) {
   int start = (int)rnd((uint32_t)s->pool), step = 1;
   for (int k = 0; k < count && k < s->pool; k++) {
      put(t, " m%d := ", (start + k * step) % s->pool);
      put_value(t, s, i, depth);
      put(t, ";");
   }
}

static void put_value(text *t, const shape *s, int i, int depth) {
   uint32_t r = rnd(100);
   if ((int)r < s->ref_percent) {
      int limit = s->forward ? s->objects : i;
      if (limit == 0 || rnd(4) == 0) {
         put(t, rnd(5) ? "$t" : "$nothing");
      } else {
         put(t, "$o%u", rnd((uint32_t)limit));
      }
   } else if (r < 70 || depth >= 2) {
      put(t, rnd(2) ? "1" : "word");
   } else if (r < 80) {
      put(t, "{");
      put_members(t, s, i, depth + 1, 1 + (int)rnd(3));
      put(t, " }");
   } else if (r < 90) {
      put(t, "[");
      put_value(t, s, i, depth + 1);
      put(t, ", ");
      put_value(t, s, i, depth + 1);
      put(t, "]");
   } else {
      put(t, "(");
      put_value(t, s, i, depth + 1);
      put(t, ", ");
      put_value(t, s, i, depth + 1);
      put(t, ")");
   }
}

// The statements in a random order. Every object number below `objects` exists.
static char *document(const shape *s) {
   int n = s->objects;
   int *base = malloc((size_t)n * sizeof *base), *order = malloc((size_t)n * sizeof *order);
   char *block = calloc((size_t)n, 1);
   for (int i = 0; i < n; i++) {
      base[i] = i && rnd(6) ? ((int)rnd(100) < s->chain_percent ? i - 1 : (int)rnd((uint32_t)i)) : -1;
      block[i] = rnd(5) == 0;
      int j = (int)rnd((uint32_t)i + 1);
      order[i] = order[j];
      order[j] = i;
   }
   for (int i = 0; i < n; i++) {
      if (base[i] >= 0) {
         block[base[i]] = 0;
      }
   }
   text t = {0};
   put(&t, "#!aml\nt := 7;\n");
   for (int k = 0; k < n; k++) {
      int i = order[k];
      put(&t, "o%d", i);
      if (base[i] >= 0) {
         put(&t, " : o%d", base[i]);
      }
      put(&t, block[i] ? " {" : " := {");
      put_members(&t, s, i, 0, 1 + (int)rnd((uint32_t)s->own));
      put(&t, " };\n");
   }
   free(base);
   free(order);
   free(block);
   return t.p;
}

typedef struct {
   module_context ctx;
   module_document doc;
   anvl_err_code err;
} loaded;

static bool load(const char *src, uint64_t budget, loaded *l) {
   *l = (loaded){0};
   l->doc = setup_amp_doc(src, &l->ctx);
   anvl_err_code err = ANVL_ERR_NONE;
   if (!l->doc || ANVL_RES_OK != doc_parse_body(l->doc, &err)) {
      return false;
   }
   l->ctx->max_expanded = budget;
   (void)mod_resolve_context(l->ctx, &l->err);
   return true;
}

static void unload(loaded *l) {
   if (l->ctx) {
      mod_ctx_dispose(l->ctx);
   }
}

static usize statements(const loaded *l) { return (usize)FArray.capacity(l->doc->body, sizeof(anvl_statement)); }

static anvl_statement statement(const loaded *l, usize i) {
   anvl_statement s = NULL;
   FArray.get(l->doc->body, (int)i, sizeof(anvl_statement), (object *)&s);
   return s;
}

/* ---------------------------------------------------------------------- *
 * The brute force: a walker over the resolved document, through the seam
 * ---------------------------------------------------------------------- */
#define SIZE_CAP 40000

// The number of value nodes a walker visits from v, a reference counting as its target; SIZE_CAP or more stops.
static uint64_t walk_size(anvl_value v, uint64_t so_far) {
   if (v->type == ANVL_VALUE_VARREF) {
      return v->varref.resolved ? walk_size(v->varref.resolved, so_far) : so_far + 1;
   }
   so_far++;
   if (v->type == ANVL_VALUE_OBJECT) {
      anvl_member_cursor c = anvl_members_cursor(v);
      for (anvl_statement m = NULL; so_far < SIZE_CAP && anvl_members_next(&c, &m);) {
         so_far = walk_size(m->value, so_far);
      }
   } else if (v->type == ANVL_VALUE_ARRAY || v->type == ANVL_VALUE_TUPLE) {
      list items = anvl_elements(v);
      for (usize k = 0; so_far < SIZE_CAP && k < List.size(items); k++) {
         anvl_value e = NULL;
         List.get(items, k, (object *)&e);
         so_far = walk_size(e, so_far);
      }
   }
   return so_far;
}

typedef struct {
   usize from, to;
   const char *at; // the `$`
} edge;

typedef struct {
   edge *e;
   usize n, cap;
} edges;

static void walk_refs(const loaded *l, anvl_value v, usize from, edges *out) {
   if (v->type == ANVL_VALUE_VARREF) {
      for (usize t = 0; v->varref.resolved && t < statements(l); t++) {
         if (statement(l, t)->value == v->varref.resolved) {
            if (out->n == out->cap) {
               out->cap = out->cap * 2 + 64;
               out->e = realloc(out->e, out->cap * sizeof *out->e);
            }
            out->e[out->n++] = (edge){from, t, v->text.start};
         }
      }
   } else if (v->type == ANVL_VALUE_OBJECT) {
      anvl_member_cursor c = anvl_members_cursor(v);
      for (anvl_statement m = NULL; anvl_members_next(&c, &m);) {
         walk_refs(l, m->value, from, out);
      }
   } else if (v->type == ANVL_VALUE_ARRAY || v->type == ANVL_VALUE_TUPLE) {
      list items = anvl_elements(v);
      for (usize k = 0; k < List.size(items); k++) {
         anvl_value e = NULL;
         List.get(items, k, (object *)&e);
         walk_refs(l, e, from, out);
      }
   }
}

// The `$` a walker's cycle is reported at, NULL when there is no cycle.
static const char *brute_cycle(const loaded *l) {
   usize n = statements(l);
   edges all = {0};
   for (usize s = 0; s < n; s++) {
      walk_refs(l, statement(l, s)->value, s, &all);
   }
   char *reach = calloc(n * n, 1);
   for (usize k = 0; k < all.n; k++) {
      reach[all.e[k].from * n + all.e[k].to] = 1;
   }
   for (usize m = 0; m < n; m++) {
      for (usize a = 0; a < n; a++) {
         for (usize b = 0; reach[a * n + m] && b < n; b++) {
            reach[a * n + b] |= reach[m * n + b];
         }
      }
   }
   const char *best = NULL;
   for (usize k = 0; k < all.n; k++) {
      bool cycle = all.e[k].to == all.e[k].from || reach[all.e[k].to * n + all.e[k].from];
      if (cycle && (!best || all.e[k].at < best)) {
         best = all.e[k].at;
      }
   }
   free(reach);
   free(all.e);
   return best;
}

static uint64_t seed_of(uint64_t seed) {
   const char *given = getenv("ANVL_DAG_SEED");
   return given ? strtoull(given, NULL, 0) : seed;
}

static void budget_oracle(const char *what, const shape *s, int cases, uint64_t seed) {
   seed = seed_of(seed);
   const char *failed = NULL;
   int counted = 0, k = 0;
   for (; !failed && k < cases; k++) {
      rng_state = (seed + (uint64_t)k) * 0x9E3779B97F4A7C15ull | 1;
      char *src = document(s);
      loaded l;
      if (!load(src, 0, &l) || l.err != ANVL_ERR_NONE) {
         failed = "load";
      }
      uint64_t size = 0;
      for (usize i = 0; !failed && size < SIZE_CAP && i < statements(&l); i++) {
         size = walk_size(statement(&l, i)->value, size);
      }
      unload(&l);
      if (!failed && size < SIZE_CAP) {
         counted++;
         loaded at, below;
         if (!load(src, size, &at) || at.err != ANVL_ERR_NONE) {
            failed = "refused at its size";
         }
         if (!load(src, size - 1, &below) || below.err != ANVL_ERR_RESOLVER_EXPANSION_LIMIT) {
            failed = "accepted one below its size";
         }
         unload(&at);
         unload(&below);
      }
      free(src);
   }
   fprintf(stderr, "[oracle] budget, %s: %d documents, %d counted exactly%s%s (seed %llu)\n", what, k, counted,
           failed ? " FAILED: " : "", failed ? failed : "", (unsigned long long)(seed + (uint64_t)(k - 1)));
   TestBit.is_true(!failed && counted > cases / 2, what);
}

static void cycle_oracle(const char *what, const shape *s, int cases, uint64_t seed) {
   seed = seed_of(seed);
   const char *failed = NULL;
   int cycles = 0, k = 0;
   for (; !failed && k < cases; k++) {
      rng_state = (seed + (uint64_t)k) * 0x9E3779B97F4A7C15ull | 1;
      char *src = document(s);
      loaded l;
      if (!load(src, 0, &l)) {
         failed = "load";
      } else {
         const char *at = brute_cycle(&l);
         if (!at) {
            failed = l.err == ANVL_ERR_NONE ? NULL : "an error with no cycle";
         } else if (l.err != ANVL_ERR_RESOLVER_REFERENCE_CYCLE) {
            failed = "a cycle not reported";
         } else {
            cycles++;
            const char *base = (const char *)Source.data(l.doc->source);
            usize line = 1, col = 1;
            for (const char *p = base; p < at; p++) {
               col = *p == '\n' ? 1 : col + 1;
               line += *p == '\n';
            }
            anvl_error e = anvl_error_get(l.ctx->errors, 0);
            failed = e && e->line == line && e->column == col ? NULL : "reported at another reference";
         }
      }
      unload(&l);
      free(src);
   }
   fprintf(stderr, "[oracle] cycle, %s: %d documents, %d with a cycle%s%s (seed %llu)\n", what, k, cycles,
           failed ? " FAILED: " : "", failed ? failed : "", (unsigned long long)(seed + (uint64_t)(k - 1)));
   TestBit.is_true(!failed && cycles > 0, what);
}

static void test_dg01_budget_is_the_walker_count(void) {
   budget_oracle("small views", &(shape){6, 5, 3, 60, 25, false}, 600, 0xda60001);
   budget_oracle("large views", &(shape){14, 40, 12, 70, 6, false}, 300, 0xda60002);
   budget_oracle("deep chains, few names", &(shape){40, 24, 3, 97, 4, false}, 200, 0xda60003);
}

static void test_dg02_cycle_is_the_walker_cycle(void) {
   cycle_oracle("small views", &(shape){6, 5, 3, 60, 12, true}, 1500, 0xda60004);
   cycle_oracle("large views", &(shape){14, 40, 12, 70, 2, true}, 600, 0xda60005);
   cycle_oracle("deep chains", &(shape){40, 24, 3, 97, 2, true}, 400, 0xda60006);
}

/* ---------------------------------------------------------------------- *
 * Growth
 * ---------------------------------------------------------------------- */
typedef enum {
   CHAIN_REFS,     // b_i : b_(i-1) := { m_i := $t }
   WIDE_REFS,      // a base of n references, n derivations of one member
   CHAIN_UNRELATED // a chain with no reference, and one elsewhere
} growth;

static char *growth_doc(growth g, int n) {
   text t = {0};
   put(&t, "#!aml\nt := 1;\no0 := {");
   for (int i = 0; i < (g == WIDE_REFS ? n : 1); i++) {
      put(&t, g == CHAIN_UNRELATED ? " m%d := 1;" : " m%d := $t;", i);
   }
   put(&t, " };\n");
   for (int i = 1; i < n; i++) {
      put(&t, "o%d : o%d := { m%d := %s; };\n", i, g == WIDE_REFS ? 0 : i - 1, i, g == CHAIN_REFS ? "$t" : "1");
   }
   if (g == CHAIN_UNRELATED) {
      put(&t, "r := $t;\n");
   }
   return t.p;
}

static double cpu_now(void) {
   struct timespec ts;
   clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
   return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

// One resolution: the work the check did (edges for 4054, steps for the budget) and its CPU seconds.
static bool measure(growth g, int n, uint64_t budget, usize *work, double *seconds) {
   char *src = growth_doc(g, n);
   loaded l = {0};
   l.doc = setup_amp_doc(src, &l.ctx);
   anvl_err_code err = ANVL_ERR_NONE;
   bool ok = l.doc && ANVL_RES_OK == doc_parse_body(l.doc, &err);
   if (ok) {
      l.ctx->max_expanded = budget;
      anvl_resolver_last_edges = 0;
      anvl_expansion_last_work = 0;
      double t = cpu_now();
      ok = ANVL_RES_OK == mod_resolve_context(l.ctx, &err);
      *seconds = cpu_now() - t;
      *work = budget ? anvl_expansion_last_work : anvl_resolver_last_edges;
   }
   unload(&l);
   free(src);
   return ok;
}

// Eight times the document, the work under 16 times: n log n gives about 11, a walk of what is resolved 64.
static void expect_linear_work(growth g, uint64_t budget, const char *what) {
   usize small = 0, big = 0;
   double seconds = 0;
   bool ok = measure(g, 500, budget, &small, &seconds) && measure(g, 4000, budget, &big, &seconds);
   fprintf(stderr, "[growth] %s: work %zu at 500, %zu at 4000 (%.1fx)\n", what, small, big,
           small ? (double)big / (double)small : 0.0);
   TestBit.is_true(ok, "both load");
   TestBit.is_true(small > 0 && big <= 16 * small, what);
}

static void test_dg03_cycle_check_chain(void) { expect_linear_work(CHAIN_REFS, 0, "4054, a chain of references"); }
static void test_dg04_cycle_check_wide(void) { expect_linear_work(WIDE_REFS, 0, "4054, a wide base of references"); }
static void test_dg05_budget_chain(void) { expect_linear_work(CHAIN_REFS, UINT64_MAX / 2, "4055, a chain"); }
static void test_dg06_budget_wide(void) { expect_linear_work(WIDE_REFS, UINT64_MAX / 2, "4055, a wide base"); }

// No inherited member holds a reference, so the check's edges say nothing: its time does.
static void test_dg07_cycle_check_time(void) {
   usize work = 0;
   double small = 1e9, big = 1e9, s = 0;
   bool ok = true;
   for (int r = 0; r < 3; r++) {
      ok = ok && measure(CHAIN_UNRELATED, 2000, 0, &work, &s);
      small = s < small ? s : small;
   }
   ok = ok && measure(CHAIN_UNRELATED, 16000, 0, &work, &big);
   fprintf(stderr, "[growth] 4054, a chain beside one reference: %.4f s at 2000, %.4f s at 16000 (%.1fx)\n", small, big,
           big / (small > 0.001 ? small : 0.001));
   TestBit.is_true(ok, "both load");
   TestBit.is_true(big < 24.0 * (small > 0.005 ? small : 0.005), "8 times the chain, near 8 times the time");
}

int main(void) {
   TestBit.run_ex("DG01_budget_is_the_walker_count", NULL, test_dg01_budget_is_the_walker_count, th);
   TestBit.run_ex("DG02_cycle_is_the_walker_cycle", NULL, test_dg02_cycle_is_the_walker_cycle, th);
   TestBit.run_ex("DG03_cycle_check_chain", NULL, test_dg03_cycle_check_chain, th);
   TestBit.run_ex("DG04_cycle_check_wide", NULL, test_dg04_cycle_check_wide, th);
   TestBit.run_ex("DG05_budget_chain", NULL, test_dg05_budget_chain, th);
   TestBit.run_ex("DG06_budget_wide", NULL, test_dg06_budget_wide, th);
   TestBit.run_ex("DG07_cycle_check_time", NULL, test_dg07_cycle_check_time, th);
   return TestBit.report();
}
