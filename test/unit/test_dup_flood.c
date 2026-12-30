/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * test_dup_flood.c - BR-2612-anvl-parser-006/007: the duplicate checks of*
 * object members (4001) and attribute keys (4013, and the builder's)     *
 * must stay linear. The growth cases compare CPU time against a control  *
 * of the same size in the same run, so a loaded machine scales both.     *
 * ********************************************************************** */

#include "anvil_builder.h"
#include "anvil_flat.h"
#include "../../src/writer/grammar.h"
#include "errors.h"
#include "internal/parser.h"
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

/* ---------------------------------------------------------------------- *
 * AK01/AK02 - attribute keys (4013), BR-2612-anvl-parser-007
 * ---------------------------------------------------------------------- */
// `open`, then one key a line: keys [from, from + n), each followed by a comma except the last.
static void add_keys(text *t, size_t from, size_t n) {
   for (size_t i = from; i < from + n; i++) {
      char name[32], line[48];
      name_of(name, true, i);
      snprintf(line, sizeof line, "%s%s\n", name, i + 1 < from + n ? "," : "");
      add(t, line);
   }
}

// The control for `n` attributes: the same keys, 8 to a statement.
static text spread_attributes(size_t n) {
   text t = {0};
   add(&t, "#!aml\n");
   for (size_t i = 0; i < n; i += 8) {
      char line[32];
      snprintf(line, sizeof line, "s%zu @[\n", i);
      add(&t, line);
      add_keys(&t, i, 8);
      add(&t, "] := 1;\n");
   }
   return t;
}

static void attribute_growth(const char *open, const char *close, const char *msg) {
   static const size_t sizes[] = {10000, 40000, 80000};
   for (size_t s = 0; s < 3; s++) {
      text flood = {0}, control = spread_attributes(sizes[s]);
      add(&flood, "#!aml\n");
      add(&flood, open);
      add_keys(&flood, 0, sizes[s]);
      add(&flood, close);
      double tc = time_load(&control, msg);
      double tf = time_load(&flood, msg);
      bool ok = expect_linear(tf, tc, 0.4, sizes[s], msg);
      free(flood.p);
      free(control.p);
      if (!ok) {
         break;
      }
   }
}

// A repeat after `before` keys, of the first or the last of them, is 4013 at the first repeat.
static void attribute_positions(const char *open, const char *split, const char *close, const char *msg) {
   static const size_t befores[] = {1, 2, 15, 16, 17, 18, 63, 64, 65, 66, 100, 1000};
   for (size_t b = 0; b < sizeof befores / sizeof *befores; b++) {
      for (int last = 0; last < 2; last++) {
         size_t n = befores[b];
         char name[32], line[64];
         name_of(name, true, last ? n - 1 : 0);
         text t = {0};
         add(&t, "#!aml\n");
         add(&t, open);
         add_keys(&t, 0, n);
         add(&t, split);
         snprintf(line, sizeof line, "  %s,\n", name);
         add(&t, line);
         add(&t, line); // a second repeat: the first is the one reported
         add(&t, "z\n");
         add(&t, close);
         // line 1 is the shebang, line 2 opens the block, keys follow from line 3; `split` is one line
         expect_error(&t, ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY, n + 4, 3, msg);
         free(t.p);
      }
   }
}

static void test_ak01_statement_attributes(void) {
   attribute_growth("s @[\n", "] := 1;\n", "statement attributes");
   attribute_positions("s @[\n", ",\n", "] := 1;\n", "statement attributes, first repeat");
}

static void test_ak02_module_attributes(void) {
   attribute_growth("@[\n", "]\nx := 1;\n", "module attributes");
   attribute_positions("@[\n", ",\n", "]\nx := 1;\n", "module attributes, first repeat");
   // and across blocks: the second block repeats a key of the first
   attribute_positions("@[\n", "]@[\n", "]\nx := 1;\n", "module attribute blocks, first repeat");
}

/* ---------------------------------------------------------------------- *
 * AK03/AK04 - the builder's attribute keys, BR-2612-anvl-parser-007
 * ---------------------------------------------------------------------- */
#define BUILDER_KEYS 32000

// Adds `n` keys, `per` to a member (member attributes) or all to the module header (`per` 0).
static double time_builder(size_t n, size_t per, bool header, const char *msg) {
   anvil_builder b = anvil_builder_new(ANVIL_WRITER_AML);
   anvil_member m = NULL;
   bool ok = true;
   double took = 0;
   for (size_t i = 0; i < n; i++) {
      char name[32];
      name_of(name, true, i);
      if (!header && i % per == 0) {
         char member[32];
         snprintf(member, sizeof member, "m%zu", i);
         m = anvil_builder_add(b, NULL, member, anvil_builder_int(b, 1));
      }
      double t0 = cpu_now();
      if (header) {
         ok = ok && anvil_builder_attribute(b, name, NULL);
      } else {
         ok = ok && anvil_builder_member_attribute(b, m, name, NULL);
      }
      took += cpu_now() - t0;
   }
   TestBit.is_true(ok, msg);
   anvil_builder_dispose(b);
   return took;
}

// A repeat after `n` keys is refused, whichever call gives the key, and the builder goes on.
static void builder_repeats(bool header, const char *msg) {
   static const size_t befores[] = {1, 15, 16, 17, 64, 65, 1000};
   for (size_t c = 0; c < sizeof befores / sizeof *befores; c++) {
      size_t n = befores[c];
      anvil_builder b = anvil_builder_new(ANVIL_WRITER_AML);
      anvil_member m = anvil_builder_add(b, NULL, "m", anvil_builder_int(b, 1));
      char name[32];
      for (size_t i = 0; i <= n; i++) {
         name_of(name, true, i);
         bool added = header ? anvil_builder_attribute(b, name, NULL)
                             : anvil_builder_member_attribute(b, m, name, NULL);
         TestBit.is_true(added, msg);
      }
      static const size_t which[] = {0, 1, 2}; // the first, the middle and the last key given
      for (size_t w = 0; w < 3; w++) {
         name_of(name, true, which[w] * n / 2);
         bool added = header ? anvil_builder_attribute(b, name, "1")
                             : anvil_builder_member_attribute(b, m, name, "1");
         TestBit.is_false(added, msg);
         TestBit.is_equal_int(ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY, anvil_builder_get_error(b), msg);
         added = header ? anvil_builder_attribute_string(b, name, "v", 1)
                        : anvil_builder_member_attribute_string(b, m, name, "v", 1);
         TestBit.is_false(added, msg);
         TestBit.is_equal_int(ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY, anvil_builder_get_error(b), msg);
      }
      name_of(name, true, n + 1);
      TestBit.is_true(header ? anvil_builder_attribute(b, name, NULL)
                             : anvil_builder_member_attribute(b, m, name, NULL),
                      msg);
      anvil_builder_dispose(b);
   }
}

static void test_ak03_builder_member_attributes(void) {
   double tc = time_builder(BUILDER_KEYS, 8, false, "control member attributes");
   double tf = time_builder(BUILDER_KEYS, BUILDER_KEYS, false, "one member's attributes");
   expect_linear(tf, tc, 0.1, BUILDER_KEYS, "builder member attributes");
   builder_repeats(false, "builder member attribute repeat");
}

static void test_ak04_builder_module_attributes(void) {
   double tc = time_builder(BUILDER_KEYS, 8, false, "control member attributes");
   double tf = time_builder(BUILDER_KEYS, 0, true, "module attributes");
   expect_linear(tf, tc, 0.1, BUILDER_KEYS, "builder module attributes");
   builder_repeats(true, "builder module attribute repeat");
}

/* ---------------------------------------------------------------------- *
 * MF03..MF05 - the keyed hash is for attacks: realistic name families must
 * stay on the cheap hash, and names that do collide must still switch
 * ---------------------------------------------------------------------- */
typedef enum { AS_MEMBERS, AS_STATEMENT_ATTRIBUTES, AS_MODULE_ATTRIBUTES } placement;

static text placed(placement where, char (*names)[32], size_t n) {
   static const char *const open[] = {"x := {\n", "s @[\n", "@[\n"};
   static const char *const close[] = {"};\n", "] := 1;\n", "]\nx := 1;\n"};
   text t = {0};
   add(&t, "#!aml\n");
   add(&t, open[where]);
   for (size_t i = 0; i < n; i++) {
      add(&t, names[i]);
      add(&t, where == AS_MEMBERS ? " := 1;\n" : i + 1 < n ? ",\n" : "\n");
   }
   add(&t, close[where]);
   return t;
}

// The switches to the keyed hash that loading `names` causes.
static size_t switches(placement where, char (*names)[32], size_t n) {
   text t = placed(where, names, n);
   size_t before = anvl_name_set_keyed_switches();
   time_load(&t, "the family loads");
   free(t.p);
   return anvl_name_set_keyed_switches() - before;
}

// The parser's hash of a name: FNV-1a over all of it, then the high half folded into the low.
static uint64_t parser_hash(const char *s) {
   uint64_t h = UINT64_C(14695981039346656037);
   for (; *s; s++) {
      h = (h ^ (unsigned char)*s) * UINT64_C(1099511628211);
   }
   return h ^ (h >> 32);
}

#define COLLIDERS 200

// Names whose hashes agree in their low 12 bits: one home slot in every table they can fill.
static char (*colliders(void))[32] {
   char(*names)[32] = malloc(COLLIDERS * sizeof *names);
   size_t found = 0;
   for (unsigned long i = 0; found < COLLIDERS; i++) {
      char name[32];
      snprintf(name, sizeof name, "c%lu", i);
      if ((parser_hash(name) & 0xFFF) == 0) {
         memcpy(names[found++], name, sizeof name);
      }
   }
   return names;
}

static void expect_switch(placement where) {
   char(*names)[32] = colliders();
   TestBit.is_equal_int(1, (long long)switches(where, names, COLLIDERS), "colliding names switch the set");
   free(names);
}

static const struct {
   const char *fmt;
   size_t n;
} families[] = {{"field%02zu", 66},   {"field_%zu", 10000}, {"attr%02zu", 99},  {"service_%zu", 10000},
                {"user%zu", 10000},   {"item_%zu", 10000},  {"id%zu", 100000},  {"f%zu", 100000},
                {"property%08zu", 20000}};

static void families_stay_cheap(placement where) {
   for (size_t f = 0; f < sizeof families / sizeof *families; f++) {
      size_t n = families[f].n;
      char(*names)[32] = malloc(n * sizeof *names);
      wg_nameset set = {0}; // the writer's and builder's set, over the same names
      for (size_t i = 0; i < n; i++) {
         snprintf(names[i], sizeof names[i], families[f].fmt, i + 1);
         wg_nameset_add(&set, names[i]);
      }
      TestBit.is_equal_int(0, (long long)switches(where, names, n), families[f].fmt);
      TestBit.is_false(set.keyed, families[f].fmt);
      wg_nameset_free(&set);
      free(names);
   }
}

static void test_mf03_member_families(void) {
   expect_switch(AS_MEMBERS);
   families_stay_cheap(AS_MEMBERS);
}

static void test_mf04_attribute_families(void) {
   expect_switch(AS_STATEMENT_ATTRIBUTES);
   families_stay_cheap(AS_STATEMENT_ATTRIBUTES);
   expect_switch(AS_MODULE_ATTRIBUTES);
   families_stay_cheap(AS_MODULE_ATTRIBUTES);
}

// After the switch 4001 and 4013 are still found, at the first repeat.
static void test_mf05_colliding_names(void) {
   static const anvl_err_code codes[] = {ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT,
                                         ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY,
                                         ANVL_ERR_PARSER_DUPLICATE_ATTRIBUTE_KEY};
   char(*names)[32] = colliders();
   for (int where = AS_MEMBERS; where <= AS_MODULE_ATTRIBUTES; where++) {
      expect_switch((placement)where);
      char(*again)[32] = malloc((COLLIDERS + 2) * sizeof *again);
      memcpy(again, names, COLLIDERS * sizeof *names);
      memcpy(again[COLLIDERS], names[0], sizeof *names);
      memcpy(again[COLLIDERS + 1], names[COLLIDERS - 1], sizeof *names);
      text t = placed((placement)where, again, COLLIDERS + 2);
      // line 1 is the shebang, line 2 opens, the names follow from line 3
      expect_error(&t, codes[where], COLLIDERS + 3, 1, "the first repeat among colliding names");
      free(t.p);
      free(again);
   }
   free(names);
}

int main(void) {
   TestBit.run_ex("MF01_members_assignment", NULL, test_mf01_members_assignment, th);
   TestBit.run_ex("MF02_members_block", NULL, test_mf02_members_block, th);
   TestBit.run_ex("AK01_statement_attributes", NULL, test_ak01_statement_attributes, th);
   TestBit.run_ex("AK02_module_attributes", NULL, test_ak02_module_attributes, th);
   TestBit.run_ex("AK03_builder_member_attributes", NULL, test_ak03_builder_member_attributes, th);
   TestBit.run_ex("AK04_builder_module_attributes", NULL, test_ak04_builder_module_attributes, th);
   TestBit.run_ex("MF03_member_families", NULL, test_mf03_member_families, th);
   TestBit.run_ex("MF04_attribute_families", NULL, test_mf04_attribute_families, th);
   TestBit.run_ex("MF05_colliding_names", NULL, test_mf05_colliding_names, th);
   return TestBit.report();
}
