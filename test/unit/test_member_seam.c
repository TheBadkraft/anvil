/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_member_seam.c - BR-2612-anvl-resolve-001 phase 1: the internal    *
 * seam for an object's members (include/internal/members.h), and the     *
 * check that nothing else touches the member fields.                     *
 * Run from test/unit: MS06-MS09 run ../../scripts/check-member-seam.sh.  *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "internal/members.h"
#include "testbit.h"
// ----------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void th(void) {}

static const char *SRC = "a := { one := 1; two := 2; three := 3; };\n"
                         "b : a := { two := 22; four := 4; };\n"
                         "c { x := 1; };\n"
                         "d := 5;\n";

static anvl_statement top(anvil_document doc, const char *name) {
   return (anvl_statement)anvil_document_find_statement(doc, name);
}

static anvl_value object_of(anvil_document doc, const char *name) {
   anvl_statement s = top(doc, name);
   return s ? s->value : NULL;
}

static bool named(anvl_statement s, const char *name) {
   usize len = strlen(name);
   return s && Source.slice_length(s->name) == len && memcmp(s->name.start, name, len) == 0;
}

static anvil_document load(void) {
   anvil_document d = anvil_load_buffer(SRC, strlen(SRC));
   TestBit.is_false(anvil_has_errors(d), "loads");
   return d;
}

static void test_ms01_count(void) {
   anvil_document d = load();
   TestBit.is_equal_int(3, (long long)anvl_members_count(object_of(d, "a")), "a: own members");
   TestBit.is_equal_int(4, (long long)anvl_members_count(object_of(d, "b")), "b: own and inherited");
   TestBit.is_equal_int(1, (long long)anvl_members_count(object_of(d, "c")), "c: block form");
   anvil_dispose(d);
}

static void test_ms02_at(void) {
   anvil_document d = load();
   anvl_value b = object_of(d, "b");
   const char *names[] = {"two", "four", "one", "three"};
   for (usize i = 0; i < 4; i++) {
      TestBit.is_true(named(anvl_members_at(b, i), names[i]), names[i]);
   }
   TestBit.is_null(anvl_members_at(b, 4), "one past the end");
   TestBit.is_null(anvl_members_at(b, (usize)-1), "far past the end");
   anvil_dispose(d);
}

static void test_ms03_find(void) {
   anvil_document d = load();
   anvl_value b = object_of(d, "b");
   TestBit.is_true(named(anvl_members_find(b, "two", 3), "two"), "own member");
   TestBit.is_true(anvl_members_find(b, "two", 3) == anvl_members_at(b, 0), "the override, not the base's");
   TestBit.is_null(anvl_members_find(b, "three", 3), "length-delimited: 'thr' is not three");
   TestBit.is_true(named(anvl_members_find(b, "threeXX", 5), "three"), "length-delimited: the first 5 bytes");
   TestBit.is_true(named(anvl_members_find(b, "one", 3), "one"), "inherited member");
   TestBit.is_null(anvl_members_find(b, "five", 4), "missing");
   TestBit.is_null(anvl_members_find(b, "", 0), "empty name");
   anvil_dispose(d);
}

static void test_ms04_cursor(void) {
   anvil_document d = load();
   anvl_value b = object_of(d, "b");
   anvl_member_cursor c = anvl_members_cursor(b);
   anvl_statement s = NULL;
   usize n = 0;
   while (anvl_members_next(&c, &s)) {
      TestBit.is_true(s == anvl_members_at(b, n), "cursor order is index order");
      n++;
   }
   TestBit.is_equal_int(4, (long long)n, "every member once");
   TestBit.is_false(anvl_members_next(&c, &s), "stays at the end");
   anvil_dispose(d);
}

static void test_ms05_statement_object(void) {
   anvil_document d = load();
   TestBit.is_not_null(anvl_statement_object(top(d, "a")), "':=' object");
   TestBit.is_true(anvl_statement_object(top(d, "a")) == object_of(d, "a"), "':=' object is the value");
   TestBit.is_not_null(anvl_statement_object(top(d, "c")), "block form");
   TestBit.is_equal_int(1, (long long)anvl_members_count(anvl_statement_object(top(d, "c"))), "block members");
   TestBit.is_null(anvl_statement_object(top(d, "d")), "a scalar has none");
   anvil_dispose(d);
}

static void check_seam(const char *files, const char *what) {
   char cmd[512];
   snprintf(cmd, sizeof cmd, "sh ../../scripts/check-member-seam.sh %s", files);
   fflush(stdout);
   TestBit.is_equal_int(0, system(cmd), what);
}

static void test_ms06_public_readers(void) {
   check_seam("src/core/anvil_flat.c tools/anvil-dump.c", "flat API and anvil-dump read through the seam");
}

static void test_ms07_construction(void) {
   check_seam("src/core/parser.c src/core/module.c", "parser and module go through the seam");
}

static void test_ms08_resolver(void) { check_seam("src/core/resolver.c", "resolver goes through the seam"); }

static void test_ms09_every_source(void) { check_seam("", "no source outside the seam touches the member fields"); }

// An object's list shares its place in the value's union with an array's: reading collection.items on an object value
// would read the members past the seam, so the check refuses collection.items outside the seam as well.
static void test_ms10_union_alias(void) {
   FILE *f = fopen("bin/member_seam_probe.c", "w");
   TestBit.is_not_null(f, "a probe file");
   if (!f) {
      return;
   }
   fputs("#include \"internal/module.h\"\nvoid *probe(anvl_value v) { return v->collection.items; }\n", f);
   fclose(f);
   fflush(stdout);
   TestBit.is_true(system("sh ../../scripts/check-member-seam.sh test/unit/bin/member_seam_probe.c > /dev/null 2>&1") != 0,
                   "v->collection.items outside the seam is refused");
   remove("bin/member_seam_probe.c");
}

int main(void) {
   TestBit.run_ex("MS01_count", NULL, test_ms01_count, th);
   TestBit.run_ex("MS02_at", NULL, test_ms02_at, th);
   TestBit.run_ex("MS03_find", NULL, test_ms03_find, th);
   TestBit.run_ex("MS04_cursor", NULL, test_ms04_cursor, th);
   TestBit.run_ex("MS05_statement_object", NULL, test_ms05_statement_object, th);
   TestBit.run_ex("MS06_public_readers_use_the_seam", NULL, test_ms06_public_readers, th);
   TestBit.run_ex("MS07_construction_uses_the_seam", NULL, test_ms07_construction, th);
   TestBit.run_ex("MS08_resolver_uses_the_seam", NULL, test_ms08_resolver, th);
   TestBit.run_ex("MS09_every_source_uses_the_seam", NULL, test_ms09_every_source, th);
   TestBit.run_ex("MS10_union_alias_is_refused", NULL, test_ms10_union_alias, th);
   return TestBit.report();
}
