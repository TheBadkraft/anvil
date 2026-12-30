/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_include_default.c - BR-2612-anvl-load-003: text loaded from       *
 * memory refuses includes by default, a load by path follows them, and   *
 * anvil_load_options.includes chooses for one load (ANVL Language        *
 * Specification 6.8). The anvil-dump switches are run on the built tool. *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "testbit.h"
// ----------------
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void th(void) {}

#define REFUSED 4207LL
#define DUMP "../../build/tools/anvil-dump"

static char g_dir[64];
static char g_main[128];   // includes t.anvl by its full path, so a load from memory needs no working directory
static char g_text[256];   // the bytes of main.anvl

static const char *in_dir(const char *name) {
   static char paths[8][128];
   static int next;
   char *p = paths[next++ % 8];
   snprintf(p, sizeof paths[0], "%s/%s", g_dir, name);
   return p;
}

static void put(const char *name, const char *text) {
   FILE *f = fopen(in_dir(name), "wb");
   if (f) {
      fputs(text, f);
      fclose(f);
   }
}

static long long code_of(anvil_document doc) {
   return doc && anvil_has_errors(doc) ? (long long)anvil_error_get_code(anvil_document_get_error(doc)) : 0;
}

// Disposes `doc`. REFUSED: the include was refused at 1:1. 0: it was followed and both statements are there.
static void expect(anvil_document doc, long long code, const char *what) {
   TestBit.is_not_null(doc, what);
   if (!doc) {
      return;
   }
   TestBit.is_equal_int(code, code_of(doc), what);
   if (code == REFUSED && anvil_has_errors(doc)) {
      anvil_error e = anvil_document_get_error(doc);
      TestBit.is_equal_int(1, (long long)anvil_error_get_line(e), what);
      TestBit.is_equal_int(1, (long long)anvil_error_get_column(e), what);
   }
   if (code == 0 && !anvil_has_errors(doc)) {
      TestBit.is_not_null(anvil_document_find_statement(doc, "x"), what);
      TestBit.is_not_null(anvil_document_find_statement(doc, "y"), what);
   }
   anvil_dispose(doc);
}

static anvil_document memory(const anvil_load_options *opts) {
   return anvil_load_buffer_ex(g_text, strlen(g_text), opts);
}

static anvil_load_options choosing(anvil_include_mode mode) {
   anvil_load_options o = {.size = sizeof o, .includes = mode};
   return o;
}

/* ---- the API ------------------------------------------------------------ */
static void test_id01_load_buffer_refuses_by_default(void) {
   expect(anvil_load_buffer(g_text, strlen(g_text)), REFUSED, "ID01: anvil_load_buffer");
   expect(anvil_load_buffer("include \"no/such/file.anvl\";", 28), REFUSED, "ID01: a missing file is the same");
}

static void test_id02_the_entry_point_decides(void) {
   TestBit.is_equal_int(0, (long long)ANVIL_INCLUDES_DEFAULT, "ID02: the default is zero");
   anvil_load_options zero = {.size = sizeof zero}, empty = {0}, stated = choosing(ANVIL_INCLUDES_DEFAULT);
   const anvil_load_options *variants[] = {NULL, &zero, &empty, &stated};
   for (size_t i = 0; i < sizeof variants / sizeof variants[0]; i++) {
      expect(anvil_load_ex(g_main, variants[i]), 0, "ID02: a load by path follows");
      expect(memory(variants[i]), REFUSED, "ID02: a load from memory refuses");
   }
   expect(anvil_load(g_main), 0, "ID02: anvil_load follows");
}

static void test_id03_the_size_gates_the_member(void) {
   const size_t old_size = offsetof(anvil_load_options, includes);
   const size_t with_member = old_size + sizeof(anvil_include_mode);
   const struct {
      size_t size;
      long long code;
      const char *what;
   } rows[] = {
       {offsetof(anvil_load_options, max_expanded_nodes), REFUSED, "ID03: a size before max_expanded_nodes"},
       {old_size, REFUSED, "ID03: an older struct gets the default"},
       {with_member, 0, "ID03: a size that ends at the member follows"},
       {sizeof(anvil_load_options) + 64, 0, "ID03: a larger struct follows"},
   };
   for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
      anvil_load_options opts = choosing(ANVIL_INCLUDES_FOLLOW);
      opts.size = rows[i].size;
      expect(memory(&opts), rows[i].code, rows[i].what);
      // by path the older struct follows, as before
      opts.includes = ANVIL_INCLUDES_REFUSE;
      expect(anvil_load_ex(g_main, &opts), rows[i].size < with_member ? 0 : REFUSED, rows[i].what);
   }
}

static void test_id04_the_choice_is_for_one_load(void) {
   anvil_load_options follow = choosing(ANVIL_INCLUDES_FOLLOW), refuse = choosing(ANVIL_INCLUDES_REFUSE);
   expect(memory(&follow), 0, "ID04: memory, follow");
   expect(memory(&refuse), REFUSED, "ID04: memory, refuse");
   expect(anvil_load_buffer(g_text, strlen(g_text)), REFUSED, "ID04: the next load has the default again");
   expect(anvil_load_ex(g_main, &follow), 0, "ID04: path, follow");
   expect(anvil_load_ex(g_main, &refuse), REFUSED, "ID04: path, refuse");
   expect(anvil_load(g_main), 0, "ID04: the next path load follows");
}

static void test_id05_an_unknown_value_refuses(void) {
   const int values[] = {3, 255, -1};
   for (size_t i = 0; i < sizeof values / sizeof values[0]; i++) {
      anvil_load_options opts = choosing((anvil_include_mode)values[i]);
      expect(anvil_load_ex(g_main, &opts), REFUSED, "ID05: by path");
      expect(memory(&opts), REFUSED, "ID05: from memory");
   }
}

static void test_id06_through_the_vtable(void) {
   anvil_load_options zero = {.size = sizeof zero}, follow = choosing(ANVIL_INCLUDES_FOLLOW);
   expect(Anvil.load_buffer(g_text, strlen(g_text)), REFUSED, "ID06: Anvil.load_buffer");
   expect(Anvil.load_buffer_ex(g_text, strlen(g_text), &zero), REFUSED, "ID06: Anvil.load_buffer_ex");
   expect(Anvil.load_buffer_ex(g_text, strlen(g_text), &follow), 0, "ID06: Anvil.load_buffer_ex, follow");
   expect(Anvil.load(g_main), 0, "ID06: Anvil.load");
   expect(Anvil.load_ex(g_main, &zero), 0, "ID06: Anvil.load_ex");
}

// The slot was `bool refuse_includes`: a caller compiled with it that set true (a byte of 1) must still be refused.
static void test_id07_the_values_and_the_old_bool(void) {
   TestBit.is_equal_int(0, (long long)ANVIL_INCLUDES_DEFAULT, "ID07: default");
   TestBit.is_equal_int(1, (long long)ANVIL_INCLUDES_REFUSE, "ID07: refuse is the old true");
   TestBit.is_equal_int(2, (long long)ANVIL_INCLUDES_FOLLOW, "ID07: follow");
   const unsigned char junk[] = {0x00, 0xff}; // what an old caller's padding after the bool may hold
   for (size_t i = 0; i < sizeof junk; i++) {
      anvil_load_options old;
      memset(&old, junk[i], sizeof old);
      old.size = offsetof(anvil_load_options, includes) + 8; // the struct as it was
      old.max_expanded_nodes = 0;
      *((unsigned char *)&old + offsetof(anvil_load_options, includes)) = 1;
      expect(memory(&old), REFUSED, "ID07: the old true refuses from memory");
      expect(anvil_load_ex(g_main, &old), REFUSED, "ID07: the old true refuses by path");
   }
}

/* ---- anvil-dump --------------------------------------------------------- */
// Builds the tool once, runs it in the scratch directory and captures stdout; returns the exit status.
static int dump(const char *args, char *out, size_t cap) {
   static int built;
   static char tool[1024], here[900];
   if (!built) {
      FILE *p = popen("make -s -C ../.. anvil-dump >/dev/null 2>&1", "r");
      built = p && pclose(p) == 0 && getcwd(here, sizeof here) ? 1 : -1;
      snprintf(tool, sizeof tool, "%s/%s", here, DUMP);
   }
   out[0] = '\0';
   char cmd[2048];
   snprintf(cmd, sizeof cmd, "cd '%s' && '%s' %s 2>/dev/null", g_dir, tool, args);
   FILE *p = built == 1 ? popen(cmd, "r") : NULL;
   if (!p) {
      return -1;
   }
   size_t n = fread(out, 1, cap - 1, p);
   out[n] = '\0';
   int status = pclose(p);
   return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void expect_dump(const char *args, const char *record, bool refused, const char *what) {
   char out[8192];
   TestBit.is_equal_int(0, dump(args, out, sizeof out), what);
   if (record) {
      TestBit.is_true(strstr(out, record) != NULL, what);
   }
   if (refused) {
      TestBit.is_true(strstr(out, "\nstatus error\n") && strstr(out, "code=4207 "), what);
   } else {
      TestBit.is_true(strstr(out, "\nstatus ok\n") && strstr(out, "name=\"y\""), what);
   }
}

// An allowed load dumps as a load with no switch does (probe INC-081): no record names --allow-includes.
static void expect_dump_allowed(const char *args, const char *what) {
   char out[8192];
   expect_dump(args, NULL, false, what);
   TestBit.is_equal_int(0, dump(args, out, sizeof out), what);
   TestBit.is_true(strstr(out, "allow-includes") == NULL, what);
}

static void expect_usage(const char *args, const char *what) {
   char out[8192];
   TestBit.is_equal_int(2, dump(args, out, sizeof out), what);
}

static void test_ds01_from_memory(void) {
   expect_dump("--from-memory main.anvl", "\nfrom-memory\n", true, "DS01: --from-memory refuses");
   expect_usage("--from-memory --fragment main.anvl", "DS01: not with --fragment");
   expect_usage("--from-memory --batch", "DS01: not with --batch");
}

static void test_ds02_allow_includes(void) {
   expect_dump_allowed("--from-memory --allow-includes main.anvl", "DS02: from memory, allowed");
   expect_dump_allowed("--allow-includes main.anvl", "DS02: by path, allowed");
   expect_usage("--allow-includes --refuse-includes main.anvl", "DS02: not both");
}

static void test_ds03_refuse_includes_from_memory(void) {
   expect_dump("--from-memory --refuse-includes main.anvl", "\nfrom-memory\nrefuse-includes\n", true, "DS03: from memory, refused");
}

static void test_ds04_stdin_is_memory(void) {
   expect_dump("- < main.anvl", NULL, true, "DS04: stdin refuses by default");
   expect_dump_allowed("--allow-includes - < main.anvl", "DS04: stdin, allowed");
}

static void test_ds05_absolute_root(void) {
   expect_dump("--absolute-root main.anvl", "\nabsolute-root\n", false, "DS05: the path is made absolute");
   expect_usage("--absolute-root --from-memory main.anvl", "DS05: there is no path from memory");
}

int main(void) {
   snprintf(g_dir, sizeof g_dir, "/tmp/anvl-incdef-XXXXXX");
   if (!mkdtemp(g_dir)) {
      return 1;
   }
   put("t.anvl", "y := 2;\n");
   snprintf(g_text, sizeof g_text, "include \"%s\";\nx := 1;\n", in_dir("t.anvl"));
   put("main.anvl", g_text);
   snprintf(g_main, sizeof g_main, "%s", in_dir("main.anvl"));

   TestBit.run_ex("ID01_load_buffer_refuses_by_default", NULL, test_id01_load_buffer_refuses_by_default, th);
   TestBit.run_ex("ID02_the_entry_point_decides", NULL, test_id02_the_entry_point_decides, th);
   TestBit.run_ex("ID03_the_size_gates_the_member", NULL, test_id03_the_size_gates_the_member, th);
   TestBit.run_ex("ID04_the_choice_is_for_one_load", NULL, test_id04_the_choice_is_for_one_load, th);
   TestBit.run_ex("ID05_an_unknown_value_refuses", NULL, test_id05_an_unknown_value_refuses, th);
   TestBit.run_ex("ID06_through_the_vtable", NULL, test_id06_through_the_vtable, th);
   TestBit.run_ex("ID07_the_values_and_the_old_bool", NULL, test_id07_the_values_and_the_old_bool, th);
   TestBit.run_ex("DS01_from_memory", NULL, test_ds01_from_memory, th);
   TestBit.run_ex("DS02_allow_includes", NULL, test_ds02_allow_includes, th);
   TestBit.run_ex("DS03_refuse_includes_from_memory", NULL, test_ds03_refuse_includes_from_memory, th);
   TestBit.run_ex("DS04_stdin_is_memory", NULL, test_ds04_stdin_is_memory, th);
   TestBit.run_ex("DS05_absolute_root", NULL, test_ds05_absolute_root, th);

   unlink(in_dir("t.anvl"));
   unlink(g_main);
   rmdir(g_dir);
   return TestBit.report();
}
