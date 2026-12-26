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
 * ********************************************************************** */

#include "testbit.h"
// ----------------
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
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
   return TestBit.report();
}
