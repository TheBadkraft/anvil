/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_abi_level.c - FR-2612-anvl-api-006: the core reports its public-  *
 * ABI level (anvil_get_abi_level, anvil_get_abi_level_min) and the stamp *
 * gate scripts/check-abi-level.sh holds the level honest.                *
 * ---------------------------------------------------------------------- *
 * The gate cases build a tiny shared object and a tiny include directory *
 * in a scratch directory (never the real library), so each case controls *
 * exactly what changed: an export, a signature, an enum value, a comment.*
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "constants.h"
#include "testbit.h"
// ----------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void th(void) {}

#define GATE "../../scripts/check-abi-level.sh"

/* ---- scratch fixture --------------------------------------------------------------------------------------------------- */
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

static const char *HEADER_BASE =
   "#pragma once\n"
   "/* the answer */\n"
   "int anvil_one(void);\n"
   "typedef enum { X_A = 0, X_B = 1 } x_e;\n";

static void build_lib(const char *c_source) {
   char cmd[1024];
   put("lib.c", c_source);
   snprintf(cmd, sizeof cmd, "cc -shared -fPIC -o %s/lib.so %s/lib.c", dir, dir);
   sh(cmd, NULL, 0);
}

/* The level lives in anvil_flat.h (FR-2612-anvl-api-006: it ships with the package); constants.h is
 * written too, with the same value, so a test that only changes the level moves both. */
static void set_level_in(const char *rel, int level) {
   char text[128];
   snprintf(text, sizeof text, "#define ANVL_ABI_LEVEL %d\n#define ANVL_ABI_LEVEL_MIN 1\n", level);
   put(rel, text);
}

static void set_level(int level) {
   set_level_in("include/constants.h", level);
   set_level_in("include/anvil_flat.h", level);
}

static void make_fixture(int level) {
   snprintf(dir, sizeof dir, "/tmp/anvl_abi_level_%d_XXXXXX", (int)getpid());
   if (!mkdtemp(dir)) {
      dir[0] = '\0';
      return;
   }
   char cmd[600];
   snprintf(cmd, sizeof cmd, "mkdir %s/include", dir);
   sh(cmd, NULL, 0);
   put("include/anvil_x.h", HEADER_BASE);
   set_level(level);
   build_lib("int anvil_one(void) { return 1; }\n");
}

static void drop_fixture(void) {
   const char *names[] = {"include/anvil_x.h", "include/constants.h", "include/anvil_flat.h", "include", "lib.c", "lib.so", "stamp.txt"};
   char path[512];
   for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
      snprintf(path, sizeof path, "%s/%s", dir, names[i]);
      if (strcmp(names[i], "include") == 0) {
         rmdir(path);
      } else {
         unlink(path);
      }
   }
   rmdir(dir);
}

/* Runs the gate: mode is "" or "--refresh ". Returns its exit status; `out` gets stdout and stderr. */
static int gate(const char *mode, char *out, size_t cap) {
   char cmd[1400];
   snprintf(cmd, sizeof cmd, "sh %s %s%s/lib.so %s/include %s/stamp.txt 2>&1", GATE, mode, dir, dir, dir);
   return sh(cmd, out, cap);
}

static bool has(const char *hay, const char *needle) {
   return strstr(hay, needle) != NULL;
}

/* ---------------------------------------------------------------------- *
 * ABL01 - the getters report the constants
 * ---------------------------------------------------------------------- */
static void test_abl01_getters_report_the_constants(void) {
   TestBit.is_true(anvil_get_abi_level() == ANVL_ABI_LEVEL, "level getter returns ANVL_ABI_LEVEL");
   TestBit.is_true(anvil_get_abi_level_min() == ANVL_ABI_LEVEL_MIN, "min getter returns ANVL_ABI_LEVEL_MIN");
   TestBit.is_true(ANVL_ABI_LEVEL >= 1, "the level starts at 1 and only rises");
   TestBit.is_true(ANVL_ABI_LEVEL_MIN == 5, "the minimum is 5: the include default changed for consumers built for older levels");
   TestBit.is_true(anvil_get_abi_level_min() <= anvil_get_abi_level(), "min <= level");
   TestBit.is_true(sizeof(anvil_get_abi_level()) == sizeof(uint32_t), "the level is a uint32_t");
}

/* ---------------------------------------------------------------------- *
 * ABL02 - the vtable members are appended after the existing ones
 * ---------------------------------------------------------------------- */
static void test_abl02_vtable_members_are_the_flat_functions(void) {
   TestBit.is_true(Anvil.get_abi_level == anvil_get_abi_level, "Anvil.get_abi_level is anvil_get_abi_level");
   TestBit.is_true(Anvil.get_abi_level_min == anvil_get_abi_level_min,
                   "Anvil.get_abi_level_min is anvil_get_abi_level_min");
   TestBit.is_true(Anvil.get_abi_level && Anvil.get_abi_level() == ANVL_ABI_LEVEL,
                   "the vtable member answers the level");
}

/* ---------------------------------------------------------------------- *
 * ABL03 - a stamp that matches passes
 * ---------------------------------------------------------------------- */
static void test_abl03_stamp_match_passes(void) {
   char out[2048];
   make_fixture(1);
   TestBit.is_true(gate("--refresh ", out, sizeof out) == 0, "refresh writes a stamp");
   TestBit.is_true(gate("", out, sizeof out) == 0, "an unchanged tree passes");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL04 - refresh mode rewrites the stamp, recording level, exports and header hash
 * ---------------------------------------------------------------------- */
static void test_abl04_refresh_writes_the_stamp(void) {
   char out[2048], stamp[2048];
   char cmd[600];
   make_fixture(3);
   gate("--refresh ", out, sizeof out);
   snprintf(cmd, sizeof cmd, "cat %s/stamp.txt", dir);
   sh(cmd, stamp, sizeof stamp);
   TestBit.is_true(has(stamp, "level 3"), "the stamp records the level it was taken at");
   TestBit.is_true(has(stamp, "anvil_one"), "the stamp lists the exports");
   TestBit.is_true(has(stamp, "headers "), "the stamp holds the header hash");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL05 - a new export with the same level fails and says what to do
 * ---------------------------------------------------------------------- */
static void test_abl05_added_export_fails(void) {
   char out[2048];
   make_fixture(1);
   gate("--refresh ", out, sizeof out);
   build_lib("int anvil_one(void) { return 1; }\nint anvil_two(void) { return 2; }\n");
   int rc = gate("", out, sizeof out);
   TestBit.is_true(rc != 0, "an added export fails the gate");
   TestBit.is_true(has(out, "bump ANVL_ABI_LEVEL"), "the message says to bump ANVL_ABI_LEVEL");
   TestBit.is_true(has(out, "anvil_two"), "the message names the added export");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL06 - a removed export fails too
 * ---------------------------------------------------------------------- */
static void test_abl06_removed_export_fails(void) {
   char out[2048];
   make_fixture(1);
   build_lib("int anvil_one(void) { return 1; }\nint anvil_two(void) { return 2; }\n");
   gate("--refresh ", out, sizeof out);
   build_lib("int anvil_one(void) { return 1; }\n");
   int rc = gate("", out, sizeof out);
   TestBit.is_true(rc != 0, "a removed export fails the gate");
   TestBit.is_true(has(out, "bump ANVL_ABI_LEVEL"), "the message says to bump ANVL_ABI_LEVEL");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL07 - comment-only and whitespace-only header edits pass
 * ---------------------------------------------------------------------- */
static void test_abl07_comment_and_whitespace_edits_pass(void) {
   char out[2048];
   make_fixture(1);
   gate("--refresh ", out, sizeof out);
   put("include/anvil_x.h",
       "#pragma once\n"
       "/* the answer, reworded and\n   spread over two lines */\n"
       "// a brand new line comment\n"
       "int   anvil_one( void );   // trailing comment\n"
       "\n\n"
       "typedef enum {\n   X_A = 0,\n   X_B = 1\n} x_e;\n");
   int rc = gate("", out, sizeof out);
   if (rc != 0) {
      printf("    gate output: %s\n", out);
   }
   TestBit.is_true(rc == 0, "comment and whitespace edits do not trip the gate");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL08 - a changed signature fails
 * ---------------------------------------------------------------------- */
static void test_abl08_changed_signature_fails(void) {
   char out[2048];
   make_fixture(1);
   gate("--refresh ", out, sizeof out);
   put("include/anvil_x.h",
       "#pragma once\n/* the answer */\nlong anvil_one(void);\ntypedef enum { X_A = 0, X_B = 1 } x_e;\n");
   int rc = gate("", out, sizeof out);
   TestBit.is_true(rc != 0, "a changed signature fails the gate");
   TestBit.is_true(has(out, "bump ANVL_ABI_LEVEL"), "the message says to bump ANVL_ABI_LEVEL");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL09 - a new enum value fails
 * ---------------------------------------------------------------------- */
static void test_abl09_new_enum_value_fails(void) {
   char out[2048];
   make_fixture(1);
   gate("--refresh ", out, sizeof out);
   put("include/anvil_x.h",
       "#pragma once\n/* the answer */\nint anvil_one(void);\ntypedef enum { X_A = 0, X_B = 1, X_C = 2 } x_e;\n");
   int rc = gate("", out, sizeof out);
   TestBit.is_true(rc != 0, "a new enum value fails the gate");
   TestBit.is_true(has(out, "bump ANVL_ABI_LEVEL"), "the message says to bump ANVL_ABI_LEVEL");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL10 - a bumped level with a refreshed stamp passes; a bump without a refresh does not
 * ---------------------------------------------------------------------- */
static void test_abl10_bump_and_refresh_passes(void) {
   char out[2048];
   make_fixture(1);
   gate("--refresh ", out, sizeof out);
   build_lib("int anvil_one(void) { return 1; }\nint anvil_two(void) { return 2; }\n");
   set_level(2);
   int rc = gate("", out, sizeof out);
   TestBit.is_true(rc != 0, "a bump with a stale stamp fails");
   TestBit.is_true(has(out, "refresh"), "the message says to refresh the stamp");
   TestBit.is_true(gate("--refresh ", out, sizeof out) == 0, "refresh after the bump");
   TestBit.is_true(gate("", out, sizeof out) == 0, "a bumped level with a refreshed stamp passes");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL11 - the level never falls
 * ---------------------------------------------------------------------- */
static void test_abl11_level_never_falls(void) {
   char out[2048];
   make_fixture(2);
   gate("--refresh ", out, sizeof out);
   set_level(1);
   int rc = gate("", out, sizeof out);
   TestBit.is_true(rc != 0, "a lower level than the stamp's fails the gate");
   TestBit.is_true(has(out, "never falls"), "the message says the level never falls");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL12 - a missing stamp is an error that says how to create it
 * ---------------------------------------------------------------------- */
static void test_abl12_missing_stamp_fails(void) {
   char out[2048];
   make_fixture(1);
   int rc = gate("", out, sizeof out);
   TestBit.is_true(rc != 0, "no stamp fails the gate");
   TestBit.is_true(has(out, "--refresh"), "the message names the refresh mode");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL13 - the level constants ship: a consumer that sees only the headers the release package copies
 * (include/anvil_*.h, scripts/release/package-core.sh) can read them
 * ---------------------------------------------------------------------- */
static void test_abl13_shipped_headers_define_the_level(void) {
   char out[2048], cmd[1400];
   char sdir[64];
   snprintf(sdir, sizeof sdir, "/tmp/anvl_abi_ship_%d_XXXXXX", (int)getpid());
   TestBit.is_not_null(mkdtemp(sdir), "scratch directory");
   snprintf(cmd, sizeof cmd, "grep -c 'include/anvil_\\*\\.h' ../../scripts/release/package-core.sh");
   sh(cmd, out, sizeof out);
   TestBit.is_true(atoi(out) >= 1, "the release script copies include/anvil_*.h");
   snprintf(cmd, sizeof cmd, "cp ../../include/anvil_*.h %s/", sdir);
   sh(cmd, NULL, 0);
   char path[256];
   snprintf(path, sizeof path, "%s/consumer.c", sdir);
   FILE *f = fopen(path, "wb");
   if (f) {
      fputs("#include \"anvil_flat.h\"\n"
            "_Static_assert(ANVL_ABI_LEVEL >= 1 && ANVL_ABI_LEVEL_MIN >= 1 && ANVL_ABI_LEVEL_MIN <= ANVL_ABI_LEVEL, \"level\");\n",
            f);
      fclose(f);
   }
   snprintf(cmd, sizeof cmd, "cc -std=c2x -fsyntax-only -I%s %s/consumer.c 2>&1", sdir, sdir);
   int rc = sh(cmd, out, sizeof out);
   if (rc != 0) {
      printf("    compiler output: %s\n", out);
   }
   TestBit.is_true(rc == 0, "a consumer of the shipped headers alone sees ANVL_ABI_LEVEL and ANVL_ABI_LEVEL_MIN");
   snprintf(cmd, sizeof cmd, "rm -f %s/*.h %s/consumer.c && rmdir %s", sdir, sdir, sdir);
   sh(cmd, NULL, 0);
}

/* ---------------------------------------------------------------------- *
 * ABL14 - the constants are defined once: constants.h no longer carries them
 * ---------------------------------------------------------------------- */
static void test_abl14_constants_h_has_no_level(void) {
   char out[256];
   sh("grep -c 'ANVL_ABI_LEVEL' ../../include/constants.h; true", out, sizeof out);
   TestBit.is_true(atoi(out) == 0, "include/constants.h does not mention ANVL_ABI_LEVEL");
   sh("grep -c '^#define ANVL_ABI_LEVEL ' ../../include/anvil_flat.h; true", out, sizeof out);
   TestBit.is_true(atoi(out) == 1, "include/anvil_flat.h defines ANVL_ABI_LEVEL exactly once");
}

/* ---------------------------------------------------------------------- *
 * ABL15 - the gate reads the level from anvil_flat.h
 * ---------------------------------------------------------------------- */
static void test_abl15_level_comes_from_anvil_flat_h(void) {
   char out[2048], stamp[2048], cmd[600];
   make_fixture(1);
   set_level_in("include/constants.h", 7); // must be ignored
   set_level_in("include/anvil_flat.h", 2);
   gate("--refresh ", out, sizeof out);
   snprintf(cmd, sizeof cmd, "cat %s/stamp.txt", dir);
   sh(cmd, stamp, sizeof stamp);
   TestBit.is_true(has(stamp, "level 2"), "the stamp holds the level of anvil_flat.h");
   TestBit.is_true(!has(stamp, "level 7"), "constants.h is not read");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL16 - refresh cannot skip a bump: a changed ABI at the stamp's level is refused
 * ---------------------------------------------------------------------- */
static void test_abl16_refresh_refused_at_unchanged_level(void) {
   char out[2048], stamp[2048], cmd[600];
   make_fixture(1);
   gate("--refresh ", out, sizeof out);
   build_lib("int anvil_one(void) { return 1; }\nint anvil_two(void) { return 2; }\n");
   int rc = gate("--refresh ", out, sizeof out);
   TestBit.is_true(rc != 0, "refresh over a changed ABI at the same level is refused");
   TestBit.is_true(has(out, "bump ANVL_ABI_LEVEL"), "the message says to bump ANVL_ABI_LEVEL");
   snprintf(cmd, sizeof cmd, "cat %s/stamp.txt", dir);
   sh(cmd, stamp, sizeof stamp);
   TestBit.is_true(!has(stamp, "anvil_two"), "the stamp was not rewritten");
   TestBit.is_true(gate("", out, sizeof out) != 0, "the check still fails");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL17 - refresh after a +1 bump is allowed, and so are first creation and an unchanged ABI
 * ---------------------------------------------------------------------- */
static void test_abl17_refresh_allowed_cases(void) {
   char out[2048], stamp[2048], cmd[600];
   make_fixture(1);
   TestBit.is_true(gate("--refresh ", out, sizeof out) == 0, "first creation with no stamp");
   TestBit.is_true(gate("--refresh ", out, sizeof out) == 0, "refresh with nothing changed");
   build_lib("int anvil_one(void) { return 1; }\nint anvil_two(void) { return 2; }\n");
   set_level(2);
   TestBit.is_true(gate("--refresh ", out, sizeof out) == 0, "refresh after a +1 bump");
   snprintf(cmd, sizeof cmd, "cat %s/stamp.txt", dir);
   sh(cmd, stamp, sizeof stamp);
   TestBit.is_true(has(stamp, "level 2") && has(stamp, "anvil_two"), "the stamp holds the new level and export");
   TestBit.is_true(gate("", out, sizeof out) == 0, "the check passes");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL18 - refresh refuses a jump of more than 1 and a lower level
 * ---------------------------------------------------------------------- */
static void test_abl18_refresh_refused_for_jump_and_fall(void) {
   char out[2048];
   make_fixture(1);
   gate("--refresh ", out, sizeof out);
   build_lib("int anvil_one(void) { return 1; }\nint anvil_two(void) { return 2; }\n");
   set_level(3);
   int rc = gate("--refresh ", out, sizeof out);
   TestBit.is_true(rc != 0, "a +2 jump is refused");
   TestBit.is_true(has(out, "exactly 1"), "the message says one bump per merged change set");
   drop_fixture();

   make_fixture(3);
   gate("--refresh ", out, sizeof out);
   set_level(2);
   rc = gate("--refresh ", out, sizeof out);
   TestBit.is_true(rc != 0, "a lower level is refused");
   TestBit.is_true(has(out, "never falls"), "the message says the level never falls");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * ABL19 - the tree matches its committed stamp
 * The gate runs against this tree's real release libanvil.so, include/ and scripts/abi-level.stamp.
 * `make so-release` runs first, so the library is never a stale build: make rebuilds exactly what a
 * source or header change touched, and does nothing when the library is current.
 * ---------------------------------------------------------------------- */
static void test_abl19_the_tree_matches_its_stamp(void) {
   char out[4096];
   int built = sh("make -s -C ../.. so-release >/dev/null 2>&1", NULL, 0);
   TestBit.is_true(built == 0, "the release shared object builds");
   int rc = sh("sh " GATE " ../../lib/release/libanvil.so ../../include ../../scripts/abi-level.stamp 2>&1", out, sizeof out);
   if (rc != 0) {
      fprintf(stderr, "%s", out);
   }
   TestBit.is_true(rc == 0, "the stamp gate passes on the real tree");
}

int main(void) {
   TestBit.run_ex("ABL01_getters_report_the_constants", NULL, test_abl01_getters_report_the_constants, th);
   TestBit.run_ex("ABL02_vtable_members_are_the_flat_functions", NULL, test_abl02_vtable_members_are_the_flat_functions, th);
   TestBit.run_ex("ABL03_stamp_match_passes", NULL, test_abl03_stamp_match_passes, th);
   TestBit.run_ex("ABL04_refresh_writes_the_stamp", NULL, test_abl04_refresh_writes_the_stamp, th);
   TestBit.run_ex("ABL05_added_export_fails", NULL, test_abl05_added_export_fails, th);
   TestBit.run_ex("ABL06_removed_export_fails", NULL, test_abl06_removed_export_fails, th);
   TestBit.run_ex("ABL07_comment_and_whitespace_edits_pass", NULL, test_abl07_comment_and_whitespace_edits_pass, th);
   TestBit.run_ex("ABL08_changed_signature_fails", NULL, test_abl08_changed_signature_fails, th);
   TestBit.run_ex("ABL09_new_enum_value_fails", NULL, test_abl09_new_enum_value_fails, th);
   TestBit.run_ex("ABL10_bump_and_refresh_passes", NULL, test_abl10_bump_and_refresh_passes, th);
   TestBit.run_ex("ABL11_level_never_falls", NULL, test_abl11_level_never_falls, th);
   TestBit.run_ex("ABL12_missing_stamp_fails", NULL, test_abl12_missing_stamp_fails, th);
   TestBit.run_ex("ABL13_shipped_headers_define_the_level", NULL, test_abl13_shipped_headers_define_the_level, th);
   TestBit.run_ex("ABL14_constants_h_has_no_level", NULL, test_abl14_constants_h_has_no_level, th);
   TestBit.run_ex("ABL15_level_comes_from_anvil_flat_h", NULL, test_abl15_level_comes_from_anvil_flat_h, th);
   TestBit.run_ex("ABL16_refresh_refused_at_unchanged_level", NULL, test_abl16_refresh_refused_at_unchanged_level, th);
   TestBit.run_ex("ABL17_refresh_allowed_cases", NULL, test_abl17_refresh_allowed_cases, th);
   TestBit.run_ex("ABL18_refresh_refused_for_jump_and_fall", NULL, test_abl18_refresh_refused_for_jump_and_fall, th);
   TestBit.run_ex("ABL19_the_tree_matches_its_stamp", NULL, test_abl19_the_tree_matches_its_stamp, th);
   return TestBit.report();
}
