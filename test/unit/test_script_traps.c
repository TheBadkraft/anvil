/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_script_traps.c - BR-2612-anvl-tooling-019: an INT or TERM stops   *
 * a gate script in scripts/. It removes its temp dir, exits 130 or 143   *
 * and does not go on to the next input.                                  *
 * ---------------------------------------------------------------------- *
 * The tool each script runs (anvil-dump, anvil-walk, valgrind, python3   *
 * or sh) is a stub, so no build runs. The stub logs each call and sleeps *
 * in the first one; the signal is sent while it sleeps.                  *
 *                                                                        *
 * The FRESH cases (BR-2612-anvl-tooling-021) do build: they run the gate *
 * scripts and suites in a fresh clone and worktree of the tree.          *
 * ********************************************************************** */

#define _XOPEN_SOURCE 700 // realpath

#include "testbit.h"
// ----------------
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void th(void) {}

#define SCRIPTS "../../scripts/"

typedef struct {
   const char *script;
   const char *stub;    // name of the stub put on PATH; NULL: the stub's path is the tool argument
   const char *args[4]; // used when stub is not NULL
   const char *mode;    // used when stub is NULL: an argument before the tool path, or NULL
} gate;

typedef struct {
   bool started;  // the stub was reached, so the signal was sent mid-run
   bool in_time;  // the script ended within the deadline after the signal
   bool exited;   // it ended by exit, not by a signal
   int status;    // its exit status
   int calls;     // stub calls; more than 1 means it went on to the next input
   bool clean;    // TMPDIR is empty
   bool quiet;    // no verdict or input line in the output
   bool gone;     // nothing is left in the script's process group
} outcome;

static void pause_ms(int ms) {
   struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
   nanosleep(&ts, NULL);
}

static bool put_stub(const char *path) {
   FILE *f = fopen(path, "wb");
   if (!f) {
      return false;
   }
   fputs("#!/bin/sh\n"
         "echo call >> \"$STUB_DIR/calls\"\n"
         "if [ ! -e \"$STUB_DIR/started\" ]; then : > \"$STUB_DIR/started\"; exec sleep 0.5; fi\n",
         f);
   fclose(f);
   return chmod(path, 0700) == 0;
}

static int entries(const char *path) {
   DIR *d = opendir(path);
   if (!d) {
      return -1;
   }
   int n = 0;
   struct dirent *e;
   while ((e = readdir(d)) != NULL) {
      if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) {
         n++;
      }
   }
   closedir(d);
   return n;
}

static int lines(const char *path) {
   FILE *f = fopen(path, "rb");
   if (!f) {
      return 0;
   }
   int n = 0, c;
   while ((c = fgetc(f)) != EOF) {
      n += c == '\n';
   }
   fclose(f);
   return n;
}

static bool is_quiet(const char *path) {
   static char out[65536];
   FILE *f = fopen(path, "rb");
   if (!f) {
      return false;
   }
   size_t n = fread(out, 1, sizeof out - 1, f);
   out[n] = '\0';
   fclose(f);
   static const char *noise[] = {"FAIL", " OK", "VALGRIND", "DIFF", "cannot"};
   for (size_t i = 0; i < sizeof noise / sizeof noise[0]; i++) {
      if (strstr(out, noise[i])) {
         return false;
      }
   }
   return true;
}

static void exec_gate(const gate *g, const char *dir) {
   char script[256], tool[512], path[4096], tmp[512], out[512];
   snprintf(script, sizeof script, SCRIPTS "%s", g->script);
   snprintf(tool, sizeof tool, "%s/bin/%s", dir, g->stub ? g->stub : "tool");
   snprintf(path, sizeof path, "%s/bin:%s", dir, getenv("PATH") ? getenv("PATH") : "/usr/bin:/bin");
   snprintf(tmp, sizeof tmp, "%s/t", dir);
   snprintf(out, sizeof out, "%s/out", dir);
   setenv("PATH", path, 1);
   setenv("TMPDIR", tmp, 1);
   setenv("STUB_DIR", dir, 1);
   // a runner started in the background has INT ignored, and sh cannot trap an ignored signal
   signal(SIGINT, SIG_DFL);
   signal(SIGTERM, SIG_DFL);
   sigset_t none;
   sigemptyset(&none);
   sigprocmask(SIG_SETMASK, &none, NULL);
   int fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0600);
   if (fd < 0) {
      _exit(125);
   }
   dup2(fd, 1);
   dup2(fd, 2);
   close(fd);
   char *argv[8] = {"sh", script};
   int n = 2;
   if (g->stub) {
      for (int i = 0; i < 4 && g->args[i]; i++) {
         argv[n++] = (char *)g->args[i];
      }
   } else {
      if (g->mode) {
         argv[n++] = (char *)g->mode;
      }
      argv[n++] = tool;
   }
   argv[n] = NULL;
   execv("/bin/sh", argv);
   _exit(126);
}

// Runs one gate, signals it while the first stub call sleeps (the whole process group, or the shell alone).
static outcome run_gate(const gate *g, int sig, bool to_group) {
   outcome r = {0};
   char dir[256], path[512], cmd[600];
   const char *base = getenv("TMPDIR");
   snprintf(dir, sizeof dir, "%s/anvl_script_traps_XXXXXX", base && *base ? base : "/tmp");
   if (!mkdtemp(dir)) {
      return r;
   }
   snprintf(path, sizeof path, "%s/bin", dir);
   mkdir(path, 0700);
   snprintf(path, sizeof path, "%s/t", dir);
   mkdir(path, 0700);
   snprintf(path, sizeof path, "%s/bin/%s", dir, g->stub ? g->stub : "tool");
   bool stubbed = put_stub(path);
   pid_t pid = stubbed ? fork() : -1;
   if (pid == 0) {
      setpgid(0, 0);
      exec_gate(g, dir);
   }
   if (pid > 1) {
      setpgid(pid, pid);
      int st = 0;
      pid_t done = 0;
      snprintf(path, sizeof path, "%s/started", dir);
      for (int i = 0; i < 2000 && done == 0; i++) {
         if (access(path, F_OK) == 0) {
            r.started = true;
            break;
         }
         pause_ms(10);
         done = waitpid(pid, &st, WNOHANG);
      }
      if (r.started) {
         kill(to_group ? -pid : pid, sig);
         for (int i = 0; i < 1000 && done == 0; i++) {
            done = waitpid(pid, &st, WNOHANG);
            if (done == 0) {
               pause_ms(10);
            }
         }
      }
      r.in_time = done == pid;
      if (done == 0) {
         kill(-pid, SIGKILL);
         waitpid(pid, &st, 0);
      }
      r.exited = WIFEXITED(st);
      r.status = r.exited ? WEXITSTATUS(st) : -1;
      for (int i = 0; i < 100 && !r.gone; i++) {
         r.gone = kill(-pid, 0) == -1 && errno == ESRCH;
         if (!r.gone) {
            pause_ms(10);
         }
      }
      if (!r.gone) {
         kill(-pid, SIGKILL);
      }
   }
   snprintf(path, sizeof path, "%s/calls", dir);
   r.calls = lines(path);
   snprintf(path, sizeof path, "%s/t", dir);
   r.clean = entries(path) == 0;
   snprintf(path, sizeof path, "%s/out", dir);
   r.quiet = is_quiet(path);
   if (strstr(dir, "/anvl_script_traps_") != NULL && strchr(dir, '\'') == NULL) {
      snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
      if (system(cmd) != 0) {
         fprintf(stderr, "test_script_traps: could not remove %s\n", dir);
      }
   }
   return r;
}

static void check(const gate *g) {
   static const struct {
      int sig;
      bool to_group;
      int status;
      const char *how;
   } runs[] = {
      {SIGTERM, false, 143, "TERM to the shell"},
      {SIGTERM, true, 143, "TERM to the group"},
      {SIGINT, false, 130, "INT to the shell"},
      {SIGINT, true, 130, "INT to the group"},
   };
   for (size_t i = 0; i < sizeof runs / sizeof runs[0]; i++) {
      outcome r = run_gate(g, runs[i].sig, runs[i].to_group);
      static char msg[256];
      bool ok = r.started && r.in_time && r.exited && r.status == runs[i].status && r.calls == 1 && r.clean && r.quiet && r.gone;
      snprintf(msg, sizeof msg, "%s, %s: started=%d in_time=%d exited=%d status=%d(want %d) calls=%d clean=%d quiet=%d gone=%d", g->script,
               runs[i].how, r.started, r.in_time, r.exited, r.status, runs[i].status, r.calls, r.clean, r.quiet, r.gone);
      TestBit.is_true(ok, msg);
   }
}

#define GATE(name, ...)                  \
   static void name(void) {              \
      static const gate g = {__VA_ARGS__}; \
      check(&g);                         \
   }

GATE(test_sig01, "check-dump-valgrind.sh", "valgrind", {"/bin/true", "a.anvl", "b.anvl", "c.anvl"}, NULL)
GATE(test_sig02, "check-conformance.sh", NULL, {0}, "check")
GATE(test_sig03, "check-walk-corpus.sh", NULL, {0}, NULL)
GATE(test_sig04, "check-writer-script.sh", NULL, {0}, NULL)
GATE(test_sig05, "check-writer-roundtrip.sh", NULL, {0}, NULL)
GATE(test_sig06, "check-writer-gen.sh", "python3", {"/bin/true"}, NULL)
GATE(test_sig07, "check-builder-script.sh", NULL, {0}, NULL)
GATE(test_sig08, "check-builder-roundtrip.sh", NULL, {0}, NULL)
GATE(test_sig09, "check-builder-gen.sh", "python3", {0}, NULL)
GATE(test_sig10, "check-schema-script.sh", NULL, {0}, NULL)
GATE(test_sig11, "check-schema-gen.sh", "python3", {0}, NULL)
GATE(test_sig12, "check-drift-tables.sh", "sh", {0}, NULL)

/* ---------------------------------------------------------------------- *
 * BR-2612-anvl-tooling-021: a fresh clone or worktree builds and tests.  *
 * The tree under test is copied (tracked and new files) into a scratch   *
 * directory, committed there, then cloned or added as a worktree. The    *
 * only input is where testbit is: TESTBIT in the environment or on the   *
 * make command line, or a checkout beside the main checkout.             *
 *   <tmp>/src           the committed copy                               *
 *   <tmp>/lone/anvil    a clone with no testbit beside it                *
 *   <tmp>/sib/anvil     a clone with <tmp>/sib/testbit beside it         *
 *   <tmp>/sib/anvil.worktrees/wt   a worktree of it                      *
 * ---------------------------------------------------------------------- */

// no ambient make or git settings: the outer make's TESTBIT must not leak into the runs under test
#define CLEAN_ENV "unset MAKEFLAGS MFLAGS MAKEOVERRIDES MAKELEVEL GNUMAKEFLAGS TESTBIT GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE; "
#define GIT "git -c user.name=t -c user.email=t@t -c core.hooksPath=/dev/null -c commit.gpgsign=false "

static char fresh_tmp[256];
static char testbit_dir[PATH_MAX];
static int fresh_state; // 0: not set up yet, 1: ready, -1: failed

static void fresh_remove(void) {
   char cmd[1200];
   if (strstr(fresh_tmp, "/anvl_fresh_") != NULL && strchr(fresh_tmp, '\'') == NULL) {
      snprintf(cmd, sizeof cmd, "rm -rf '%s'", fresh_tmp);
      if (system(cmd) != 0) {
         fprintf(stderr, "test_script_traps: could not remove %s\n", fresh_tmp);
      }
   }
}

/* The testbit this run was built with: TESTBIT, which make exports when it is given on its command line or in the
 * environment; else the sibling of the main checkout. */
static bool find_testbit(void) {
   const char *env = getenv("TESTBIT");
   char path[PATH_MAX + 64];
   if (env && *env) {
      return realpath(env, testbit_dir) != NULL;
   }
   FILE *p = popen("git rev-parse --git-common-dir 2>/dev/null", "r");
   char common[PATH_MAX] = "";
   if (p) {
      if (fgets(common, sizeof common, p) == NULL) {
         common[0] = '\0';
      }
      pclose(p);
   }
   common[strcspn(common, "\n")] = '\0';
   snprintf(path, sizeof path, "%s/../../testbit", common);
   if (common[0] && realpath(path, testbit_dir) != NULL) {
      return true;
   }
   return realpath("../../../testbit", testbit_dir) != NULL;
}

static int sh(const char *cmd) {
   static char full[32768];
   snprintf(full, sizeof full, CLEAN_ENV "%s", cmd);
   int st = system(full);
   return st == -1 || !WIFEXITED(st) ? -1 : WEXITSTATUS(st);
}

static bool fresh_setup(void) {
   if (fresh_state != 0) {
      return fresh_state > 0;
   }
   fresh_state = -1;
   const char *base = getenv("TMPDIR");
   snprintf(fresh_tmp, sizeof fresh_tmp, "%s/anvl_fresh_XXXXXX", base && *base ? base : "/tmp");
   if (!find_testbit() || strchr(testbit_dir, '\'') || strchr(fresh_tmp, '\'') || !mkdtemp(fresh_tmp)) {
      return false;
   }
   atexit(fresh_remove);
   static char cmd[16384];
   snprintf(cmd, sizeof cmd,
            "set -e; exec >'%1$s/setup.log' 2>&1; root=$(cd ../.. && pwd); mkdir '%1$s/src' '%1$s/lone' '%1$s/sib'; "
            "cd \"$root\"; git ls-files -z -co --exclude-standard > '%1$s/files'; "
            "tar --null -T '%1$s/files' -cf - | tar -C '%1$s/src' -xf -; "
            "cd '%1$s/src'; git init -q; git add -A -f; " GIT "commit -q -m fresh; "
            "git clone -q '%1$s/src' '%1$s/lone/anvil'; git clone -q '%1$s/src' '%1$s/sib/anvil'; "
            "ln -s '%2$s' '%1$s/sib/testbit'; "
            "git -C '%1$s/sib/anvil' worktree add -q --detach '%1$s/sib/anvil.worktrees/wt'",
            fresh_tmp, testbit_dir);
   if (sh(cmd) != 0) {
      return false;
   }
   fresh_state = 1;
   return true;
}

/* The lines of the log that say what went wrong, each behind "| " so the runner never reads them as its own. */
static const char *why(const char *log) {
   static char out[900];
   char line[512];
   size_t used = 0;
   out[0] = '\0';
   FILE *f = fopen(log, "r");
   while (f && fgets(line, sizeof line, f)) {
      if ((strstr(line, "rror") || strstr(line, "FAIL") || strstr(line, "No rule") || strstr(line, "TESTBIT")) && used + 200 < sizeof out) {
         line[strcspn(line, "\n")] = '\0';
         used += (size_t)snprintf(out + used, sizeof out - used, " | %.180s", line);
      }
   }
   if (f) {
      fclose(f);
   }
   return out;
}

/* Runs `make <args>` in <tmp>/<tree>, with env before the command, from a tree with no build output. */
static int fresh_make(const char *tree, const char *env, const char *args, char *log, size_t log_size) {
   static char cmd[8192];
   snprintf(log, log_size, "%s/make.log", fresh_tmp);
   snprintf(cmd, sizeof cmd, "cd '%s/%s' && git clean -q -f -d -X && %s make %s >'%s' 2>&1", fresh_tmp, tree, env, args, log);
   return sh(cmd);
}

static void fresh_passes(const char *tree, bool env_testbit, const char *args) {
   static char env[PATH_MAX + 32], log[1200], msg[1200];
   if (!fresh_setup()) {
      TestBit.fail("could not set up the fresh trees (see setup.log)");
      return;
   }
   env[0] = '\0';
   if (env_testbit) {
      snprintf(env, sizeof env, "TESTBIT='%s'", testbit_dir);
   }
   int rc = fresh_make(tree, env, args, log, sizeof log);
   snprintf(msg, sizeof msg, "%s: make %s exit %d%s", tree, args, rc, rc ? why(log) : "");
   TestBit.is_true(rc == 0, msg);
}

static void test_fresh01(void) {
   fresh_passes("lone/anvil", true, "check-test-release-fresh");
}

static void test_fresh02(void) {
   fresh_passes("lone/anvil", true, "-C test/unit test_version");
}

static void test_fresh03(void) {
   fresh_passes("lone/anvil", true, "-C test/sigma test_list");
}

static void test_fresh04(void) {
   fresh_passes("lone/anvil", true, "-C test/functional release");
}

static void test_fresh05(void) {
   static char args[PATH_MAX + 64];
   if (!fresh_setup()) {
      TestBit.fail("could not set up the fresh trees (see setup.log)");
      return;
   }
   snprintf(args, sizeof args, "check-test-release-fresh TESTBIT='%s'", testbit_dir);
   fresh_passes("lone/anvil", false, args);
}

static void test_fresh06(void) {
   fresh_passes("sib/anvil.worktrees/wt", false, "-C test/unit test_version");
}

static void test_fresh07(void) {
   fresh_passes("sib/anvil.worktrees/wt", false, "check-test-release-fresh");
}

static void test_fresh08(void) {
   static char log[1200], msg[1200];
   if (!fresh_setup()) {
      TestBit.fail("could not set up the fresh trees (see setup.log)");
      return;
   }
   int rc = fresh_make("lone/anvil", "", "-C test/unit test_version", log, sizeof log);
   char cmd[1400];
   snprintf(cmd, sizeof cmd, "grep -q 'TESTBIT=' '%s'", log);
   bool named = sh(cmd) == 0;
   snprintf(msg, sizeof msg, "no testbit anywhere: make exit %d, the error %s TESTBIT=%s", rc, named ? "names" : "does not name", why(log));
   TestBit.is_true(rc != 0 && named, msg);
}

int main(void) {
   TestBit.run_ex("SIG01_dump_valgrind_stops_on_a_signal", NULL, test_sig01, th);
   TestBit.run_ex("SIG02_conformance_stops_on_a_signal", NULL, test_sig02, th);
   TestBit.run_ex("SIG03_walk_corpus_stops_on_a_signal", NULL, test_sig03, th);
   TestBit.run_ex("SIG04_writer_script_stops_on_a_signal", NULL, test_sig04, th);
   TestBit.run_ex("SIG05_writer_roundtrip_stops_on_a_signal", NULL, test_sig05, th);
   TestBit.run_ex("SIG06_writer_gen_stops_on_a_signal", NULL, test_sig06, th);
   TestBit.run_ex("SIG07_builder_script_stops_on_a_signal", NULL, test_sig07, th);
   TestBit.run_ex("SIG08_builder_roundtrip_stops_on_a_signal", NULL, test_sig08, th);
   TestBit.run_ex("SIG09_builder_gen_stops_on_a_signal", NULL, test_sig09, th);
   TestBit.run_ex("SIG10_schema_script_stops_on_a_signal", NULL, test_sig10, th);
   TestBit.run_ex("SIG11_schema_gen_stops_on_a_signal", NULL, test_sig11, th);
   TestBit.run_ex("SIG12_drift_tables_stops_on_a_signal", NULL, test_sig12, th);
   TestBit.run_ex("FRESH01_release_gate_on_a_fresh_clone", NULL, test_fresh01, th);
   TestBit.run_ex("FRESH02_unit_suite_on_a_fresh_clone", NULL, test_fresh02, th);
   TestBit.run_ex("FRESH03_sigma_suite_takes_testbit_from_env", NULL, test_fresh03, th);
   TestBit.run_ex("FRESH04_functional_suite_takes_testbit_from_env", NULL, test_fresh04, th);
   TestBit.run_ex("FRESH05_release_gate_takes_testbit_from_make", NULL, test_fresh05, th);
   TestBit.run_ex("FRESH06_unit_suite_finds_testbit_from_a_worktree", NULL, test_fresh06, th);
   TestBit.run_ex("FRESH07_release_gate_in_a_worktree", NULL, test_fresh07, th);
   TestBit.run_ex("FRESH08_missing_testbit_is_named", NULL, test_fresh08, th);
   return TestBit.report();
}
