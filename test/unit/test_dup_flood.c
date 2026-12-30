/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * test_dup_flood.c - BR-2612-anvl-parser-006: the duplicate checks of    *
 * the parser must stay linear for names that share their first 8 bytes   *
 * and their length. The growth cases compare CPU time against a control  *
 * of the same size in the same run, so a loaded machine scales both.     *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "errors.h"
#include "testbit.h"
// ----------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void th(void) {}

typedef struct {
   char *p;
   size_t len, cap;
} text;

static void add(text *t, const char *s) {
   size_t n = strlen(s);
   if (t->len + n + 1 > t->cap) {
      t->cap = (t->len + n + 1) * 2;
      t->p = realloc(t->p, t->cap);
   }
   memcpy(t->p + t->len, s, n + 1);
   t->len += n;
}

// Name i: `shared` puts the same 8 bytes first ("property00000001"), else the digits go first, so
// that every name's first 8 bytes differ. Both are 16 bytes long.
static void name_of(char out[32], bool shared, size_t i) {
   if (shared) {
      snprintf(out, 32, "property%08zu", i);
   } else {
      snprintf(out, 32, "p%07zuproperty", i);
   }
}

static double cpu_now(void) {
   struct timespec t;
   clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
   return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// The flooding run may cost a few times the control, never a multiple that grows with n.
static bool expect_linear(double flood, double control, double slack, size_t n, const char *msg) {
   fprintf(stderr, "[growth] %s n=%zu: flood %.3f s, control %.3f s (%.1fx)\n", msg, n, flood, control,
           flood / (control > 0 ? control : 1e-9));
   bool ok = flood < control * 6 + slack;
   TestBit.is_true(ok, msg);
   return ok;
}

static double time_load(const text *src, const char *msg) {
   double t0 = cpu_now();
   anvil_document d = anvil_load_buffer(src->p, src->len);
   TestBit.is_false(anvil_has_errors(d), msg);
   anvil_dispose(d);
   return cpu_now() - t0;
}

static void expect_error(const text *src, anvl_err_code code, size_t line, size_t col, const char *msg) {
   anvil_document d = anvil_load_buffer(src->p, src->len);
   anvil_error e = anvil_document_get_error(d);
   TestBit.is_not_null(e, msg);
   TestBit.is_equal_int((long long)code, (long long)anvil_error_get_code(e), msg);
   TestBit.is_equal_int((long long)line, (long long)anvil_error_get_line(e), msg);
   TestBit.is_equal_int((long long)col, (long long)anvil_error_get_column(e), msg);
   anvil_dispose(d);
}

/* ---------------------------------------------------------------------- *
 * MF01/MF02 - object members (4001), BR-2612-anvl-parser-006
 * ---------------------------------------------------------------------- */
static text object_of(const char *open, bool shared, size_t n) {
   text t = {0};
   add(&t, "#!aml\n");
   add(&t, open);
   for (size_t i = 0; i < n; i++) {
      char name[32], line[48];
      name_of(name, shared, i);
      snprintf(line, sizeof line, "%s := 1;\n", name);
      add(&t, line);
   }
   return t;
}

static void member_growth(const char *open, const char *msg) {
   static const size_t sizes[] = {20000, 40000, 80000, 160000};
   for (size_t s = 0; s < 4; s++) {
      text flood = object_of(open, true, sizes[s]), control = object_of(open, false, sizes[s]);
      add(&flood, "};\n");
      add(&control, "};\n");
      double tc = time_load(&control, msg);
      double tf = time_load(&flood, msg);
      bool ok = expect_linear(tf, tc, 0.4, sizes[s], msg);
      free(flood.p);
      free(control.p);
      if (!ok) {
         break; // the bigger sizes would only take longer to say the same
      }
   }
}

// A repeat after `before` members, of the first or the last of them, is 4001 at the first repeat.
static void member_positions(const char *open, const char *msg) {
   static const size_t befores[] = {1, 15, 16, 17, 63, 64, 65, 66, 67, 100, 200, 5000};
   for (size_t b = 0; b < sizeof befores / sizeof *befores; b++) {
      for (int last = 0; last < 2; last++) {
         size_t n = befores[b], again = last ? n - 1 : 0;
         text t = object_of(open, true, n);
         char name[32], line[96];
         name_of(name, true, again);
         snprintf(line, sizeof line, "  %s := 2;\n", name);
         add(&t, line);
         add(&t, line); // a second repeat: the first is the one reported
         add(&t, "};\n");
         // line 1 is the shebang, line 2 opens the object, members follow from line 3
         expect_error(&t, ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT, n + 3, 3, msg);
         free(t.p);
      }
   }
}

static void test_mf01_members_assignment(void) {
   member_growth("x := {\n", "assignment form");
   member_positions("x := {\n", "assignment form, first repeat");
}

static void test_mf02_members_block(void) {
   member_growth("x {\n", "block form");
   member_positions("x {\n", "block form, first repeat");
}

int main(void) {
   TestBit.run_ex("MF01_members_assignment", NULL, test_mf01_members_assignment, th);
   TestBit.run_ex("MF02_members_block", NULL, test_mf02_members_block, th);
   return TestBit.report();
}
