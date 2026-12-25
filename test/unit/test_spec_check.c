/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_spec_check.c - FR-2612-anvl-spec-002: `spec_check.py              *
 * --check-current <spec dir> --src <tree> --dump <anvil-dump>` checks   *
 * the specification against the current tree, with no pin and no MATCH. *
 * ---------------------------------------------------------------------- *
 * Each case builds a tiny spec tree, a tiny git repo for --src and a     *
 * fake anvil-dump (a shell script with canned output) in a scratch       *
 * directory, so no build runs and no real spec is read.                  *
 * ********************************************************************** */

#include "testbit.h"
// ----------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void th(void) {}

#define CHECKER "../../spec/language/tools/spec_check.py"

static char dir[256];

static void put(const char *rel, const char *text) {
   char path[512];
   snprintf(path, sizeof path, "%s/%s", dir, rel);
   FILE *f = fopen(path, "wb");
   if (f) {
      fputs(text, f);
      fclose(f);
   }
}

static int sh(const char *cmd, char *out, size_t cap) {
   FILE *p = popen(cmd, "r");
   size_t n = 0;
   if (!p) {
      return -1;
   }
   if (out) {
      out[0] = '\0';
   }
   char chunk[256];
   size_t got;
   while ((got = fread(chunk, 1, sizeof chunk, p)) > 0) {
      if (out && n + got + 1 < cap) {
         memcpy(out + n, chunk, got);
         n += got;
         out[n] = '\0';
      }
   }
   int st = pclose(p);
   return st == -1 ? -1 : (st >> 8) & 0xff;
}

static bool has(const char *hay, const char *needle) {
   return strstr(hay, needle) != NULL;
}

static const char *SPEC_PLAIN = "# Spec\n\nStatus: main commit abc1234.\n\nA bare word is a value. [LEX-001]\n";
static const char *SPEC_SECTION = "# Spec\n\nStatus: main commit abc1234.\n\n## 3.4 Bare words\n\nA bare word is a value. [LEX-001]\n";
static const char *EXPECT_PASS = "status ok\ndump value type=BARE text=\"a\"\n";
static const char *EXPECT_FAIL = "status ok\ndump value text=\"never printed\"\n";

static void probe(const char *id, const char *expect) {
   char rel[128];
   snprintf(rel, sizeof rel, "spec/probes/LEX/%s.anvl", id);
   put(rel, "a;\n");
   snprintf(rel, sizeof rel, "spec/probes/LEX/%s.expect", id);
   put(rel, expect);
}

static void make_fixture(void) {
   char cmd[1024];
   snprintf(dir, sizeof dir, "/tmp/anvl_spec_check_%d_XXXXXX", (int)getpid());
   if (!mkdtemp(dir)) {
      dir[0] = '\0';
      return;
   }
   snprintf(cmd, sizeof cmd, "mkdir -p %s/spec/probes/LEX %s/src/include %s/src/src", dir, dir, dir);
   sh(cmd, NULL, 0);
   put("spec/anvl-spec.md", SPEC_PLAIN);
   probe("LEX-001", EXPECT_PASS);
   put("dump", "#!/bin/sh\necho 'anvil-dump format 1'\necho 'status ok'\necho 'value type=BARE text=\"a\"'\n");
   snprintf(cmd, sizeof cmd, "chmod +x %s/dump", dir);
   sh(cmd, NULL, 0);
   put("src/include/anvil_error_codes.h", "/* no codes */\n");
   put("src/src/x.c", "int x;\n");
   snprintf(cmd, sizeof cmd,
            "cd %s/src && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && git init -q && git add -A && "
            "git -c user.name=t -c user.email=t@example.invalid commit -q -m init",
            dir);
   sh(cmd, NULL, 0);
}

static void drop_fixture(void) {
   char cmd[600];
   if (dir[0] && strncmp(dir, "/tmp/anvl_spec_check_", 21) == 0) {
      snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
      sh(cmd, NULL, 0);
   }
}

static int run_current(char *out, size_t cap) {
   char cmd[1400];
   snprintf(cmd, sizeof cmd, "python3 %s --check-current %s/spec --src %s/src --dump %s/dump 2>&1", CHECKER, dir, dir, dir);
   return sh(cmd, out, cap);
}

/* ---------------------------------------------------------------------- *
 * SPC01 - a failing probe makes --check-current fail
 * ---------------------------------------------------------------------- */
static void test_spc01_a_failing_probe_fails(void) {
   static char out[16384];
   make_fixture();
   probe("LEX-001", EXPECT_FAIL);
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "a failing probe exits 1");
   TestBit.is_true(has(out, "CURRENT FAIL"), "the last line says CURRENT FAIL");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC02 - a dirty --src is refused with exit 2, naming the dirty path
 * ---------------------------------------------------------------------- */
static void test_spc02_a_dirty_src_is_refused(void) {
   static char out[16384];
   make_fixture();
   put("src/src/x.c", "int x; /* edited, not committed */\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 2, "a dirty src exits 2");
   TestBit.is_true(has(out, "src/x.c"), "the message names the dirty path");
   TestBit.is_true(has(out, "dirty"), "the message says the tree is dirty");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC03 - an uncited probe makes --check-current fail
 * ---------------------------------------------------------------------- */
static void test_spc03_an_uncited_probe_fails(void) {
   static char out[16384];
   make_fixture();
   probe("LEX-002", "status ok\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "an uncited probe exits 1");
   TestBit.is_true(has(out, "CURRENT FAIL"), "the last line says CURRENT FAIL");
   TestBit.is_true(has(out, "LEX-002"), "the report names the uncited probe");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC04 - a clean passing tree is CURRENT OK and never claims a match
 * ---------------------------------------------------------------------- */
static void test_spc04_a_passing_tree_is_current_ok(void) {
   static char out[16384];
   make_fixture();
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0, "a passing tree exits 0");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(!has(out, "MATCH"), "it never prints MATCH");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC05 - a failing probe is reported with the section that cites it
 * ---------------------------------------------------------------------- */
static void test_spc05_a_failing_probe_names_its_citing_section(void) {
   static char out[16384];
   make_fixture();
   put("spec/anvl-spec.md", SPEC_SECTION);
   probe("LEX-001", EXPECT_FAIL);
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "a failing probe exits 1");
   TestBit.is_true(has(out, "LEX-001"), "the report names the failing probe");
   TestBit.is_true(has(out, "3.4"), "the report names the section that cites it");
   drop_fixture();
}

int main(void) {
   TestBit.run_ex("SPC01_a_failing_probe_fails", NULL, test_spc01_a_failing_probe_fails, th);
   TestBit.run_ex("SPC02_a_dirty_src_is_refused", NULL, test_spc02_a_dirty_src_is_refused, th);
   TestBit.run_ex("SPC03_an_uncited_probe_fails", NULL, test_spc03_an_uncited_probe_fails, th);
   TestBit.run_ex("SPC04_a_passing_tree_is_current_ok", NULL, test_spc04_a_passing_tree_is_current_ok, th);
   TestBit.run_ex("SPC05_a_failing_probe_names_its_citing_section", NULL, test_spc05_a_failing_probe_names_its_citing_section, th);
   return TestBit.report();
}
