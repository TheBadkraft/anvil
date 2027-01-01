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
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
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
   const char *base = getenv("TMPDIR");
   if (base && strchr(base, '\'')) {
      fprintf(stderr, "test_spec_check: TMPDIR contains a single quote (%s); the fixture shell commands quote paths with '\n", base);
      exit(2);
   }
   snprintf(dir, sizeof dir, "%s/anvl_spec_check_%d_XXXXXX", base && *base ? base : "/tmp", (int)getpid());
   if (!mkdtemp(dir)) {
      dir[0] = '\0';
      return;
   }
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/spec/probes/LEX' '%s/src/include' '%s/src/src'", dir, dir, dir);
   sh(cmd, NULL, 0);
   put("spec/anvl-spec.md", SPEC_PLAIN);
   probe("LEX-001", EXPECT_PASS);
   put("dump", "#!/bin/sh\necho 'anvil-dump format 1'\necho 'status ok'\necho 'value type=BARE text=\"a\"'\n");
   snprintf(cmd, sizeof cmd, "chmod +x '%s/dump'", dir);
   sh(cmd, NULL, 0);
   put("src/include/anvil_error_codes.h", "/* no codes */\n");
   put("src/src/x.c", "int x;\n");
   snprintf(cmd, sizeof cmd,
            "cd '%s/src' && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && git init -q && git add -A && "
            "git -c user.name=t -c user.email=t@example.invalid commit -q -m init",
            dir);
   sh(cmd, NULL, 0);
}

static void drop_fixture(void) {
   char cmd[600];
   if (dir[0] && strstr(dir, "/anvl_spec_check_") != NULL) {
      snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
      sh(cmd, NULL, 0);
   }
}

static int run_current(char *out, size_t cap) {
   char cmd[1400];
   snprintf(cmd, sizeof cmd, "python3 %s --check-current '%s/spec' --src '%s/src' --dump '%s/dump' 2>&1", CHECKER, dir, dir, dir);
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

/* ---- build-from-HEAD fixtures (no --dump) ------------------------------------------------------------------------------- *
 * The scratch repo commits a Makefile whose anvil-dump target copies tools/fake-dump.sh to build/tools/anvil-dump and records
 * the WITH_ASL it was given; the fake dump prints that value on its first line, so the report shows what the build saw.
 * ------------------------------------------------------------------------------------------------------------------------- */
static void make_build_fixture(bool build_fails) {
   char cmd[1024];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/tmp' '%s/src/tools'", dir, dir);
   sh(cmd, NULL, 0);
   if (build_fails) {
      put("src/Makefile", "anvil-dump:\n\t@echo fake build breaks >&2; exit 1\n");
   } else {
      put("src/Makefile",
          "anvil-dump:\n\t@mkdir -p build/tools\n\t@cp tools/fake-dump.sh build/tools/anvil-dump\n"
          "\t@echo \"with_asl=$(WITH_ASL)\" > build/tools/asl.txt\n");
   }
   put("src/tools/fake-dump.sh",
       "#!/bin/sh\necho \"anvil-dump format 1 $(cat \"$(dirname \"$0\")/asl.txt\")\"\necho 'status ok'\n"
       "echo 'value type=BARE text=\"a\"'\n");
   snprintf(cmd, sizeof cmd,
            "cd '%s/src' && chmod +x tools/fake-dump.sh && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && "
            "git add -A && git -c user.name=t -c user.email=t@example.invalid commit -q -m build",
            dir);
   sh(cmd, NULL, 0);
}

/* Runs --check-current with no --dump and TMPDIR = <dir>/tmp. */
static int run_current_building(char *out, size_t cap) {
   char cmd[1400];
   snprintf(cmd, sizeof cmd, "TMPDIR='%s/tmp' python3 %s --check-current '%s/spec' --src '%s/src' 2>&1", dir, CHECKER, dir, dir);
   return sh(cmd, out, cap);
}

static void src_status(char *out, size_t cap) {
   char cmd[600];
   snprintf(cmd, sizeof cmd, "git -C '%s/src' status --porcelain --ignored 2>&1", dir);
   sh(cmd, out, cap);
}

static void tmp_listing(char *out, size_t cap) {
   char cmd[600];
   snprintf(cmd, sizeof cmd, "ls -A '%s/tmp' 2>&1", dir);
   sh(cmd, out, cap);
}

static bool src_has_build(void) {
   char cmd[600];
   snprintf(cmd, sizeof cmd, "test -e '%s/src/build'", dir);
   return sh(cmd, NULL, 0) == 0;
}

/* ---------------------------------------------------------------------- *
 * SPC06 - without --dump it builds from HEAD (no WITH_ASL) and cleans up
 * ---------------------------------------------------------------------- */
static void test_spc06_without_dump_it_builds_from_head_and_cleans_up(void) {
   static char out[16384], before[1024], after[1024], tmp[1024];
   make_build_fixture(false);
   src_status(before, sizeof before);
   int rc = run_current_building(out, sizeof out);
   src_status(after, sizeof after);
   tmp_listing(tmp, sizeof tmp);
   TestBit.is_true(rc == 0, "a passing tree built from HEAD exits 0");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(has(out, "with_asl=") && !has(out, "with_asl=0"), "the build was given no WITH_ASL");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   TestBit.is_true(before[0] == '\0' && after[0] == '\0', "git status --ignored of --src is empty before and after");
   TestBit.is_true(!src_has_build(), "no build/ appears in --src");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC07 - --area never prints CURRENT OK; it prints CURRENT PARTIAL
 * ---------------------------------------------------------------------- */
static void test_spc07_area_never_prints_current_ok(void) {
   static char out[16384];
   char cmd[1400];
   make_fixture();
   snprintf(cmd, sizeof cmd, "python3 %s --check-current '%s/spec' --src '%s/src' --dump '%s/dump' --area LEX 2>&1", CHECKER, dir,
            dir, dir);
   int rc = sh(cmd, out, sizeof out);
   TestBit.is_true(rc != 0, "a partial run exits nonzero");
   TestBit.is_true(!has(out, "CURRENT OK"), "a partial run never prints CURRENT OK");
   TestBit.is_true(has(out, "CURRENT PARTIAL"), "a partial run prints CURRENT PARTIAL");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC08 - a failed build fails, names the build failure and cleans up
 * ---------------------------------------------------------------------- */
static void test_spc08_a_failed_build_fails_and_cleans_up(void) {
   static char out[16384], before[1024], after[1024], tmp[1024];
   make_build_fixture(true);
   src_status(before, sizeof before);
   int rc = run_current_building(out, sizeof out);
   src_status(after, sizeof after);
   tmp_listing(tmp, sizeof tmp);
   TestBit.is_true(rc != 0, "a failed build exits nonzero");
   TestBit.is_true(has(out, "build failed"), "the message names the build failure");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   TestBit.is_true(before[0] == '\0' && after[0] == '\0', "git status --ignored of --src is empty before and after");
   TestBit.is_true(!src_has_build(), "no build/ appears in --src");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC09 - an --area run against a spec with a catalogue is partial: the
 * codes only the other areas cover are not "uncovered" for it
 * ---------------------------------------------------------------------- */
static void make_catalogue_fixture(void) {
   char cmd[1024];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/spec/probes/DOC'", dir);
   sh(cmd, NULL, 0);
   put("spec/anvl-spec.md",
       "# Spec\n\nStatus: main commit abc1234.\n\n<!-- catalogue-scope: 4000-4099 -->\n\n## 3. Words\n\nA word. [LEX-001, DOC-001]\n\n"
       "## 12. Error codes\n\n| Code | Name | Condition |\n|---|---|---|\n| 4017 | ANVL_ERR_A | a |\n| 4018 | ANVL_ERR_B | b |\n");
   put("src/include/anvil_error_codes.h", "ANVL_ERR_A = 4017,\nANVL_ERR_B = 4018,\n");
   probe("LEX-001", "status error\ncode 4017\n");
   put("spec/probes/DOC/DOC-001.anvl", "a;\n");
   put("spec/probes/DOC/DOC-001.expect", "status error\ncode 4018\n");
   put("dump",
       "#!/bin/sh\necho 'anvil-dump format 1'\necho 'status error'\n"
       "echo 'error code=4017 name=ANVL_ERR_A message=m line=1 column=1 '\n"
       "echo 'error code=4018 name=ANVL_ERR_B message=m line=1 column=1 '\n");
   snprintf(cmd, sizeof cmd,
            "cd '%s/src' && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && git add -A && "
            "git -c user.name=t -c user.email=t@example.invalid commit -q -m catalogue",
            dir);
   sh(cmd, NULL, 0);
}

static void test_spc09_area_run_with_a_catalogue_is_partial(void) {
   static char out[16384];
   char cmd[1400];
   make_catalogue_fixture();
   int rc_all = run_current(out, sizeof out);
   TestBit.is_true(rc_all == 0 && has(out, "CURRENT OK"), "the whole run of the fixture is CURRENT OK");
   snprintf(cmd, sizeof cmd, "python3 %s --check-current '%s/spec' --src '%s/src' --dump '%s/dump' --area LEX 2>&1", CHECKER, dir,
            dir, dir);
   int rc = sh(cmd, out, sizeof out);
   TestBit.is_true(rc == 1, "a passing area run exits 1");
   TestBit.is_true(!has(out, "CURRENT OK"), "an area run never prints CURRENT OK");
   TestBit.is_true(!has(out, "CURRENT FAIL"), "the codes the other areas cover are not uncovered");
   TestBit.is_true(has(out, "CURRENT PARTIAL"), "a passing area run prints CURRENT PARTIAL");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC10 - SIGTERM during the build removes the temporary directory
 * ---------------------------------------------------------------------- */
static void nap_ms(long ms) {
   struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
   nanosleep(&ts, NULL);
}

static bool tmp_has_build_dir(void) {
   char path[512];
   snprintf(path, sizeof path, "%s/tmp", dir);
   DIR *d = opendir(path);
   bool found = false;
   struct dirent *e;
   while (d && (e = readdir(d)) != NULL) {
      found = found || strncmp(e->d_name, "spec-check-", 11) == 0;
   }
   if (d) {
      closedir(d);
   }
   return found;
}

static void test_spc10_sigterm_during_the_build_cleans_up(void) {
   static char before[1024], after[1024], tmp[1024];
   char tmpdir[600];
   make_build_fixture(false);
   put("src/Makefile", "anvil-dump:\n\t@sleep 5\n");
   char cmd[1024];
   snprintf(cmd, sizeof cmd,
            "cd '%s/src' && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && git add -A && "
            "git -c user.name=t -c user.email=t@example.invalid commit -q -m slow",
            dir);
   sh(cmd, NULL, 0);
   src_status(before, sizeof before);
   snprintf(tmpdir, sizeof tmpdir, "%s/tmp", dir);
   fflush(NULL);
   pid_t pid = fork();
   if (pid == 0) {
      char spec[600], src[600];
      snprintf(spec, sizeof spec, "%s/spec", dir);
      snprintf(src, sizeof src, "%s/src", dir);
      setpgid(0, 0);
      setenv("TMPDIR", tmpdir, 1);
      if (freopen("/dev/null", "w", stdout) && freopen("/dev/null", "w", stderr)) {
         execlp("python3", "python3", CHECKER, "--check-current", spec, "--src", src, (char *)NULL);
      }
      _exit(127);
   }
   if (pid < 0) { /* never let -1 reach setpgid or kill: kill(-1, ...) signals every process of this user */
      TestBit.is_true(false, "fork failed");
      drop_fixture();
      return;
   }
   if (pid > 1) {
      setpgid(pid, pid); /* also from the parent, so the group exists whichever side runs first */
   }
   bool appeared = false;
   for (int i = 0; i < 300 && !appeared; i++) { /* watchdog: 30 s */
      appeared = tmp_has_build_dir();
      if (!appeared) {
         nap_ms(100);
      }
   }
   nap_ms(500); /* let the build reach its sleep */
   if (pid > 1) {
      kill(pid, SIGTERM); /* the checker only; pid is never -1, 0 or 1 here */
   }
   bool stopped = false;
   int status = 0;
   for (int i = 0; i < 150 && !stopped; i++) { /* up to 15 s for the checker to leave on its own */
      stopped = waitpid(pid, &status, WNOHANG) == pid;
      if (!stopped) {
         nap_ms(100);
      }
   }
   if (pid > 1) {
      kill(-pid, SIGKILL); /* the checker's own group: nothing the build started outlives the test */
   }
   if (!stopped) {
      waitpid(pid, &status, 0);
   }
   nap_ms(100);
   tmp_listing(tmp, sizeof tmp);
   src_status(after, sizeof after);
   TestBit.is_true(appeared, "the build's temporary directory appeared in TMPDIR");
   TestBit.is_true(stopped, "the checker stopped within 15 s of SIGTERM");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   TestBit.is_true(before[0] == '\0' && after[0] == '\0', "git status --ignored of --src is empty before and after");
   TestBit.is_true(!src_has_build(), "no build/ appears in --src");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC11 - the build passes no WITH_ASL (FR-2612-anvl-asl-001)
 * The switch is gone: with no check.conf the default
 * build is a plain `make anvil-dump`, so a Makefile that stops when
 * WITH_ASL is set must still build.
 * ---------------------------------------------------------------------- */
static void test_spc11_the_build_passes_no_with_asl(void) {
   static char out[16384], tmp[1024];
   make_build_fixture(false);
   put("src/Makefile",
       "ifneq ($(origin WITH_ASL),undefined)\n$(error WITH_ASL was removed)\nendif\n"
       "anvil-dump:\n\t@mkdir -p build/tools\n\t@cp tools/fake-dump.sh build/tools/anvil-dump\n"
       "\t@echo \"with_asl=$(WITH_ASL)\" > build/tools/asl.txt\n");
   char cmd[1024];
   snprintf(cmd, sizeof cmd,
            "cd '%s/src' && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && git add -A && "
            "git -c user.name=t -c user.email=t@example.invalid commit -q -m no-with-asl",
            dir);
   sh(cmd, NULL, 0);
   int rc = run_current_building(out, sizeof out);
   tmp_listing(tmp, sizeof tmp);
   TestBit.is_true(rc == 0, "a Makefile without WITH_ASL builds and the tree is current");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(!has(out, "WITH_ASL was removed"), "the build was not given WITH_ASL");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC12 - a spec dir whose one spec file is asl-spec.md is checked
 * (FR-2612-anvl-spec-005): the spec file is the dir's one *-spec.md, so
 * the AnvilScript companion can share the checker with Part I.
 * ---------------------------------------------------------------------- */
static void test_spc12_any_one_spec_file_is_checked(void) {
   static char out[8192];
   char from[600], to[600];
   make_fixture();
   snprintf(from, sizeof from, "%s/spec/anvl-spec.md", dir);
   snprintf(to, sizeof to, "%s/spec/asl-spec.md", dir);
   TestBit.is_true(rename(from, to) == 0, "the fixture's spec file is renamed to asl-spec.md");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0, "a passing spec dir with asl-spec.md exits 0");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC13 - two *-spec.md files in one spec dir are refused with exit 2,
 * naming both, in sorted order
 * ---------------------------------------------------------------------- */
static void test_spc13_two_spec_files_are_refused(void) {
   static char out[8192];
   make_fixture();
   put("spec/zz-spec.md", SPEC_PLAIN);
   int rc = run_current(out, sizeof out);
   const char *first = strstr(out, "anvl-spec.md");
   const char *second = strstr(out, "zz-spec.md");
   TestBit.is_true(rc == 2, "two spec files exit 2");
   TestBit.is_true(first != NULL && second != NULL, "the message names both spec files");
   TestBit.is_true(first != NULL && second != NULL && first < second, "the names are in sorted order");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
   drop_fixture();
}

/* --check-current with a given spec dir and anvil-dump (relative to the fixture dir) */
static int run_current_with(const char *spec_rel, const char *dump_rel, char *out, size_t cap) {
   char cmd[1400];
   snprintf(cmd, sizeof cmd, "python3 %s --check-current '%s/%s' --src '%s/src' --dump '%s/%s' 2>&1", CHECKER, dir, spec_rel,
            dir, dir, dump_rel);
   return sh(cmd, out, cap);
}

#define USAGE_LINE "Usage: spec_check.py"

/* ---------------------------------------------------------------------- *
 * SPC14 - a spec dir with no *-spec.md exits 2 with the usage line
 * ---------------------------------------------------------------------- */
static void test_spc14_no_spec_file_is_a_usage_error(void) {
   static char out[8192];
   char path[600];
   make_fixture();
   snprintf(path, sizeof path, "%s/spec/anvl-spec.md", dir);
   TestBit.is_true(remove(path) == 0, "the fixture's spec file is removed");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 2, "a spec dir with no spec file exits 2");
   TestBit.is_true(has(out, "holds no *-spec.md"), "the message says the dir holds no *-spec.md");
   TestBit.is_true(has(out, USAGE_LINE), "the usage line is printed");
   TestBit.is_true(!has(out, "Traceback"), "no traceback");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC15 - a spec dir that does not exist exits 2 with the usage line
 * ---------------------------------------------------------------------- */
static void test_spc15_a_missing_spec_dir_is_a_usage_error(void) {
   static char out[8192];
   make_fixture();
   int rc = run_current_with("no-such-spec-dir", "dump", out, sizeof out);
   TestBit.is_true(rc == 2, "a missing spec dir exits 2");
   TestBit.is_true(has(out, "spec dir is not a directory"), "the message says the spec dir is not a directory");
   TestBit.is_true(has(out, USAGE_LINE), "the usage line is printed");
   TestBit.is_true(!has(out, "Traceback"), "no traceback");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC16 - an anvil-dump that is not executable exits 2 with the usage line
 * ---------------------------------------------------------------------- */
static void test_spc16_a_non_executable_dump_is_a_usage_error(void) {
   static char out[8192];
   char cmd[700];
   make_fixture();
   snprintf(cmd, sizeof cmd, "chmod -x '%s/dump'", dir);
   sh(cmd, NULL, 0);
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 2, "a non-executable anvil-dump exits 2");
   TestBit.is_true(has(out, "anvil-dump is not executable"), "the message names anvil-dump");
   TestBit.is_true(has(out, USAGE_LINE), "the usage line is printed");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC17 - a directory named x-spec.md is not a spec file
 * ---------------------------------------------------------------------- */
static void test_spc17_a_directory_is_not_a_spec_file(void) {
   static char out[8192];
   char path[600];
   make_fixture();
   snprintf(path, sizeof path, "%s/spec/anvl-spec.md", dir);
   TestBit.is_true(remove(path) == 0, "the fixture's spec file is removed");
   snprintf(path, sizeof path, "%s/spec/x-spec.md", dir);
   TestBit.is_true(mkdir(path, 0700) == 0, "a directory x-spec.md is made in the spec dir");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 2, "a spec dir holding only a directory x-spec.md exits 2");
   TestBit.is_true(has(out, "holds no *-spec.md"), "the directory does not count as a spec file");
   TestBit.is_true(has(out, USAGE_LINE), "the usage line is printed");
   TestBit.is_true(!has(out, "Traceback"), "no traceback");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC18 - --check-current refuses an uncommitted edit inside the given
 * spec dir, also when it is not spec/language
 * ---------------------------------------------------------------------- */
static void test_spc18_a_dirty_spec_dir_outside_spec_language_is_refused(void) {
   static char out[16384];
   char cmd[1400];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/src/spec/anvilscript/probes/LEX' && cp -R '%s/spec/probes/LEX/.' '%s/src/spec/anvilscript/probes/LEX/'",
            dir, dir, dir);
   sh(cmd, NULL, 0);
   put("src/spec/anvilscript/asl-spec.md", SPEC_PLAIN);
   snprintf(cmd, sizeof cmd,
            "cd '%s/src' && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && git add -A && "
            "git -c user.name=t -c user.email=t@example.invalid commit -q -m companion",
            dir);
   sh(cmd, NULL, 0);
   int rc_clean = run_current_with("src/spec/anvilscript", "dump", out, sizeof out);
   TestBit.is_true(rc_clean == 0 && has(out, "CURRENT OK"), "the committed companion spec dir is CURRENT OK");
   put("src/spec/anvilscript/asl-spec.md", "# Spec\n\nStatus: main commit abc1234.\n\nEdited, not committed. [LEX-001]\n");
   int rc = run_current_with("src/spec/anvilscript", "dump", out, sizeof out);
   TestBit.is_true(rc == 2, "an uncommitted edit in the spec dir exits 2");
   TestBit.is_true(has(out, "dirty"), "the message says the tree is dirty");
   TestBit.is_true(has(out, "spec/anvilscript/asl-spec.md"), "the message names the dirty path");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
   drop_fixture();
}

/* ---- check.conf fixtures (FR-2612-anvl-spec-005) ------------------------------------------------------------------------ *
 * A spec dir may hold a check.conf that names the make target, the dump tool and extra headers.  The build fixture's Makefile
 * has two targets: anvil-dump, as before, and asl, which installs a second fake whose first line says asl-tool.  Both leave
 * the marker <dir>/built, so a case can tell that no build ran even though the temporary directory is removed afterwards.
 * ------------------------------------------------------------------------------------------------------------------------- */
static void put_conf(const char *text) {
   put("spec/check.conf", text);
}

static void commit_src(const char *msg) {
   char cmd[1024];
   snprintf(cmd, sizeof cmd,
            "cd '%s/src' && export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null && git add -A && "
            "git -c user.name=t -c user.email=t@example.invalid commit -q -m '%s'",
            dir, msg);
   sh(cmd, NULL, 0);
}

static void make_conf_build_fixture(void) {
   char cmd[1024], makefile[2048];
   make_build_fixture(false);
   snprintf(makefile, sizeof makefile,
            "anvil-dump:\n\t@touch '%s/built'\n\t@mkdir -p build/tools\n\t@cp tools/fake-dump.sh build/tools/anvil-dump\n"
            "\t@echo \"with_asl=$(WITH_ASL)\" > build/tools/asl.txt\n"
            "asl:\n\t@touch '%s/built'\n\t@mkdir -p build/tools\n\t@cp tools/fake-asl-dump.sh build/tools/anvil-asl-dump\n",
            dir, dir);
   put("src/Makefile", makefile);
   put("src/tools/fake-asl-dump.sh",
       "#!/bin/sh\necho 'anvil-dump format 1 asl-tool'\necho 'status ok'\necho 'value type=BARE text=\"a\"'\n");
   snprintf(cmd, sizeof cmd, "chmod +x '%s/src/tools/fake-asl-dump.sh'", dir);
   sh(cmd, NULL, 0);
   commit_src("asl target");
}

static bool build_ran(void) {
   char path[600];
   snprintf(path, sizeof path, "%s/built", dir);
   return access(path, F_OK) == 0;
}

/* a refusal of check.conf: a usage error that names the file (and the line, when at is "check.conf:N:") */
static void expect_refusal(int rc, const char *out, const char *at) {
   TestBit.is_true(rc == 2, "a refused check.conf exits 2");
   TestBit.is_true(has(out, at), "the message names check.conf and the line");
   TestBit.is_true(has(out, USAGE_LINE), "the usage line is printed");
   TestBit.is_true(!has(out, "Traceback"), "no traceback");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
}

/* writes the conf into a fresh build fixture, runs without --dump and expects a refusal before any build */
static void expect_refused_before_the_build(const char *conf, const char *at) {
   static char out[16384], tmp[1024];
   make_conf_build_fixture();
   put_conf(conf);
   int rc = run_current_building(out, sizeof out);
   tmp_listing(tmp, sizeof tmp);
   expect_refusal(rc, out, at);
   TestBit.is_true(!build_ran(), "no build ran");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC19 - with no check.conf the build is the one it has always been
 * ---------------------------------------------------------------------- */
static void test_spc19_no_conf_builds_anvil_dump_as_before(void) {
   static char out[16384], tmp[1024];
   make_conf_build_fixture();
   int rc = run_current_building(out, sizeof out);
   tmp_listing(tmp, sizeof tmp);
   TestBit.is_true(rc == 0, "a passing tree with no check.conf exits 0");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(has(out, "with_asl=") && !has(out, "with_asl=0"), "the anvil-dump target ran with no WITH_ASL");
   TestBit.is_true(has(out, "build/tools/anvil-dump\n"), "the tool run is build/tools/anvil-dump");
   TestBit.is_true(!has(out, "asl-tool"), "the other target's tool is not run");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC20 - with no check.conf only include/anvil_error_codes.h is read
 * ---------------------------------------------------------------------- */
static void make_split_header_fixture(const char *core, const char *extra) {
   make_catalogue_fixture();
   put("src/include/anvil_error_codes.h", core);
   put("src/src/extra.h", extra);
   commit_src("split header");
}

static void test_spc20_no_conf_reads_only_the_core_header(void) {
   static char out[16384];
   make_split_header_fixture("ANVL_ERR_A = 4017,\n", "ANVL_ERR_B = 4018,\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "a code defined only in another header exits 1");
   TestBit.is_true(has(out, "catalogue code 4018 (ANVL_ERR_B) is not in the header"), "the report says 4018 is not in the header");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC21 - check.conf names the make target and the tool it builds; a
 * given --dump still wins over the tool
 * ---------------------------------------------------------------------- */
static void test_spc21_conf_target_and_tool_are_used(void) {
   static char out[16384], tmp[1024], status[1024];
   make_conf_build_fixture();
   put_conf("# the companion's reader\n\n  target   asl  \ntool build/tools/anvil-asl-dump\n");
   int rc = run_current_building(out, sizeof out);
   tmp_listing(tmp, sizeof tmp);
   src_status(status, sizeof status);
   TestBit.is_true(rc == 0, "a passing tree exits 0");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(has(out, "asl-tool"), "the conf's target was built and its tool run");
   TestBit.is_true(has(out, "build/tools/anvil-asl-dump\n"), "the report names the conf's tool");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   TestBit.is_true(status[0] == '\0', "git status --ignored of --src is empty");
   TestBit.is_true(!src_has_build(), "no build/ appears in --src");
   rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "with --dump the run is CURRENT OK");
   TestBit.is_true(!has(out, "asl-tool"), "a given --dump wins over the conf's tool");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC22 - a target line may set make variables
 * ---------------------------------------------------------------------- */
static void test_spc22_conf_target_carries_make_variables(void) {
   static char out[16384];
   make_conf_build_fixture();
   put_conf("target anvil-dump WITH_ASL=1\n");
   int rc = run_current_building(out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "a passing tree is CURRENT OK");
   TestBit.is_true(has(out, "with_asl=1"), "the build saw WITH_ASL=1");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC23 - header lines name headers read in addition to the core one
 * ---------------------------------------------------------------------- */
static void test_spc23_conf_headers_are_read_in_addition(void) {
   static char out[16384];
   make_split_header_fixture("ANVL_ERR_A = 4017,\n", "ANVL_ERR_B = 4018,\nANVL_ERR_A = 4017,\n");
   put_conf("header src/extra.h\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "codes of the core header and of the extra header both count");
   TestBit.is_true(!has(out, "defined twice"), "the same name for a number in two headers is no error");
   drop_fixture();

   make_split_header_fixture("/* no codes */\n", "ANVL_ERR_A = 4017,\n");
   put("src/src/more.h", "ANVL_ERR_B = 4018,\n");
   commit_src("second header");
   put_conf("header src/extra.h\nheader src/more.h\n");
   rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "header is repeatable: every named header counts");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC24 - one code number with two names across the headers fails
 * ---------------------------------------------------------------------- */
static void test_spc24_a_code_defined_twice_fails(void) {
   static char out[16384];
   make_split_header_fixture("ANVL_ERR_A = 4017,\nANVL_ERR_B = 4018,\n", "ANVL_ERR_OTHER = 4018,\n");
   put_conf("header src/extra.h\n");
   int rc = run_current(out, sizeof out);
   const char *line = strstr(out, "ERROR code 4018 is defined twice: ");
   TestBit.is_true(rc == 1, "a code defined with two names exits 1");
   TestBit.is_true(line != NULL, "the report has the defined-twice line");
   TestBit.is_true(line != NULL && has(line, "ANVL_ERR_B (include/anvil_error_codes.h)"), "it names the first name and its file");
   TestBit.is_true(line != NULL && has(line, "ANVL_ERR_OTHER (src/extra.h)"), "it names the second name and its file");
   TestBit.is_true(has(out, "CURRENT FAIL"), "the last line says CURRENT FAIL");
   TestBit.is_true(!has(out, USAGE_LINE), "it is a failed check, not a usage error");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC25 - an unknown key is a usage error, in either mode
 * ---------------------------------------------------------------------- */
static void test_spc25_an_unknown_key_is_refused(void) {
   static char out[16384];
   char cmd[1400];
   make_fixture();
   put_conf("# settings\ntool-path build/tools/x\n");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:2:");
   snprintf(cmd, sizeof cmd, "python3 %s '%s/spec' '%s/dump' --src '%s/src' 2>&1", CHECKER, dir, dir, dir);
   rc = sh(cmd, out, sizeof out);
   expect_refusal(rc, out, "check.conf:2:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC26 - a key with no value is refused
 * ---------------------------------------------------------------------- */
static void test_spc26_a_key_without_a_value_is_refused(void) {
   static char out[16384];
   make_fixture();
   put_conf("# settings\ntool   \n");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:2:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC27 - target given twice is refused at the second line
 * ---------------------------------------------------------------------- */
static void test_spc27_target_twice_is_refused(void) {
   static char out[16384];
   make_fixture();
   put_conf("target asl\n# again\ntarget anvil-dump\n");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:3:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC28 - tool given twice is refused at the second line
 * ---------------------------------------------------------------------- */
static void test_spc28_tool_twice_is_refused(void) {
   static char out[16384];
   make_fixture();
   put_conf("tool build/tools/a\n# again\ntool build/tools/b\n");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:3:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC29 - a tool path that leaves --src is refused before any build
 * ---------------------------------------------------------------------- */
static void test_spc29_a_tool_path_leaving_src_is_refused(void) {
   expect_refused_before_the_build("tool ../dump\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump\ntool build/../../dump\n", "check.conf:2:");
   expect_refused_before_the_build("tool /bin/true\n", "check.conf:1:");
}

/* ---------------------------------------------------------------------- *
 * SPC30 - a header path that leaves --src, by a symlink, an absolute
 * path or .., is refused
 * ---------------------------------------------------------------------- */
static void test_spc30_a_header_path_leaving_src_is_refused(void) {
   static char out[16384];
   char cmd[1400], conf[600];
   make_fixture();
   put("outside.h", "/* no codes */\n");
   snprintf(cmd, sizeof cmd, "ln -s ../../outside.h '%s/src/include/out.h'", dir);
   sh(cmd, NULL, 0);
   commit_src("symlink");
   put_conf("# leaves --src through a symlink\nheader include/out.h\n");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:2:");
   snprintf(conf, sizeof conf, "header %s/outside.h\n", dir);
   put_conf(conf);
   rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   put_conf("header ../outside.h\n");
   rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC31 - a target word that make would expand is refused
 * ---------------------------------------------------------------------- */
static void test_spc31_a_target_word_make_would_expand_is_refused(void) {
   expect_refused_before_the_build("target anvil-dump X=$(HOME)\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump $(HOME)\n", "check.conf:1:");
}

/* ---------------------------------------------------------------------- *
 * SPC32 - an option as a target word, or a target line with no target
 * name, is refused
 * ---------------------------------------------------------------------- */
static void test_spc32_an_option_or_no_target_name_is_refused(void) {
   expect_refused_before_the_build("target -B anvil-dump\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump --eval=x\n", "check.conf:1:");
   expect_refused_before_the_build("target WITH_ASL=0\n", "check.conf:1:");
}

/* ---------------------------------------------------------------------- *
 * SPC33 - a check.conf that is no regular file, or is not UTF-8, is
 * refused
 * ---------------------------------------------------------------------- */
static void test_spc33_an_unreadable_conf_is_refused(void) {
   static char out[16384];
   char path[600];
   make_fixture();
   snprintf(path, sizeof path, "%s/spec/check.conf", dir);
   TestBit.is_true(mkdir(path, 0700) == 0, "a directory check.conf is made in the spec dir");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf");
   TestBit.is_true(rmdir(path) == 0, "the directory is removed");
   put_conf("# \xff\xfe not UTF-8\n");
   rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC34 - a tool that is not a regular file is a usage error, whether it
 * comes from check.conf or from --dump
 * ---------------------------------------------------------------------- */
static void expect_not_a_tool(int rc, const char *out) {
   TestBit.is_true(rc == 2, "a tool that is a directory exits 2");
   TestBit.is_true(has(out, "anvil-dump is not executable"), "the message names anvil-dump");
   TestBit.is_true(has(out, USAGE_LINE), "the usage line is printed");
   TestBit.is_true(!has(out, "Traceback"), "no traceback");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
}

static void test_spc34_a_tool_that_is_no_regular_file_is_refused(void) {
   static char out[16384], tmp[1024];
   char cmd[1400];
   make_conf_build_fixture();
   put_conf("tool build/tools\n");
   int rc = run_current_building(out, sizeof out);
   tmp_listing(tmp, sizeof tmp);
   expect_not_a_tool(rc, out);
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
   drop_fixture();

   make_fixture();
   snprintf(cmd, sizeof cmd, "python3 %s '%s/spec' '%s/src' --src '%s/src' 2>&1", CHECKER, dir, dir, dir);
   rc = sh(cmd, out, sizeof out);
   expect_not_a_tool(rc, out);
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC35 - --check-current refuses an uncommitted edit in a header that
 * check.conf names, also outside the reader paths
 * ---------------------------------------------------------------------- */
static void test_spc35_a_dirty_conf_header_is_refused(void) {
   static char out[16384];
   char cmd[700];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/src/extra'", dir);
   sh(cmd, NULL, 0);
   put("src/extra/codes.h", "/* no codes */\n");
   commit_src("extra header");
   put_conf("header extra/codes.h\n");
   int rc_clean = run_current(out, sizeof out);
   TestBit.is_true(rc_clean == 0 && has(out, "CURRENT OK"), "the committed header is CURRENT OK");
   put("src/extra/codes.h", "/* edited, not committed */\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 2, "an uncommitted edit in a conf header exits 2");
   TestBit.is_true(has(out, "dirty --src"), "the message says the tree is dirty");
   TestBit.is_true(has(out, "extra/codes.h"), "the message names the dirty header");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC36 - the only make variables a target line may set are the feature
 * switches, WITH_<NAME>=0 or =1
 * ---------------------------------------------------------------------- */
static void test_spc36_only_feature_switches_reach_make(void) {
   expect_refused_before_the_build("target anvil-dump SHELL=/abs/x.sh\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump MAKEFILES=x.mk\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump MAKEFLAGS=i\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump CC=gcc\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump SIGMA_CORE=x\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump WITH_ASL=2\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump SHELL=1\n", "check.conf:1:");
   expect_refused_before_the_build("target anvil-dump CC=0\n", "check.conf:1:");
}

/* ---------------------------------------------------------------------- *
 * SPC37 - a header or spec dir named like a git pathspec hides nothing
 * from the dirty check
 * ---------------------------------------------------------------------- */
static void expect_dirty_source(int rc, const char *out) {
   TestBit.is_true(rc == 2, "an uncommitted edit under src/ exits 2");
   TestBit.is_true(has(out, "dirty --src"), "the message says the tree is dirty");
   TestBit.is_true(has(out, "src/x.c"), "the message names the dirty path");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
}

static void test_spc37_a_pathspec_like_name_hides_nothing(void) {
   static char out[16384];
   char cmd[1400];
   make_fixture();
   put("src/:!src", "/* no codes */\n");
   commit_src("a header named like a pathspec");
   put_conf("header :!src\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the committed header is CURRENT OK");
   put("src/src/x.c", "int x; /* edited, not committed */\n");
   rc = run_current(out, sizeof out);
   expect_dirty_source(rc, out);
   drop_fixture();

   make_fixture();
   snprintf(cmd, sizeof cmd, "cp -R '%s/spec' '%s/src/:!src'", dir, dir);
   sh(cmd, NULL, 0);
   commit_src("a spec dir named like a pathspec");
   put("src/src/x.c", "int x; /* edited, not committed */\n");
   rc = run_current_with("src/:!src", "dump", out, sizeof out);
   expect_dirty_source(rc, out);
   drop_fixture();
}

/* writes the conf into the build fixture that is already there and expects a refusal before any build */
static void expect_header_refused(const char *conf, const char *why) {
   static char out[16384], tmp[1024];
   put_conf(conf);
   int rc = run_current_building(out, sizeof out);
   tmp_listing(tmp, sizeof tmp);
   expect_refusal(rc, out, "check.conf:1:");
   TestBit.is_true(has(out, why), "the message says what is wrong with the header");
   TestBit.is_true(!build_ran(), "no build ran");
   TestBit.is_true(tmp[0] == '\0', "TMPDIR is empty afterwards");
}

/* ---------------------------------------------------------------------- *
 * SPC38 - a header that is not UTF-8 is refused before the build
 * ---------------------------------------------------------------------- */
static void test_spc38_a_header_that_is_not_utf8_is_refused(void) {
   make_conf_build_fixture();
   put("src/include/bad.h", "/* \xff\xfe */\n");
   commit_src("bad header");
   expect_header_refused("header include/bad.h\n", "is not UTF-8");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC39 - a header that is missing, or is a directory, is refused before
 * the build
 * ---------------------------------------------------------------------- */
static void test_spc39_a_missing_or_directory_header_is_refused(void) {
   make_conf_build_fixture();
   expect_header_refused("header include/nope.h\n", "is missing");
   expect_header_refused("header include\n", "is not a regular file");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC40 - a check.conf that is a symlink is refused, also to a regular
 * file
 * ---------------------------------------------------------------------- */
static void test_spc40_a_symlinked_conf_is_refused(void) {
   static char out[16384];
   char cmd[700];
   make_fixture();
   put("spec/real.conf", "# nothing set\n");
   snprintf(cmd, sizeof cmd, "ln -s real.conf '%s/spec/check.conf'", dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "check.conf is a symlink to a regular conf");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC41 - --check-current refuses a conf header that git does not track;
 * the dirty check never sees an ignored one
 * ---------------------------------------------------------------------- */
static void test_spc41_an_untracked_header_is_refused(void) {
   static char out[16384];
   char cmd[1400];
   make_conf_build_fixture();
   put("src/.gitignore", "extra/\n");
   commit_src("ignore extra");
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/src/extra'", dir);
   sh(cmd, NULL, 0);
   put("src/extra/codes.h", "/* no codes */\n");
   expect_header_refused("header extra/codes.h\n", "is not tracked");
   snprintf(cmd, sizeof cmd, "python3 %s '%s/spec' '%s/dump' --src '%s/src' 2>&1", CHECKER, dir, dir, dir);
   sh(cmd, out, sizeof out);
   TestBit.is_true(!has(out, "check.conf"), "without --check-current an untracked header is read");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC42 - --check-current refuses a check.conf inside --src that git does
 * not track
 * ---------------------------------------------------------------------- */
static void test_spc42_an_untracked_conf_inside_src_is_refused(void) {
   static char out[16384];
   char cmd[1400];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/src/spec' && cp -R '%s/spec' '%s/src/spec/anvilscript'", dir, dir, dir);
   sh(cmd, NULL, 0);
   put("src/.gitignore", "check.conf\n");
   commit_src("companion");
   put("src/spec/anvilscript/check.conf", "# nothing set\n");
   int rc = run_current_with("src/spec/anvilscript", "dump", out, sizeof out);
   expect_refusal(rc, out, "check.conf");
   snprintf(cmd, sizeof cmd, "git -C '%s/src' add -f spec/anvilscript/check.conf", dir);
   sh(cmd, NULL, 0);
   commit_src("track the conf");
   rc = run_current_with("src/spec/anvilscript", "dump", out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "a tracked check.conf is read");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC43 - an absolute tool or header path is refused, also when it points
 * inside --src
 * ---------------------------------------------------------------------- */
static void test_spc43_an_absolute_path_inside_src_is_refused(void) {
   static char out[16384];
   char conf[600];
   make_conf_build_fixture();
   snprintf(conf, sizeof conf, "tool %s/src/tools/fake-dump.sh\n", dir);
   put_conf(conf);
   int rc = run_current_building(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   TestBit.is_true(!build_ran(), "no build ran");
   snprintf(conf, sizeof conf, "header %s/src/include/anvil_error_codes.h\n", dir);
   put_conf(conf);
   rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC44 - a path with .. is refused, also when it stays inside --src
 * ---------------------------------------------------------------------- */
static void test_spc44_a_dotdot_path_inside_src_is_refused(void) {
   static char out[16384];
   make_conf_build_fixture();
   put("src/include/x.h", "/* no codes */\n");
   commit_src("x header");
   put_conf("tool a/../build/tools/anvil-dump\n");
   int rc = run_current_building(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   TestBit.is_true(!build_ran(), "no build ran");
   put_conf("header include/../include/x.h\n");
   rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC45 - a NUL byte in a path is refused
 * ---------------------------------------------------------------------- */
static void test_spc45_a_nul_byte_in_a_path_is_refused(void) {
   static char out[16384];
   char cmd[2600];
   make_fixture();
   snprintf(cmd, sizeof cmd, "printf 'tool build/tools/anvil\\000dump\\n' > '%s/spec/check.conf'", dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "the conf with a NUL byte is written");
   /* tr: a message that quotes the path would put the NUL into the output and cut the C string there */
   snprintf(cmd, sizeof cmd,
            "python3 %s --check-current '%s/spec' --src '%s/src' --dump '%s/dump' > '%s/out' 2>&1; rc=$?; "
            "tr -d '\\000' < '%s/out'; exit $rc",
            CHECKER, dir, dir, dir, dir, dir);
   int rc = sh(cmd, out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC46 - a check.conf that is a FIFO is refused, not read
 * ---------------------------------------------------------------------- */
static void test_spc46_a_fifo_conf_is_refused(void) {
   static char out[16384];
   char cmd[1400];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkfifo '%s/spec/check.conf'", dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "check.conf is a FIFO");
   /* timeout: a checker that opens the FIFO waits for a writer for ever (exit 124 here) */
   snprintf(cmd, sizeof cmd, "timeout 20 python3 %s --check-current '%s/spec' --src '%s/src' --dump '%s/dump' 2>&1", CHECKER, dir,
            dir, dir);
   int rc = sh(cmd, out, sizeof out);
   TestBit.is_true(rc != 124, "the checker does not wait on the FIFO");
   expect_refusal(rc, out, "check.conf");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC47 - a header path goes through no symlink: the dirty check and the
 * tracked check would see the link, not the file that is read
 * ---------------------------------------------------------------------- */
static void test_spc47_a_header_through_a_symlink_is_refused(void) {
   static char out[16384];
   char cmd[1400];
   make_conf_build_fixture();
   put("src/.gitignore", "hidden.h\n");
   put("src/include/hidden.h", "/* no codes */\n");
   put("src/include/anvil_extra.h", "/* no codes */\n");
   snprintf(cmd, sizeof cmd, "cd '%s/src' && ln -s hidden.h include/link.h && ln -s include inc", dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "a file symlink and a directory symlink are made");
   commit_src("symlinks");
   expect_header_refused("header include/link.h\n", "goes through a symlink");
   expect_header_refused("header inc/anvil_extra.h\n", "goes through a symlink");
   snprintf(cmd, sizeof cmd, "python3 %s '%s/spec' '%s/dump' --src '%s/src' 2>&1", CHECKER, dir, dir, dir);
   int rc = sh(cmd, out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   drop_fixture();
}

/* ---- the dirty check: the environment and where the spec dir really is (BR-2612-anvl-spec-001) --------------------------- */

/* a passing spec dir at <dir>/src/<rel> ("" is the --src root itself), committed */
static void make_companion(const char *rel) {
   char cmd[1400];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/src/%s' && cp -R '%s/spec/.' '%s/src/%s'", dir, rel, dir, dir, rel);
   sh(cmd, NULL, 0);
   commit_src("companion");
}

/* --check-current with --dump, an environment prefix, and --src and the spec dir relative to the fixture dir */
static int run_current_env(const char *env, const char *src_rel, const char *spec_rel, char *out, size_t cap) {
   char cmd[1800];
   snprintf(cmd, sizeof cmd, "%s python3 %s --check-current '%s/%s' --src '%s/%s' --dump '%s/dump' 2>&1", env, CHECKER, dir,
            spec_rel, dir, src_rel, dir);
   return sh(cmd, out, cap);
}

static void expect_dirty(int rc, const char *out, const char *path) {
   TestBit.is_true(rc == 2, "an uncommitted change exits 2");
   TestBit.is_true(has(out, "dirty --src"), "the message says the tree is dirty");
   TestBit.is_true(has(out, path), "the message names the dirty path");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
}

#define LITERAL_ENV "GIT_LITERAL_PATHSPECS=1"
#define PROBE_EDIT "status ok\n# edited, not committed\n"

/* ---------------------------------------------------------------------- *
 * SPC48 - GIT_LITERAL_PATHSPECS, which git hooks inherit, does not hide a
 * dirty probe in the spec dir
 * ---------------------------------------------------------------------- */
static void test_spc48_literal_pathspecs_env_hides_no_dirty_probe(void) {
   static char out[16384];
   make_companion("spec/anvilscript");
   int rc = run_current_env(LITERAL_ENV, "src", "src/spec/anvilscript", out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the committed spec dir is CURRENT OK");
   put("src/spec/anvilscript/probes/LEX/LEX-001.expect", PROBE_EDIT);
   rc = run_current_env(LITERAL_ENV, "src", "src/spec/anvilscript", out, sizeof out);
   expect_dirty(rc, out, "spec/anvilscript/probes/LEX/LEX-001.expect");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC49 - GIT_LITERAL_PATHSPECS does not make a tracked check.conf
 * "not tracked"
 * ---------------------------------------------------------------------- */
static void test_spc49_literal_pathspecs_env_keeps_a_tracked_conf(void) {
   static char out[16384];
   make_companion("spec/anvilscript");
   put("src/spec/anvilscript/check.conf", "# nothing set\n");
   commit_src("conf");
   int rc = run_current_env(LITERAL_ENV, "src", "src/spec/anvilscript", out, sizeof out);
   TestBit.is_true(rc == 0, "a tracked, clean check.conf exits 0");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(!has(out, "not tracked"), "the tracked check.conf is not called untracked");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC50 - --src given through a symlink still dirty-checks the spec dir
 * ---------------------------------------------------------------------- */
static void test_spc50_a_symlinked_src_still_checks_the_spec_dir(void) {
   static char out[16384];
   char cmd[700];
   make_companion("spec/anvilscript");
   snprintf(cmd, sizeof cmd, "ln -s src '%s/srclink'", dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "a symlink to the repo is made");
   int rc = run_current_env("", "srclink", "src/spec/anvilscript", out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the committed spec dir is CURRENT OK");
   put("src/spec/anvilscript/asl-note.md", "not committed\n");
   rc = run_current_env("", "srclink", "src/spec/anvilscript", out, sizeof out);
   expect_dirty(rc, out, "spec/anvilscript/asl-note.md");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC51 - a spec dir that is the --src root has the whole tree checked
 * ---------------------------------------------------------------------- */
static void test_spc51_a_spec_dir_at_the_src_root_checks_the_tree(void) {
   static char out[16384];
   char cmd[700];
   make_companion("");
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/src/other'", dir);
   sh(cmd, NULL, 0);
   put("src/other/y.txt", "committed\n");
   commit_src("other");
   int rc = run_current_env("", "src", "src", out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the committed tree is CURRENT OK");
   put("src/other/y.txt", "edited, not committed\n");
   rc = run_current_env("", "src", "src", out, sizeof out);
   expect_dirty(rc, out, "other/y.txt");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC52 - a spec dir named ..x lies inside --src
 * ---------------------------------------------------------------------- */
static void test_spc52_a_spec_dir_named_dot_dot_x_is_inside_src(void) {
   static char out[16384];
   make_companion("..x");
   int rc = run_current_env("", "src", "src/..x", out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the committed spec dir is CURRENT OK");
   put("src/..x/probes/LEX/LEX-001.expect", PROBE_EDIT);
   rc = run_current_env("", "src", "src/..x", out, sizeof out);
   expect_dirty(rc, out, "..x/probes/LEX/LEX-001.expect");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC53 - a tool path through a symlinked directory that leads out of
 * --src is refused
 * ---------------------------------------------------------------------- */
static void test_spc53_a_tool_through_a_symlink_out_of_src_is_refused(void) {
   static char out[16384];
   char cmd[1400];
   make_conf_build_fixture();
   snprintf(cmd, sizeof cmd, "mkdir '%s/outside' && cp '%s/dump' '%s/outside/t' && ln -s '%s/outside' '%s/src/ol'", dir, dir,
            dir, dir, dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "a directory symlink out of --src is made");
   commit_src("outward link");
   put_conf("tool ol/t\n");
   int rc = run_current_building(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   TestBit.is_true(!build_ran(), "no build ran");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC54 - a header whose name is a glob is looked up literally: a tracked
 * file it would match does not make it tracked
 * ---------------------------------------------------------------------- */
static void test_spc54_a_glob_header_name_is_looked_up_literally(void) {
   static char out[16384];
   char cmd[700];
   make_fixture();
   snprintf(cmd, sizeof cmd, "mkdir -p '%s/src/extra'", dir);
   sh(cmd, NULL, 0);
   put("src/.gitignore", "g\\*.h\n");
   put("src/extra/gg.h", "/* no codes */\n");
   commit_src("gg");
   put("src/extra/g*.h", "/* no codes */\n");
   put_conf("header extra/g*.h\n");
   int rc = run_current(out, sizeof out);
   expect_refusal(rc, out, "check.conf:1:");
   TestBit.is_true(has(out, "is not tracked"), "the message says the header is not tracked");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC55 - a core header that is not UTF-8 is a usage error
 * ---------------------------------------------------------------------- */
static void test_spc55_a_core_header_that_is_not_utf8_is_a_usage_error(void) {
   static char out[16384];
   make_fixture();
   put("src/include/anvil_error_codes.h", "/* \xff\xfe */\n");
   commit_src("bad core header");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 2, "a core header that is not UTF-8 exits 2");
   TestBit.is_true(has(out, "cannot read header"), "the message says the header cannot be read");
   TestBit.is_true(has(out, USAGE_LINE), "the usage line is printed");
   TestBit.is_true(!has(out, "Traceback"), "no traceback");
   TestBit.is_true(!has(out, "CURRENT OK"), "it never says CURRENT OK");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC56 - a spec dir that is a symlink inside --src is dirty-checked at
 * the link too: pointing it elsewhere is an uncommitted change
 * ---------------------------------------------------------------------- */
static void test_spc56_a_symlinked_spec_dir_is_dirty_checked(void) {
   static char out[16384];
   char cmd[2600];
   make_fixture();
   snprintf(cmd, sizeof cmd,
            "cp -R '%s/spec' '%s/outside1' && cp -R '%s/spec' '%s/outside2' && mkdir '%s/src/spec' && "
            "ln -s '%s/outside1' '%s/src/spec/anvilscript'",
            dir, dir, dir, dir, dir, dir, dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "the spec dir is a symlink to a directory outside --src");
   commit_src("linked spec dir");
   int rc = run_current_env("", "src", "src/spec/anvilscript", out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the committed link is CURRENT OK");
   snprintf(cmd, sizeof cmd, "ln -sfn '%s/outside2' '%s/src/spec/anvilscript'", dir, dir);
   TestBit.is_true(sh(cmd, NULL, 0) == 0, "the link is pointed elsewhere and not committed");
   rc = run_current_env("", "src", "src/spec/anvilscript", out, sizeof out);
   expect_dirty(rc, out, "spec/anvilscript");
   drop_fixture();
}

/* ---- #define error codes and coverage from dump lines (FR-2612-anvl-spec-005) ------------------------------------------- *
 * The AnvilScript companion's header writes its codes as #define, and its body errors are dump lines of status-ok probes.
 * ------------------------------------------------------------------------------------------------------------------------- */

/* the catalogue fixture's spec text with 4017, 4018 and the given rows; the scope covers 4000-4099 and 5100-5199 */
static void put_catalogue(const char *rows) {
   char text[2048];
   snprintf(text, sizeof text,
            "# Spec\n\nStatus: main commit abc1234.\n\n<!-- catalogue-scope: 4000-4099,5100-5199 -->\n\n## 3. Words\n\n"
            "A word. [LEX-001, DOC-001]\n\n## 12. Error codes\n\n| Code | Name | Condition |\n|---|---|---|\n"
            "| 4017 | ANVL_ERR_A | a |\n| 4018 | ANVL_ERR_B | b |\n%s",
            rows);
   put("spec/anvl-spec.md", text);
}

/* the catalogue fixture with the given rows and extra header, which check.conf names */
static void make_define_fixture(const char *core, const char *rows, const char *extra) {
   make_split_header_fixture(core, extra);
   put_catalogue(rows);
   put_conf("header src/extra.h\n");
}

#define CORE_A "ANVL_ERR_A = 4017,\n"
#define CORE_AB "ANVL_ERR_A = 4017,\nANVL_ERR_B = 4018,\n"

/* ---------------------------------------------------------------------- *
 * SPC57 - `#define ANVL_ERR_<NAME> <N>` in a conf header is read
 * ---------------------------------------------------------------------- */
static void test_spc57_a_plain_define_is_read(void) {
   static char out[16384];
   make_define_fixture(CORE_A,
                       "| 4019 | ANVL_ERR_C | untestable |\n| 4020 | ANVL_ERR_D | untestable |\n"
                       "| 4021 | ANVL_ERR_E | untestable |\n",
                       "#define ANVL_ERR_B 4018\n# define ANVL_ERR_C 4019 /* a comment */\n"
                       "  #\tdefine   ANVL_ERR_D\t4020 // another\n#define ANVL_ERR_E 4021 /* a comment\n   over two lines */\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0, "the codes of the #define lines pass the header comparison");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(!has(out, "is not in the header"), "no code is missing from the header");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC58 - `#define ANVL_ERR_<NAME> ((anvl_err_code)<N>)` is read
 * ---------------------------------------------------------------------- */
static void test_spc58_a_cast_define_is_read(void) {
   static char out[16384];
   make_define_fixture(CORE_A, "| 4019 | ANVL_ERR_C | untestable |\n| 4020 | ANVL_ERR_D | untestable |\n",
                       "#define ANVL_ERR_B ((anvl_err_code)4018)\n# define ANVL_ERR_C ( ( anvl_err_code ) 4019 ) // spaced\n"
                       "#define ANVL_ERR_D ((anvl_err_code)4020) /* a comment */\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0, "the codes of the cast #define lines pass the header comparison");
   TestBit.is_true(has(out, "CURRENT OK"), "the last line says CURRENT OK");
   TestBit.is_true(!has(out, "is not in the header"), "no code is missing from the header");
   drop_fixture();
}

/* a fake dump that reports status ok and the two body error records */
static void put_body_dump(const char *first, const char *second) {
   char text[1024];
   snprintf(text, sizeof text, "#!/bin/sh\necho 'anvil-dump format 1'\necho 'status ok'\necho '%s'\necho '%s'\n", first, second);
   put("dump", text);
}

#define BODY_A "body status=error code=4017 name=ANVL_ERR_A line=1 column=1"
#define BODY_B "body status=error code=4018 name=ANVL_ERR_B line=1 column=1"

/* ---------------------------------------------------------------------- *
 * SPC59 - a dump or dump-seq line `code=N name=NAME` of a status-ok probe
 * covers N
 * ---------------------------------------------------------------------- */
static void test_spc59_a_dump_line_covers_a_code(void) {
   static char out[16384];
   make_catalogue_fixture();
   put_body_dump(BODY_A, BODY_B);
   probe("LEX-001", "status ok\ndump-seq " BODY_A "\n");
   put("spec/probes/DOC/DOC-001.expect", "status ok\ndump " BODY_B "\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(!has(out, "ERROR no probe expects code"), "both codes are covered by the dump lines");
   TestBit.is_true(has(out, "covered 2 "), "the summary counts both as covered");
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the run is CURRENT OK");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC60 - a dump line that pins a code under another name fails the run
 * and covers nothing
 * ---------------------------------------------------------------------- */
#define BODY_WRONG "body status=error code=4018 name=ANVL_ERR_WRONG line=1 column=1"

static void test_spc60_a_dump_line_with_the_wrong_name_fails(void) {
   static char out[16384];
   make_catalogue_fixture();
   put_body_dump(BODY_A, BODY_WRONG);
   probe("LEX-001", "status ok\ndump " BODY_A "\n");
   put("spec/probes/DOC/DOC-001.expect", "status ok\ndump " BODY_WRONG "\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "a wrongly named pin exits 1");
   TestBit.is_true(has(out, "ERROR probe DOC-001 pins code 4018 as ANVL_ERR_WRONG, the catalogue says ANVL_ERR_B"),
                   "the report names the probe, the code and both names");
   TestBit.is_true(has(out, "ERROR no probe expects code 4018"), "the wrong name covers nothing");
   TestBit.is_true(has(out, "CURRENT FAIL"), "the last line says CURRENT FAIL");
   /* the same pin fails the run when another probe does cover the code */
   probe("LEX-001", "status ok\ndump " BODY_A "\ndump code=4018 name=ANVL_ERR_B\n");
   put_body_dump(BODY_A " code=4018 name=ANVL_ERR_B", BODY_WRONG);
   rc = run_current(out, sizeof out);
   TestBit.is_true(!has(out, "ERROR no probe expects code"), "the other probe covers the code");
   TestBit.is_true(rc == 1 && has(out, "CURRENT FAIL"), "the wrong pin still fails the run");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC61 - one header that names a number one way in an enum line and
 * another in a #define line fails
 * ---------------------------------------------------------------------- */
static void test_spc61_the_two_forms_disagreeing_fails(void) {
   static char out[16384];
   make_split_header_fixture(CORE_AB "ANVL_ERR_P = 5121,\n#define ANVL_ERR_Q 5121\n", "/* unused */\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "two names for one number in one header exit 1");
   TestBit.is_true(has(out, "ERROR code 5121 is defined twice: ANVL_ERR_P (include/anvil_error_codes.h), "
                            "ANVL_ERR_Q (include/anvil_error_codes.h)"),
                   "the report names both names and the header");
   TestBit.is_true(has(out, "CURRENT FAIL"), "the last line says CURRENT FAIL");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC62 - a #define whose value is no plain decimal number or the one
 * cast is ignored, not guessed at
 * ---------------------------------------------------------------------- */
static void expect_not_read(const char *out, const char *row) {
   char line[160];
   snprintf(line, sizeof line, "ERROR catalogue code %s is not in the header", row);
   TestBit.is_true(has(out, line), line);
}

static void test_spc62_other_define_values_are_ignored(void) {
   static char out[16384];
   make_define_fixture(CORE_AB,
                       "| 4019 | ANVL_ERR_C | untestable |\n| 4020 | ANVL_ERR_D | untestable |\n"
                       "| 4021 | ANVL_ERR_E | untestable |\n| 4022 | ANVL_ERR_F | untestable |\n"
                       "| 4023 | ANVL_ERR_G | untestable |\n| 5121 | ANVL_ERR_H | untestable |\n"
                       "| 4024 | ANVL_ERR_I | untestable |\n| 4025 | ANVL_ERR_J | untestable |\n"
                       "| 10 | ANVL_ERR_K | untestable |\n",
                       "#define ANVL_ERR_C 4019 + 0\n#define OTHER_CODE 4020\n#define ANVL_ERR_D OTHER_CODE\n"
                       "#define ANVL_ERR_E 0xFB5\n#define ANVL_ERR_F ((int)4022)\n"
                       "#define ANVL_ERR_G ((anvl_err_code)4023) + 1\n#define ANVL_ERR_H (5100 + 21)\n"
                       "// #define ANVL_ERR_I 4024\nint a; #define ANVL_ERR_J 4025\n#define ANVL_ERR_K 010\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "the catalogue codes are missing, so the run exits 1");
   expect_not_read(out, "4019 (ANVL_ERR_C)");
   expect_not_read(out, "4020 (ANVL_ERR_D)");
   expect_not_read(out, "4021 (ANVL_ERR_E)");
   expect_not_read(out, "4022 (ANVL_ERR_F)");
   expect_not_read(out, "4023 (ANVL_ERR_G)");
   expect_not_read(out, "5121 (ANVL_ERR_H)");
   expect_not_read(out, "4024 (ANVL_ERR_I)"); /* a #define after // */
   expect_not_read(out, "4025 (ANVL_ERR_J)"); /* a #define that does not start its line */
   expect_not_read(out, "10 (ANVL_ERR_K)");   /* a leading zero is octal to C */
   TestBit.is_true(has(out, "header-only 0"), "no number is made up from an ignored line");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC63 - only the ANVL_ERR_ prefix is read: ANVIL_ASL_ERR_* never is
 * ---------------------------------------------------------------------- */
#define ASL_OWN "#define ANVIL_ASL_ERR_CORE_TOO_OLD ((anvl_err_code)5150)\n#define ANVIL_ASL_ERR_CORE_TOO_NEW 5151\n"

static void test_spc63_another_prefix_is_never_read(void) {
   static char out[16384];
   make_define_fixture(CORE_AB, "| 5150 | ANVIL_ASL_ERR_CORE_TOO_OLD | untestable |\n", ASL_OWN);
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "a catalogue row for it exits 1");
   expect_not_read(out, "5150 (ANVIL_ASL_ERR_CORE_TOO_OLD)");
   put_catalogue("");
   rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "without the row the run is CURRENT OK");
   TestBit.is_true(has(out, "header-only 0"), "5150 and 5151, in scope, are not header codes");
   TestBit.is_true(!has(out, "header codes missing"), "no header code is listed as missing");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC64 - a pin is whole tokens of a dump or dump-seq line; nodump lines
 * pin nothing
 * ---------------------------------------------------------------------- */
static void test_spc64_a_pin_is_whole_tokens_and_never_nodump(void) {
   static char out[16384];
   make_split_header_fixture(CORE_AB "ANVL_ERR_X = 5121,\n", "/* unused */\n");
   put_catalogue("| 5121 | ANVL_ERR_X | x |\n");
   probe("LEX-001", "status error\ncode 4017\ndump code=512 name=ANVL_ERR_X\ndump xcode=5121 name=ANVL_ERR_X\n"
                    "nodump code=5121 name=ANVL_ERR_X\n");
   int rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 1, "the run exits 1");
   TestBit.is_true(has(out, "ERROR no probe expects code 5121 (ANVL_ERR_X)"),
                   "code=512, xcode=5121 and a nodump line do not cover 5121");
   drop_fixture();

   make_split_header_fixture(CORE_AB "ANVL_ERR_Y = 512,\n", "/* unused */\n");
   put_catalogue("| 512 | ANVL_ERR_Y | y |\n");
   probe("LEX-001", "status error\ncode 4017\ndump code=5121 name=ANVL_ERR_Y\n");
   rc = run_current(out, sizeof out);
   TestBit.is_true(has(out, "ERROR no probe expects code 512 (ANVL_ERR_Y)"), "code=5121 does not cover 512");
   drop_fixture();
}

/* ---------------------------------------------------------------------- *
 * SPC65 - one number with two names in two lines of one form fails; the
 * same name again does not
 * ---------------------------------------------------------------------- */
static void expect_twice(int rc, const char *out, const char *names) {
   TestBit.is_true(rc == 1, "two names for one number exit 1");
   TestBit.is_true(has(out, "ERROR code 5121 is defined twice: "), "the report says 5121 is defined twice");
   TestBit.is_true(has(out, names), "the report names both names and the header");
   TestBit.is_true(has(out, "CURRENT FAIL"), "the last line says CURRENT FAIL");
}

#define IN_CORE " (include/anvil_error_codes.h)"

static void test_spc65_one_number_two_names_in_one_form_fails(void) {
   static char out[16384];
   make_split_header_fixture(CORE_AB "#define ANVL_ERR_P 5121\n#define ANVL_ERR_Q 5121\n", "/* unused */\n");
   int rc = run_current(out, sizeof out);
   expect_twice(rc, out, "ANVL_ERR_P" IN_CORE ", ANVL_ERR_Q" IN_CORE);
   put("src/include/anvil_error_codes.h", CORE_AB "ANVL_ERR_R = 5121,\nANVL_ERR_S = 5121,\n");
   commit_src("two enum lines");
   rc = run_current(out, sizeof out);
   expect_twice(rc, out, "ANVL_ERR_R" IN_CORE ", ANVL_ERR_S" IN_CORE);
   put("src/include/anvil_error_codes.h",
       CORE_AB "#define ANVL_ERR_P 5121\n#define ANVL_ERR_P 5121\nANVL_ERR_Q = 5122,\nANVL_ERR_Q = 5122,\n");
   commit_src("the same names again");
   rc = run_current(out, sizeof out);
   TestBit.is_true(rc == 0 && has(out, "CURRENT OK"), "the same name for a number again is CURRENT OK");
   TestBit.is_true(!has(out, "defined twice"), "nothing is called defined twice");
   drop_fixture();
}

int main(void) {
   TestBit.run_ex("SPC01_a_failing_probe_fails", NULL, test_spc01_a_failing_probe_fails, th);
   TestBit.run_ex("SPC02_a_dirty_src_is_refused", NULL, test_spc02_a_dirty_src_is_refused, th);
   TestBit.run_ex("SPC03_an_uncited_probe_fails", NULL, test_spc03_an_uncited_probe_fails, th);
   TestBit.run_ex("SPC04_a_passing_tree_is_current_ok", NULL, test_spc04_a_passing_tree_is_current_ok, th);
   TestBit.run_ex("SPC05_a_failing_probe_names_its_citing_section", NULL, test_spc05_a_failing_probe_names_its_citing_section, th);
   TestBit.run_ex("SPC06_without_dump_it_builds_from_head_and_cleans_up", NULL, test_spc06_without_dump_it_builds_from_head_and_cleans_up, th);
   TestBit.run_ex("SPC07_area_never_prints_current_ok", NULL, test_spc07_area_never_prints_current_ok, th);
   TestBit.run_ex("SPC08_a_failed_build_fails_and_cleans_up", NULL, test_spc08_a_failed_build_fails_and_cleans_up, th);
   TestBit.run_ex("SPC09_area_run_with_a_catalogue_is_partial", NULL, test_spc09_area_run_with_a_catalogue_is_partial, th);
   TestBit.run_ex("SPC10_sigterm_during_the_build_cleans_up", NULL, test_spc10_sigterm_during_the_build_cleans_up, th);
   TestBit.run_ex("SPC11_the_build_passes_no_with_asl", NULL, test_spc11_the_build_passes_no_with_asl, th);
   TestBit.run_ex("SPC12_any_one_spec_file_is_checked", NULL, test_spc12_any_one_spec_file_is_checked, th);
   TestBit.run_ex("SPC13_two_spec_files_are_refused", NULL, test_spc13_two_spec_files_are_refused, th);
   TestBit.run_ex("SPC14_no_spec_file_is_a_usage_error", NULL, test_spc14_no_spec_file_is_a_usage_error, th);
   TestBit.run_ex("SPC15_a_missing_spec_dir_is_a_usage_error", NULL, test_spc15_a_missing_spec_dir_is_a_usage_error, th);
   TestBit.run_ex("SPC16_a_non_executable_dump_is_a_usage_error", NULL, test_spc16_a_non_executable_dump_is_a_usage_error, th);
   TestBit.run_ex("SPC17_a_directory_is_not_a_spec_file", NULL, test_spc17_a_directory_is_not_a_spec_file, th);
   TestBit.run_ex("SPC18_a_dirty_spec_dir_outside_spec_language_is_refused", NULL,
                  test_spc18_a_dirty_spec_dir_outside_spec_language_is_refused, th);
   TestBit.run_ex("SPC19_no_conf_builds_anvil_dump_as_before", NULL, test_spc19_no_conf_builds_anvil_dump_as_before, th);
   TestBit.run_ex("SPC20_no_conf_reads_only_the_core_header", NULL, test_spc20_no_conf_reads_only_the_core_header, th);
   TestBit.run_ex("SPC21_conf_target_and_tool_are_used", NULL, test_spc21_conf_target_and_tool_are_used, th);
   TestBit.run_ex("SPC22_conf_target_carries_make_variables", NULL, test_spc22_conf_target_carries_make_variables, th);
   TestBit.run_ex("SPC23_conf_headers_are_read_in_addition", NULL, test_spc23_conf_headers_are_read_in_addition, th);
   TestBit.run_ex("SPC24_a_code_defined_twice_fails", NULL, test_spc24_a_code_defined_twice_fails, th);
   TestBit.run_ex("SPC25_an_unknown_key_is_refused", NULL, test_spc25_an_unknown_key_is_refused, th);
   TestBit.run_ex("SPC26_a_key_without_a_value_is_refused", NULL, test_spc26_a_key_without_a_value_is_refused, th);
   TestBit.run_ex("SPC27_target_twice_is_refused", NULL, test_spc27_target_twice_is_refused, th);
   TestBit.run_ex("SPC28_tool_twice_is_refused", NULL, test_spc28_tool_twice_is_refused, th);
   TestBit.run_ex("SPC29_a_tool_path_leaving_src_is_refused", NULL, test_spc29_a_tool_path_leaving_src_is_refused, th);
   TestBit.run_ex("SPC30_a_header_path_leaving_src_is_refused", NULL, test_spc30_a_header_path_leaving_src_is_refused, th);
   TestBit.run_ex("SPC31_a_target_word_make_would_expand_is_refused", NULL,
                  test_spc31_a_target_word_make_would_expand_is_refused, th);
   TestBit.run_ex("SPC32_an_option_or_no_target_name_is_refused", NULL, test_spc32_an_option_or_no_target_name_is_refused, th);
   TestBit.run_ex("SPC33_an_unreadable_conf_is_refused", NULL, test_spc33_an_unreadable_conf_is_refused, th);
   TestBit.run_ex("SPC34_a_tool_that_is_no_regular_file_is_refused", NULL,
                  test_spc34_a_tool_that_is_no_regular_file_is_refused, th);
   TestBit.run_ex("SPC35_a_dirty_conf_header_is_refused", NULL, test_spc35_a_dirty_conf_header_is_refused, th);
   TestBit.run_ex("SPC36_only_feature_switches_reach_make", NULL, test_spc36_only_feature_switches_reach_make, th);
   TestBit.run_ex("SPC37_a_pathspec_like_name_hides_nothing", NULL, test_spc37_a_pathspec_like_name_hides_nothing, th);
   TestBit.run_ex("SPC38_a_header_that_is_not_utf8_is_refused", NULL, test_spc38_a_header_that_is_not_utf8_is_refused, th);
   TestBit.run_ex("SPC39_a_missing_or_directory_header_is_refused", NULL,
                  test_spc39_a_missing_or_directory_header_is_refused, th);
   TestBit.run_ex("SPC40_a_symlinked_conf_is_refused", NULL, test_spc40_a_symlinked_conf_is_refused, th);
   TestBit.run_ex("SPC41_an_untracked_header_is_refused", NULL, test_spc41_an_untracked_header_is_refused, th);
   TestBit.run_ex("SPC42_an_untracked_conf_inside_src_is_refused", NULL, test_spc42_an_untracked_conf_inside_src_is_refused, th);
   TestBit.run_ex("SPC43_an_absolute_path_inside_src_is_refused", NULL, test_spc43_an_absolute_path_inside_src_is_refused, th);
   TestBit.run_ex("SPC44_a_dotdot_path_inside_src_is_refused", NULL, test_spc44_a_dotdot_path_inside_src_is_refused, th);
   TestBit.run_ex("SPC45_a_nul_byte_in_a_path_is_refused", NULL, test_spc45_a_nul_byte_in_a_path_is_refused, th);
   TestBit.run_ex("SPC46_a_fifo_conf_is_refused", NULL, test_spc46_a_fifo_conf_is_refused, th);
   TestBit.run_ex("SPC47_a_header_through_a_symlink_is_refused", NULL,
                  test_spc47_a_header_through_a_symlink_is_refused, th);
   TestBit.run_ex("SPC48_literal_pathspecs_env_hides_no_dirty_probe", NULL,
                  test_spc48_literal_pathspecs_env_hides_no_dirty_probe, th);
   TestBit.run_ex("SPC49_literal_pathspecs_env_keeps_a_tracked_conf", NULL,
                  test_spc49_literal_pathspecs_env_keeps_a_tracked_conf, th);
   TestBit.run_ex("SPC50_a_symlinked_src_still_checks_the_spec_dir", NULL,
                  test_spc50_a_symlinked_src_still_checks_the_spec_dir, th);
   TestBit.run_ex("SPC51_a_spec_dir_at_the_src_root_checks_the_tree", NULL,
                  test_spc51_a_spec_dir_at_the_src_root_checks_the_tree, th);
   TestBit.run_ex("SPC52_a_spec_dir_named_dot_dot_x_is_inside_src", NULL,
                  test_spc52_a_spec_dir_named_dot_dot_x_is_inside_src, th);
   TestBit.run_ex("SPC53_a_tool_through_a_symlink_out_of_src_is_refused", NULL,
                  test_spc53_a_tool_through_a_symlink_out_of_src_is_refused, th);
   TestBit.run_ex("SPC54_a_glob_header_name_is_looked_up_literally", NULL,
                  test_spc54_a_glob_header_name_is_looked_up_literally, th);
   TestBit.run_ex("SPC55_a_core_header_that_is_not_utf8_is_a_usage_error", NULL,
                  test_spc55_a_core_header_that_is_not_utf8_is_a_usage_error, th);
   TestBit.run_ex("SPC56_a_symlinked_spec_dir_is_dirty_checked", NULL, test_spc56_a_symlinked_spec_dir_is_dirty_checked, th);
   TestBit.run_ex("SPC57_a_plain_define_is_read", NULL, test_spc57_a_plain_define_is_read, th);
   TestBit.run_ex("SPC58_a_cast_define_is_read", NULL, test_spc58_a_cast_define_is_read, th);
   TestBit.run_ex("SPC59_a_dump_line_covers_a_code", NULL, test_spc59_a_dump_line_covers_a_code, th);
   TestBit.run_ex("SPC60_a_dump_line_with_the_wrong_name_fails", NULL, test_spc60_a_dump_line_with_the_wrong_name_fails, th);
   TestBit.run_ex("SPC61_the_two_forms_disagreeing_fails", NULL, test_spc61_the_two_forms_disagreeing_fails, th);
   TestBit.run_ex("SPC62_other_define_values_are_ignored", NULL, test_spc62_other_define_values_are_ignored, th);
   TestBit.run_ex("SPC63_another_prefix_is_never_read", NULL, test_spc63_another_prefix_is_never_read, th);
   TestBit.run_ex("SPC64_a_pin_is_whole_tokens_and_never_nodump", NULL, test_spc64_a_pin_is_whole_tokens_and_never_nodump, th);
   TestBit.run_ex("SPC65_one_number_two_names_in_one_form_fails", NULL,
                  test_spc65_one_number_two_names_in_one_form_fails, th);
   return TestBit.report();
}
