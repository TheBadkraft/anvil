/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_hash_flood.c - BR-2612-anvl-core-001: names whose low hash bits   *
 * collide must not make insertion or lookup quadratic. The growth cases  *
 * compare CPU time against a control of the same size and shape, so a    *
 * loaded machine scales both sides.                                      *
 * ********************************************************************** */

#include "../../src/writer/grammar.h"
#include "anvil_builder.h"
#include "anvil_flat.h"
#include "anvil_schema.h"
#include "anvil_type_registry.h"
#include "anvil_types.h"
#include "anvil_writer.h"
#include "errors.h"
#include "internal/keyed_hash.h"
#include "testbit.h"
#include <sigma/map.h>
// ----------------
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static void th(void) {}

/* ---------------------------------------------------------------------- *
 * getrandom is wrapped at link time: ANVL_TEST_NO_GETRANDOM makes it fail
 * ---------------------------------------------------------------------- */
ssize_t __real_getrandom(void *buf, size_t len, unsigned int flags);
static int getrandom_refused;
ssize_t __wrap_getrandom(void *buf, size_t len, unsigned int flags);
ssize_t __wrap_getrandom(void *buf, size_t len, unsigned int flags) {
   if (getenv("ANVL_TEST_NO_GETRANDOM")) {
      getrandom_refused++;
      return -1;
   }
   return __real_getrandom(buf, len, flags);
}

/* ---------------------------------------------------------------------- *
 * Colliding names
 *
 * A name is 11 characters: an 8-character prefix that is different for every
 * name (so the object-member check, which looks at the first 8 bytes, is not
 * what is measured) and a 3-character suffix.
 * ---------------------------------------------------------------------- */
#define NAME_LEN 11
#define ALPHA "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
#define GENERATOR __attribute__((optimize("O2")))
typedef char name_t[NAME_LEN + 1];

#define FNV_OFFSET UINT64_C(14695981039346656037)
#define FNV_PRIME UINT64_C(1099511628211)

GENERATOR static uint64_t fnv_from(uint64_t h, const char *s, size_t len) {
   for (size_t i = 0; i < len; i++) {
      h = (h ^ (unsigned char)s[i]) * FNV_PRIME;
   }
   return h;
}

static void name_prefix(name_t out, size_t i) {
   out[0] = 'q';
   for (int k = 1; k < 8; k++) {
      out[k] = ALPHA[i % 62];
      i /= 62;
   }
}

// The control set: the same shape, hashes spread as usual.
static name_t *plain_names(size_t n, size_t first) {
   name_t *names = malloc(n * sizeof *names);
   for (size_t i = 0; i < n; i++) {
      name_prefix(names[i], first + i);
      memcpy(names[i] + 8, "zzz", 4);
   }
   return names;
}

// `n` names whose FNV-1a hash is `target` in the low `bits` bits: the step is invertible modulo a power of two,
// so the suffixes that reach the target are tabled by the state they must start from.
GENERATOR static name_t *colliding_names(size_t n, unsigned bits, uint64_t target) {
   uint64_t mask = (UINT64_C(1) << bits) - 1;
   uint64_t inverse = FNV_PRIME;
   for (int i = 0; i < 6; i++) {
      inverse *= 2 - FNV_PRIME * inverse; // Newton: the inverse of an odd number modulo 2^64
   }
   uint32_t *suffix = calloc((size_t)mask + 1, sizeof *suffix);
   for (uint32_t s = 0; s < 62 * 62 * 62; s++) {
      uint64_t h = target;
      h = (h * inverse) ^ (unsigned char)ALPHA[s % 62];
      h = (h * inverse) ^ (unsigned char)ALPHA[s / 62 % 62];
      h = (h * inverse) ^ (unsigned char)ALPHA[s / 3844];
      suffix[h & mask] = s + 1;
   }
   name_t *names = malloc(n * sizeof *names);
   for (size_t i = 0, found = 0; found < n; i++) {
      name_t name;
      name_prefix(name, i);
      uint32_t s = suffix[fnv_from(FNV_OFFSET, name, 8) & mask];
      if (!s) {
         continue;
      }
      s--;
      name[8] = ALPHA[s / 3844];
      name[9] = ALPHA[s / 62 % 62];
      name[10] = ALPHA[s % 62];
      name[11] = '\0';
      memcpy(names[found++], name, sizeof name);
   }
   free(suffix);
   return names;
}

// Names colliding under the inheritance merge's hash (another offset, and h ^ (h >> 29)): searched.
GENERATOR static name_t *merge_colliding_names(size_t n, unsigned bits) {
   uint64_t mask = (UINT64_C(1) << bits) - 1;
   name_t *names = malloc(n * sizeof *names);
   for (size_t i = 0; i < n; i++) {
      name_t name;
      name_prefix(name, i);
      name[11] = '\0';
      uint64_t prefix = fnv_from(UINT64_C(1469598103934665603), name, 8);
      for (uint32_t s = 0;; s++) {
         uint64_t h = (prefix ^ (unsigned char)ALPHA[s % 62]) * FNV_PRIME;
         h = (h ^ (unsigned char)ALPHA[s / 62 % 62]) * FNV_PRIME;
         h = (h ^ (unsigned char)ALPHA[s / 3844]) * FNV_PRIME;
         if (((h ^ (h >> 29)) & mask) == 0) {
            name[8] = ALPHA[s % 62];
            name[9] = ALPHA[s / 62 % 62];
            name[10] = ALPHA[s / 3844];
            break;
         }
      }
      memcpy(names[i], name, sizeof name);
   }
   return names;
}

/* ---------------------------------------------------------------------- *
 * Helpers
 * ---------------------------------------------------------------------- */
static double cpu_now(void) {
   struct timespec t;
   clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
   return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// The colliding run may cost a few times the control, never a multiple that grows with n.
static void expect_linear(double flood, double control, const char *msg) {
   fprintf(stderr, "[growth] %s: colliding %.3f s, control %.3f s (%.1fx)\n", msg, flood, control,
           flood / (control > 0 ? control : 1e-9));
   TestBit.is_true(flood < control * 6 + 0.4, msg);
}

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

// head, then before + name + after for each name, then tail.
static text document(const char *head, const char *before, name_t *names, size_t n, const char *after,
                     const char *tail) {
   text t = {0};
   add(&t, head);
   for (size_t i = 0; i < n; i++) {
      add(&t, before);
      add(&t, names[i]);
      add(&t, after);
   }
   add(&t, tail);
   return t;
}

static double time_load(text src, const char *msg) {
   double t0 = cpu_now();
   anvil_document d = anvil_load_buffer(src.p, src.len);
   TestBit.is_false(anvil_has_errors(d), msg);
   anvil_dispose(d);
   return cpu_now() - t0;
}

/* ---------------------------------------------------------------------- *
 * HF01 - the keyed hash is SipHash (the paper's 2-4 vectors; 1-3 against an
 * independent implementation, itself checked against CPython's SipHash13)
 * ---------------------------------------------------------------------- */
static void test_hf01_siphash_vectors(void) {
   uint8_t key[16], zero[16] = {0}, msg[15];
   for (int i = 0; i < 16; i++) {
      key[i] = (uint8_t)i;
   }
   for (int i = 0; i < 15; i++) {
      msg[i] = (uint8_t)i;
   }
   TestBit.is_true(anvl_siphash(key, msg, 15, 2, 4) == UINT64_C(0xa129ca6149be45e5), "2-4, the paper's example");
   TestBit.is_true(anvl_siphash(key, "", 0, 2, 4) == UINT64_C(0x726fdb47dd0e0e31), "2-4, empty");
   TestBit.is_true(anvl_siphash(zero, "a", 1, 1, 3) == UINT64_C(0x407448d2b89b1813), "1-3 a");
   TestBit.is_true(anvl_siphash(zero, "abc", 3, 1, 3) == UINT64_C(0xc03bc3a0042630f2), "1-3 abc");
   TestBit.is_true(anvl_siphash(zero, "abcdefgh", 8, 1, 3) == UINT64_C(0x3f7b849c0b8e35ea), "1-3 one block");
   TestBit.is_true(anvl_siphash(zero, "a\0b", 3, 1, 3) == UINT64_C(0xdc6e953a4a09cb85), "1-3 with a NUL");
   TestBit.is_true(anvl_siphash(key, "the quick brown fox jumps", 25, 1, 3) == UINT64_C(0x3a0fc4bb03c43a1f),
                   "1-3 keyed, several blocks");
   TestBit.is_true(anvl_siphash(key, "", 0, 1, 3) == UINT64_C(0xabac0158050fc4dc), "1-3 keyed, empty");
}

/* ---------------------------------------------------------------------- *
 * HF02/HF03 - one random key per process, from getrandom or /dev/urandom
 * ---------------------------------------------------------------------- */
static const char *self_path;

static int seed_probe(void) {
   unsigned long long hash = anvl_keyed_hash("probe", 5); // first: the count is read after the key is drawn
   printf("%016llx %d\n", hash, getrandom_refused);
   return 0;
}

static bool probe_child(const char *env, unsigned long long *hash, int *refused) {
   char cmd[1024];
   snprintf(cmd, sizeof cmd, "%s'%s' --seed-probe", env, self_path);
   FILE *p = popen(cmd, "r");
   if (!p) {
      return false;
   }
   bool ok = fscanf(p, "%llx %d", hash, refused) == 2;
   return pclose(p) == 0 && ok;
}

static void *hash_in_thread(void *out) {
   *(uint64_t *)out = anvl_keyed_hash("probe", 5);
   return NULL;
}

static void test_hf02_one_random_key_per_process(void) {
   pthread_t threads[8];
   uint64_t got[8] = {0};
   for (int i = 0; i < 8; i++) {
      pthread_create(&threads[i], NULL, hash_in_thread, &got[i]);
   }
   for (int i = 0; i < 8; i++) {
      pthread_join(threads[i], NULL);
   }
   uint64_t here = anvl_keyed_hash("probe", 5);
   for (int i = 0; i < 8; i++) {
      TestBit.is_true(got[i] == here, "every thread sees the same key");
   }
   unsigned long long a = 0, b = 0;
   int ra = 0, rb = 0;
   TestBit.is_true(probe_child("", &a, &ra), "child 1 runs");
   TestBit.is_true(probe_child("", &b, &rb), "child 2 runs");
   TestBit.is_true(a != b && a != here && b != here, "each process draws its own key");
}

static void test_hf03_urandom_fallback(void) {
   unsigned long long a = 0, b = 0;
   int ra = 0, rb = 0;
   TestBit.is_true(probe_child("ANVL_TEST_NO_GETRANDOM=1 ", &a, &ra), "child 1 runs");
   TestBit.is_true(probe_child("ANVL_TEST_NO_GETRANDOM=1 ", &b, &rb), "child 2 runs");
   TestBit.is_true(ra > 0 && rb > 0, "getrandom was tried and refused");
   TestBit.is_true(a != b, "the key still differs between processes");
}

/* ---------------------------------------------------------------------- *
 * HF04 - the map switches to the keyed hash when a probe passes 64 slots
 * ---------------------------------------------------------------------- */
static void test_hf04_map_switch(void) {
   enum { N = 3000 };
   name_t *names = colliding_names(N, 18, 7);
   map m = Map.new(8);
   for (usize i = 0; i <= ANVL_PROBE_LIMIT; i++) {
      Map.set(m, names[i], NAME_LEN, (addr)(i + 1));
   }
   TestBit.is_false(anvl_map_is_keyed(m), "65 colliding names are within the limit");
   Map.set(m, names[ANVL_PROBE_LIMIT + 1], NAME_LEN, (addr)(ANVL_PROBE_LIMIT + 2));
   TestBit.is_true(anvl_map_is_keyed(m), "the 66th switches the table");
   for (usize i = ANVL_PROBE_LIMIT + 2; i < N; i++) {
      Map.set(m, names[i], NAME_LEN, (addr)(i + 1));
   }
   TestBit.is_true(anvl_map_is_keyed(m), "it stays keyed through resizes");
   TestBit.is_equal_int(N, (long long)Map.count(m), "no entry lost or doubled");
   bool all = true;
   for (usize i = 0; i < N; i++) {
      addr v = 0;
      all = all && Map.get(m, names[i], NAME_LEN, &v) && v == (addr)(i + 1);
   }
   TestBit.is_true(all, "names from before and after the switch are found");
   TestBit.is_true(Map.remove(m, names[3], NAME_LEN), "remove");
   TestBit.is_false(Map.has(m, names[3], NAME_LEN), "removed");
   Map.set(m, names[3], NAME_LEN, (addr)99);
   Map.set(m, names[4], NAME_LEN, (addr)98);
   addr v3 = 0, v4 = 0;
   Map.get(m, names[3], NAME_LEN, &v3);
   Map.get(m, names[4], NAME_LEN, &v4);
   TestBit.is_true(v3 == (addr)99 && v4 == (addr)98, "reinsert and overwrite");
   TestBit.is_equal_int(N, (long long)Map.count(m), "count after reinsert and overwrite");
   Map.dispose(m);

   name_t *ordinary = plain_names(100000, 0);
   map o = Map.new(8);
   for (usize i = 0; i < 100000; i++) {
      Map.set(o, ordinary[i], NAME_LEN, (addr)1);
   }
   TestBit.is_false(anvl_map_is_keyed(o), "ordinary names never switch");
   Map.dispose(o);
   free(ordinary);
   free(names);
}

/* ---------------------------------------------------------------------- *
 * HF05 - a long run of neighbours (no long insert probe) must not make
 * lookups of absent names walk it. The same absent names are looked up at the
 * head of a short run and of a long one: an unkeyed table stops an absent
 * lookup after ANVL_PROBE_LIMIT slots, so both cost the same, and a walk of
 * the run costs RUN_NAMES / SHORT_RUN (60x) more in the long one. Both runs
 * are past the limit, so the comparison does not depend on the machine.
 * ---------------------------------------------------------------------- */
#define RUN_NAMES 30000
#define SHORT_RUN 500
#define RUN_MASK 0xFFFF
#define LOOKUPS 100000

// `count` names "c<i>" whose homes are 0 .. count-1 in a table of 65536 slots, in home order.
GENERATOR static name_t *run_names(size_t count) {
   name_t *names = calloc(count, sizeof *names);
   size_t filled = 0;
   for (size_t i = 0; filled < count; i++) {
      name_t name = {'c'};
      size_t len = 1;
      for (size_t v = i; len < 8; v /= 62) {
         name[len++] = ALPHA[v % 62];
      }
      size_t home = fnv_from(FNV_OFFSET, name, len) & RUN_MASK;
      if (home < count && !names[home][0]) {
         memcpy(names[home], name, sizeof name);
         filled++;
      }
   }
   return names;
}

// Process CPU time of LOOKUPS absent lookups in `table`; adds the hits to *hits.
typedef double (*absent_lookups)(const void *table, name_t *absent, usize *hits);

static double map_lookups(const void *table, name_t *absent, usize *hits) {
   map m = (map)table;
   double t0 = cpu_now();
   for (usize i = 0; i < LOOKUPS; i++) {
      *hits += Map.has(m, absent[i % 100], NAME_LEN);
   }
   return cpu_now() - t0;
}

// The long run may cost a few times the short one (they cost the same when the run length is free), never its length.
// The floor keeps a few milliseconds of noise out; the best of up to three is repeated only while over the limit, and a
// result far over it is not noise.
static void expect_run_length_free(absent_lookups lookups, const void *short_run, const void *long_run, name_t *absent,
                                   const char *msg) {
   usize hits = 0;
   double small = 1e9, big = 1e9;
   for (int r = 0; r < 3; r++) {
      double t = lookups(short_run, absent, &hits);
      small = t < small ? t : small;
   }
   double limit = 6.0 * (small > 0.01 ? small : 0.01);
   for (int r = 0; r < 3 && big >= limit; r++) {
      double t = lookups(long_run, absent, &hits);
      big = t < big ? t : big;
      if (t > 4.0 * limit) {
         break;
      }
   }
   fprintf(stderr, "[growth] %s: short run %.3f s, long run %.3f s (%.1fx, limit %.3f s)\n", msg, small, big,
           big / (small > 0 ? small : 1e-9), limit);
   TestBit.is_equal_int(0, (long long)hits, "the absent names are absent");
   TestBit.is_true(big < limit, msg);
}

static map run_map(name_t *names, usize n) {
   map m = Map.new(8);
   for (usize i = 0; i < n; i++) {
      Map.set(m, names[i], strlen(names[i]), (addr)1);
   }
   TestBit.is_false(anvl_map_is_keyed(m), "no insert had a long probe");
   TestBit.is_true(Map.has(m, names[n - 1], strlen(names[n - 1])), "the last name of the run is present");
   return m;
}

static void test_hf05_map_absent_names(void) {
   name_t *short_names = run_names(SHORT_RUN), *long_names = run_names(RUN_NAMES);
   name_t *absent = colliding_names(100, 16, 0);
   map short_run = run_map(short_names, SHORT_RUN), long_run = run_map(long_names, RUN_NAMES);
   expect_run_length_free(map_lookups, short_run, long_run, absent, "map: absent names at the head of a long run");
   Map.dispose(short_run);
   Map.dispose(long_run);
   free(absent);
   free(short_names);
   free(long_names);
}

/* ---------------------------------------------------------------------- *
 * HF06/HF07 - the writer's and builder's name set, the same two rules
 * ---------------------------------------------------------------------- */
static void test_hf06_nameset_switch(void) {
   enum { N = 3000 };
   name_t *names = colliding_names(N, 18, 7);
   wg_nameset set = {0};
   for (usize i = 0; i <= ANVL_PROBE_LIMIT; i++) {
      wg_nameset_put(&set, names[i], i + 1);
   }
   TestBit.is_false(set.keyed, "65 colliding names are within the limit");
   wg_nameset_put(&set, names[ANVL_PROBE_LIMIT + 1], ANVL_PROBE_LIMIT + 2);
   TestBit.is_true(set.keyed, "the 66th switches the set");
   for (usize i = ANVL_PROBE_LIMIT + 2; i < N; i++) {
      wg_nameset_put(&set, names[i], i + 1);
   }
   TestBit.is_true(set.keyed, "it stays keyed through growth");
   bool all = true;
   for (usize i = 0; i < N; i++) {
      all = all && wg_nameset_get(&set, names[i]) == i + 1 && wg_nameset_add(&set, names[i]) == 0;
   }
   TestBit.is_true(all, "every name keeps its value and is still a duplicate");
   TestBit.is_equal_int(N, (long long)set.count, "count");
   wg_nameset_free(&set);
   TestBit.is_false(set.keyed, "a freed set starts unkeyed");
   free(names);
}

static double nameset_lookups(const void *table, name_t *absent, usize *hits) {
   double t0 = cpu_now();
   for (usize i = 0; i < LOOKUPS; i++) {
      *hits += wg_nameset_get(table, absent[i % 100]) != 0;
   }
   return cpu_now() - t0;
}

static wg_nameset run_nameset(name_t *names, usize n) {
   wg_nameset set = {0};
   for (usize i = 0; i < n; i++) {
      wg_nameset_put(&set, names[i], 1);
   }
   TestBit.is_false(set.keyed, "no insert had a long probe");
   TestBit.is_equal_int(1, (long long)wg_nameset_get(&set, names[n - 1]), "the last name of the run is present");
   return set;
}

static void test_hf07_nameset_absent_names(void) {
   name_t *short_names = run_names(SHORT_RUN), *long_names = run_names(RUN_NAMES);
   name_t *absent = colliding_names(100, 16, 0);
   wg_nameset short_run = run_nameset(short_names, SHORT_RUN), long_run = run_nameset(long_names, RUN_NAMES);
   expect_run_length_free(nameset_lookups, &short_run, &long_run, absent,
                          "name set: absent names at the head of a long run");
   wg_nameset_free(&short_run);
   wg_nameset_free(&long_run);
   free(absent);
   free(short_names);
   free(long_names);
}

/* ---------------------------------------------------------------------- *
 * HF08..HF11 - loads
 * ---------------------------------------------------------------------- */
#define FLOOD 80000

static void test_hf08_top_level(void) {
   name_t *bad = colliding_names(FLOOD, 18, 7), *good = plain_names(FLOOD, 0);
   text flood = document("#!aml\n", "", bad, FLOOD, " := 1;\n", "");
   text control = document("#!aml\n", "", good, FLOOD, " := 1;\n", "");
   double tc = time_load(control, "control loads");
   double tf = time_load(flood, "colliding names load");
   expect_linear(tf, tc, "top-level names");

   // A duplicate keeps its code and position.
   add(&flood, bad[FLOOD - 1]);
   add(&flood, " := 2;\n");
   anvil_document d = anvil_load_buffer(flood.p, flood.len);
   anvil_error e = anvil_document_get_error(d);
   TestBit.is_equal_int(ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER, (long long)anvil_error_get_code(e), "4053");
   size_t line = anvil_error_get_line(e), col = anvil_error_get_column(e);
   TestBit.is_equal_int(FLOOD + 2, (long long)line, "4053 line: the second occurrence");
   TestBit.is_equal_int(1, (long long)col, "4053 column");
   anvil_dispose(d);
   free(flood.p);
   free(control.p);
   free(bad);
   free(good);
}

static text with_references(name_t *names) {
   text t = document("#!aml\n", "", names, FLOOD, " := 1;\n", "");
   for (usize i = 0; i < FLOOD; i++) {
      char line[64];
      snprintf(line, sizeof line, "r%zu := $%s;\n", i, names[i]);
      add(&t, line);
   }
   return t;
}

static void test_hf09_references(void) {
   name_t *bad = colliding_names(FLOOD, 18, 7), *good = plain_names(FLOOD, 0);
   text flood = with_references(bad), control = with_references(good);
   double tc = time_load(control, "control loads");
   double tf = time_load(flood, "colliding references load");
   expect_linear(tf, tc, "references");
   free(flood.p);
   free(control.p);
   free(bad);
   free(good);
}

// Seconds to load the schema and validate a data document that fills every field.
static double time_schema(name_t *names, const char *msg) {
   const char *rule = " := { type := String; };\n";
   text top = document("#!aml\n@[schema]\n", "", names, FLOOD, rule, "");
   text nested = document("#!aml\n@[schema]\nroot := { type := Object; fields := {\n", "", names, FLOOD, rule,
                          "}; };\n");
   text data = document("#!aml\n", "", names, FLOOD, " := \"v\";\n", "");
   double t0 = cpu_now();
   anvil_document doc = anvil_load_buffer(top.p, top.len);
   anvil_schema schema = anvil_schema_load(doc);
   TestBit.is_not_null(schema, msg);
   anvil_document d = anvil_load_buffer(data.p, data.len);
   TestBit.is_true(anvil_schema_validate(schema, d), msg);
   anvil_document deep = anvil_load_buffer(nested.p, nested.len);
   anvil_schema inner = anvil_schema_load(deep);
   TestBit.is_not_null(inner, msg);
   double t = cpu_now() - t0;
   anvil_schema_dispose(inner);
   anvil_dispose(deep);
   anvil_dispose(d);
   anvil_schema_dispose(schema);
   anvil_dispose(doc);
   free(top.p);
   free(nested.p);
   free(data.p);
   return t;
}

static void test_hf10_schema(void) {
   name_t *bad = colliding_names(FLOOD, 18, 7), *good = plain_names(FLOOD, 0);
   double tc = time_schema(good, "control schema");
   double tf = time_schema(bad, "colliding schema");
   expect_linear(tf, tc, "schema load and validate");
   free(bad);
   free(good);
}

static double time_types(name_t *names, const char *msg) {
   text src = document("#!aml\n@[types]\n", "", names, FLOOD, " := { type := String; };\n", "");
   double t0 = cpu_now();
   anvil_document doc = anvil_load_buffer(src.p, src.len);
   anvil_type_registry reg = anvil_type_registry_load(doc);
   TestBit.is_not_null(reg, msg);
   double t = cpu_now() - t0;
   TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg), msg);
   anvil_type_registry_dispose(reg);
   anvil_dispose(doc);
   free(src.p);
   return t;
}

static void test_hf11_types(void) {
   name_t *bad = colliding_names(FLOOD, 18, 7), *good = plain_names(FLOOD, 0);
   double tc = time_types(good, "control types");
   double tf = time_types(bad, "colliding types");
   expect_linear(tf, tc, "types load");
   free(bad);
   free(good);
}

/* ---------------------------------------------------------------------- *
 * HF12/HF13 - writer and builder
 * ---------------------------------------------------------------------- */
static double time_writer(name_t *names, const char *msg) {
   double t0 = cpu_now();
   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   bool ok = true;
   for (usize i = 0; i < FLOOD; i++) {
      ok = ok && anvil_writer_statement(w, names[i], NULL) && anvil_writer_int(w, 1);
   }
   ok = ok && anvil_writer_finish(w);
   double t = cpu_now() - t0;
   TestBit.is_true(ok, msg);
   anvil_writer_dispose(w);
   return t;
}

static void test_hf12_writer(void) {
   name_t *bad = colliding_names(FLOOD, 18, 7), *good = plain_names(FLOOD, 0);
   double tc = time_writer(good, "control writes");
   double tf = time_writer(bad, "colliding names write");
   expect_linear(tf, tc, "writer");

   anvil_writer w = anvil_writer_new(ANVIL_WRITER_AML);
   for (usize i = 0; i < 200; i++) {
      anvil_writer_statement(w, bad[i], NULL);
      anvil_writer_int(w, 1);
   }
   TestBit.is_false(anvil_writer_statement(w, bad[0], NULL), "a repeat is still refused");
   TestBit.is_equal_int(ANVIL_WRITER_ERR_DUPLICATE_NAME, anvil_writer_get_error(w), "with the same code");
   anvil_writer_dispose(w);
   free(bad);
   free(good);
}

static double time_builder(name_t *names, const char *msg) {
   double t0 = cpu_now();
   anvil_builder b = anvil_builder_new(ANVIL_WRITER_AML);
   anvil_node object = anvil_builder_object(b);
   bool ok = true;
   for (usize i = 0; i < FLOOD; i++) {
      ok = ok && anvil_builder_add(b, NULL, names[i], anvil_builder_int(b, 1)) &&
           anvil_builder_add(b, object, names[i], anvil_builder_int(b, 1));
   }
   ok = ok && anvil_builder_add(b, NULL, "object", object);
   size_t len = 0;
   ok = ok && anvil_builder_emit(b, &len);
   double t = cpu_now() - t0;
   TestBit.is_true(ok, msg);
   anvil_builder_dispose(b);
   return t;
}

static void test_hf13_builder(void) {
   name_t *bad = colliding_names(FLOOD, 18, 7), *good = plain_names(FLOOD, 0);
   double tc = time_builder(good, "control builds");
   double tf = time_builder(bad, "colliding names build");
   expect_linear(tf, tc, "builder");
   free(bad);
   free(good);
}

/* ---------------------------------------------------------------------- *
 * HF14 - the inheritance merge's own name table
 * ---------------------------------------------------------------------- */
#define FIELDS 8000
#define HEIRS 40

static double time_merge(name_t *names, const char *msg) {
   text t = document("#!aml\nbase := {\n", "", names, FIELDS, " := 1;\n", "};\n");
   for (int i = 0; i < HEIRS; i++) {
      char line[64];
      snprintf(line, sizeof line, "d%d : base := { own := 1; };\n", i);
      add(&t, line);
   }
   double t0 = cpu_now();
   anvil_document d = anvil_load_buffer(t.p, t.len);
   double took = cpu_now() - t0;
   TestBit.is_false(anvil_has_errors(d), msg);
   anvil_value v = anvil_statement_get_value(anvil_document_find_statement(d, "d0"));
   TestBit.is_equal_int(FIELDS + 1, (long long)anvil_value_get_count(v), msg);
   anvil_dispose(d);
   free(t.p);
   return took;
}

static void test_hf14_inheritance(void) {
   name_t *bad = merge_colliding_names(FIELDS, 14), *good = plain_names(FIELDS, 0);
   double tc = time_merge(good, "control merges");
   double tf = time_merge(bad, "colliding fields merge");
   expect_linear(tf, tc, "inheritance merge");
   free(bad);
   free(good);
}

int main(int argc, char **argv) {
   self_path = argv[0];
   if (argc > 1 && strcmp(argv[1], "--seed-probe") == 0) {
      return seed_probe();
   }
   TestBit.run_ex("HF01_siphash_vectors", NULL, test_hf01_siphash_vectors, th);
   TestBit.run_ex("HF02_one_random_key_per_process", NULL, test_hf02_one_random_key_per_process, th);
   TestBit.run_ex("HF03_urandom_fallback", NULL, test_hf03_urandom_fallback, th);
   TestBit.run_ex("HF04_map_switch", NULL, test_hf04_map_switch, th);
   TestBit.run_ex("HF05_map_absent_names", NULL, test_hf05_map_absent_names, th);
   TestBit.run_ex("HF06_nameset_switch", NULL, test_hf06_nameset_switch, th);
   TestBit.run_ex("HF07_nameset_absent_names", NULL, test_hf07_nameset_absent_names, th);
   TestBit.run_ex("HF08_top_level", NULL, test_hf08_top_level, th);
   TestBit.run_ex("HF09_references", NULL, test_hf09_references, th);
   TestBit.run_ex("HF10_schema", NULL, test_hf10_schema, th);
   TestBit.run_ex("HF11_types", NULL, test_hf11_types, th);
   TestBit.run_ex("HF12_writer", NULL, test_hf12_writer, th);
   TestBit.run_ex("HF13_builder", NULL, test_hf13_builder, th);
   TestBit.run_ex("HF14_inheritance", NULL, test_hf14_inheritance, th);
   return TestBit.report();
}
