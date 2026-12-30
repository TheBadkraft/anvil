/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_include_reader.c - FR-2612-anvl-load-001: the include reader of   *
 * one load and the provided folder reader (ANVL Language Specification   *
 * 6.9). The anvil-dump switch is run on the built tool.                  *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "testbit.h"
// ----------------
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void th(void) {}

#define REFUSED 4207LL
#define NOT_FOUND 4204LL
#define CYCLIC 4206LL
#define DUMP "../../build/tools/anvil-dump"

static char g_dir[64];
static char g_home[900];

static const char *in_dir(const char *name) {
   static char paths[16][256];
   static int next;
   char *p = paths[next++ % 16];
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

static void make_dir(const char *name) {
   mkdir(in_dir(name), 0700);
}

static void make_link(const char *target, const char *name) {
   (void)!symlink(target, in_dir(name));
}

/* ---- a reader over a table ------------------------------------------------ */
typedef struct {
   const char *path, *text;
} mem_file;

typedef struct {
   const mem_file *files; // ends with a NULL path
   char asked[1024];      // every path asked, each followed by '|'
   int calls;
   bool ill_formed; // a path not NUL-terminated at its length
   bool reuse;      // answer from one buffer, scribbled over on every call
   char scratch[512];
} mem_reader;

static bool mem_read(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length) {
   mem_reader *m = user;
   m->calls++;
   m->ill_formed = m->ill_formed || strlen(path) != path_length;
   size_t at = strlen(m->asked);
   snprintf(m->asked + at, sizeof m->asked - at, "%s|", path);
   memset(m->scratch, '{', sizeof m->scratch);
   for (const mem_file *f = m->files; f->path; f++) {
      if (strcmp(f->path, path) == 0) {
         *out_length = strlen(f->text);
         *out_bytes = f->text;
         if (m->reuse) {
            memcpy(m->scratch, f->text, *out_length);
            *out_bytes = m->scratch;
         }
         return true;
      }
   }
   return false;
}

static anvil_load_options with(mem_reader *m, anvil_include_mode mode) {
   anvil_load_options o = {.size = sizeof o, .includes = mode, .reader = mem_read, .reader_user = m};
   return o;
}

static anvil_document memory(const char *text, const anvil_load_options *o) {
   return anvil_load_buffer_ex(text, strlen(text), o);
}

static long long code_of(anvil_document doc) {
   return doc && anvil_has_errors(doc) ? (long long)anvil_error_get_code(anvil_document_get_error(doc)) : doc ? 0 : -1;
}

// The integer value of the top-level statement `name`; -1 when there is none.
static long long number(anvil_document doc, const char *name) {
   anvil_statement s = doc && !anvil_has_errors(doc) ? anvil_document_find_statement(doc, name) : NULL;
   return s ? (long long)anvil_value_get_numeric(anvil_statement_get_value(s)).as_int64 : -1;
}

// "<code> <line>:<column> <source>"
static void describe(anvil_document doc, char *out, size_t cap) {
   if (!doc || !anvil_has_errors(doc)) {
      snprintf(out, cap, "ok");
      return;
   }
   anvil_error e = anvil_document_get_error(doc);
   char source[256] = "";
   anvil_error_get_source(e, source, sizeof source);
   snprintf(out, cap, "%d %zu:%zu %s", (int)anvil_error_get_code(e), anvil_error_get_line(e), anvil_error_get_column(e), source);
}

static void expect_error(anvil_document doc, const char *want, const char *what) {
   char got[600];
   describe(doc, got, sizeof got);
   TestBit.is_equal_str(want, got, what);
   anvil_dispose(doc);
}

/* ---- the reader of one load ------------------------------------------------ */
static void test_ir01_the_reader_serves_the_includes(void) {
   const mem_file files[] = {{"a.anvl", "y := 2;\n"}, {NULL, NULL}};
   mem_reader m = {.files = files};
   anvil_load_options o = with(&m, ANVIL_INCLUDES_FOLLOW);
   anvil_document d = memory("include \"a.anvl\";\nx := 1;\n", &o);
   TestBit.is_equal_int(0, code_of(d), "IR01: from memory");
   TestBit.is_equal_int(2, number(d, "y"), "IR01: the reader's statement");
   TestBit.is_equal_int(1, m.calls, "IR01: asked once, with the user pointer");
   TestBit.is_false(m.ill_formed, "IR01: the path ends at its length");
   anvil_dispose(d);

   put("main.anvl", "include \"a.anvl\";\nx := 1;\n");
   put("a.anvl", "y := 3;\n");
   anvil_load_options by_default = with(&m, ANVIL_INCLUDES_DEFAULT);
   d = anvil_load_ex(in_dir("main.anvl"), &by_default);
   TestBit.is_equal_int(2, number(d, "y"), "IR01: by path the reader, not the file beside the root");
   anvil_dispose(d);
   d = anvil_load(in_dir("main.anvl"));
   TestBit.is_equal_int(3, number(d, "y"), "IR01: the reader was for that load only");
   anvil_dispose(d);
}

static void test_ir02_only_the_reader_reaches_files(void) {
   const mem_file files[] = {{NULL, NULL}};
   mem_reader m = {.files = files};
   anvil_load_options o = with(&m, ANVIL_INCLUDES_DEFAULT);
   put("main.anvl", "include \"a.anvl\";\nx := 1;\n");
   put("a.anvl", "y := 3;\n");
   expect_error(anvil_load_ex(in_dir("main.anvl"), &o), "4204 1:1 ", "IR02: the file is there, the reader says no");
   char text[512];
   snprintf(text, sizeof text, "include \"%s\";", in_dir("a.anvl"));
   o.includes = ANVIL_INCLUDES_FOLLOW;
   expect_error(memory(text, &o), "4204 1:1 ", "IR02: nor by its absolute path");
}

static const mem_file g_tree[] = {
    {"sub/a.anvl", "include \"b.anvl\";\ninclude \"/abs/c.anvl\";\ny := 2;\n"},
    {"sub/b.anvl", "z := 3;\n"},
    {"/abs/c.anvl", "include \"d.anvl\";\nw := 4;\n"},
    {"/abs/d.anvl", "v := 5;\n"},
    {"flat.anvl", "include \"near.anvl\";\nf := 6;\n"},
    {"./near.anvl", "n := 7;\n"},
    {NULL, NULL}};

#define TREE_ROOT "include \"sub/a.anvl\";\ninclude \"flat.anvl\";\nx := 1;\n"
#define TREE_ASKED "sub/a.anvl|sub/b.anvl|/abs/c.anvl|/abs/d.anvl|flat.anvl|./near.anvl|"

static void expect_tree(anvil_document d, mem_reader *m, const char *what) {
   TestBit.is_equal_int(0, code_of(d), what);
   TestBit.is_equal_str(TREE_ASKED, m->asked, what);
   TestBit.is_equal_int(5, number(d, "v"), what);
   TestBit.is_equal_int(7, number(d, "n"), what);
   anvil_dispose(d);
   m->asked[0] = '\0';
}

static void test_ir03_paths_are_relative_to_the_root(void) {
   mem_reader m = {.files = g_tree};
   anvil_load_options o = with(&m, ANVIL_INCLUDES_FOLLOW);
   make_dir("app");
   put("app/main.anvl", TREE_ROOT);
   expect_tree(anvil_load_ex(in_dir("app/main.anvl"), &o), &m, "IR03: an absolute root");
   TestBit.is_equal_int(0, chdir(g_dir), "IR03: chdir");
   expect_tree(anvil_load_ex("app/main.anvl", &o), &m, "IR03: a root with a folder");
   TestBit.is_equal_int(0, chdir("app"), "IR03: chdir");
   expect_tree(anvil_load_ex("main.anvl", &o), &m, "IR03: a bare root");
   (void)!chdir(g_home);
   expect_tree(memory(TREE_ROOT, &o), &m, "IR03: a root in memory");
}

static void test_ir04_refused_includes_never_ask(void) {
   const mem_file files[] = {{"a.anvl", "y := 2;\n"}, {NULL, NULL}};
   mem_reader m = {.files = files};
   anvil_load_options by_default = with(&m, ANVIL_INCLUDES_DEFAULT), refuse = with(&m, ANVIL_INCLUDES_REFUSE);
   const char *text = "include \"a.anvl\";\nx := 1;\n";
   put("main.anvl", text);
   expect_error(memory(text, &by_default), "4207 1:1 ", "IR04: memory, with a reader and no choice");
   expect_error(memory(text, &refuse), "4207 1:1 ", "IR04: memory, refused");
   expect_error(anvil_load_ex(in_dir("main.anvl"), &refuse), "4207 1:1 ", "IR04: by path, refused");
   TestBit.is_equal_int(0, m.calls, "IR04: the reader was never asked");
   expect_error(anvil_load_ex(in_dir("main.anvl"), &by_default), "ok", "IR04: by path, followed");
   TestBit.is_equal_int(1, m.calls, "IR04: and then it is");
}

static void test_ir05_the_bytes_are_copied(void) {
   const mem_file files[] = {{"a.anvl", "include \"b.anvl\";\ny := 2;\n"}, {"./b.anvl", "z := 33333333;\n"},
                             {"c.anvl", "w := 44444444;\n"}, {NULL, NULL}};
   mem_reader m = {.files = files, .reuse = true};
   anvil_load_options o = with(&m, ANVIL_INCLUDES_FOLLOW);
   anvil_document d = memory("include \"a.anvl\";\ninclude \"c.anvl\";\n", &o);
   memset(m.scratch, '{', sizeof m.scratch);
   TestBit.is_equal_int(0, code_of(d), "IR05: one reused buffer");
   TestBit.is_equal_int(2, number(d, "y"), "IR05: y");
   TestBit.is_equal_int(33333333, number(d, "z"), "IR05: z");
   TestBit.is_equal_int(44444444, number(d, "w"), "IR05: w");
   anvil_dispose(d);
}

static void test_ir06_refused_is_reported_as_missing(void) {
   const mem_file files[] = {{"a.anvl", "\n  include \"gone.anvl\";\n"}, {NULL, NULL}};
   mem_reader m = {.files = files};
   anvil_load_options o = with(&m, ANVIL_INCLUDES_FOLLOW);
   expect_error(memory("x := 1;", &o), "ok", "IR06: no include, no call");
   TestBit.is_equal_int(0, m.calls, "IR06: none");
   expect_error(memory("include \"nope.anvl\";", &o), "4204 1:1 ", "IR06: at the root's word");
   expect_error(memory("include \"a.anvl\";", &o), "4204 2:3 a.anvl", "IR06: at the word in the included document");
}

static void test_ir07_identity_is_the_path(void) {
   const mem_file files[] = {{"c.anvl", "y := 2;\n"},
                             {"./c.anvl", "y := 2;\n"},
                             {"d/../c.anvl", "y := 2;\n"},
                             {"loop.anvl", "include \"loop.anvl\";\n"},
                             {"./loop.anvl", "include \"loop.anvl\";\n"},
                             {"main.anvl", "r := 8;\n"},
                             {NULL, NULL}};
   mem_reader m = {.files = files};
   anvil_load_options o = with(&m, ANVIL_INCLUDES_FOLLOW);
   anvil_document d = memory("include \"c.anvl\";\ninclude \"./c.anvl\";\ninclude \"d/../c.anvl\";\n", &o);
   TestBit.is_equal_int(0, code_of(d), "IR07: three spellings are one document");
   TestBit.is_equal_int(3, m.calls, "IR07: each declaration asks");
   anvil_dispose(d);
   expect_error(memory("include \"loop.anvl\";", &o), "4206 1:1 loop.anvl", "IR07: a cycle");
   // the root's own name is not a reader path: a reader file of that name is another document
   put("main.anvl", "include \"main.anvl\";\nx := 1;\n");
   TestBit.is_equal_int(0, chdir(g_dir), "IR07: chdir");
   d = anvil_load_ex("main.anvl", &o);
   (void)!chdir(g_home);
   TestBit.is_equal_int(8, number(d, "r"), "IR07: a bare root that the reader also names");
   anvil_dispose(d);
}

static void test_ir08_the_included_file_decides(void) {
   const mem_file files[] = {{"p.amp", "a := { b := 1; };"}, {"s.anvl", "#!nodialect\n"}, {"e.anvl", ""},
                             {"h.anvl", "#!amp\nq := 1;\n"}, {NULL, NULL}};
   mem_reader m = {.files = files};
   anvil_load_options o = with(&m, ANVIL_INCLUDES_FOLLOW);
   anvil_document d = memory("include \"p.amp\";", &o);
   char source[64] = "";
   if (d && anvil_has_errors(d)) {
      anvil_error_get_source(anvil_document_get_error(d), source, sizeof source);
   }
   TestBit.is_true(code_of(d) != 0, "IR08: the .amp extension applies the AMP rules");
   TestBit.is_equal_str("p.amp", source, "IR08: in that document");
   anvil_dispose(d);
   expect_error(memory("include \"s.anvl\";", &o), "2011 1:1 s.anvl", "IR08: its shebang is checked");
   d = memory("include \"e.anvl\";\ninclude \"h.anvl\";\nx := 1;", &o);
   TestBit.is_equal_int(0, code_of(d), "IR08: an empty file, and a shebang");
   TestBit.is_equal_int(1, number(d, "q"), "IR08: q");
   anvil_dispose(d);
}

// Answers "nothing" as a NULL pointer of length 0, and "broken" as a NULL pointer of a length.
static bool null_read(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length) {
   (void)path_length;
   (*(int *)user)++;
   *out_bytes = NULL;
   *out_length = strcmp(path, "nothing") == 0 ? 0 : 5;
   return true;
}

static void test_ir09_odd_answers_and_paths(void) {
   int calls = 0;
   anvil_load_options o = {.size = sizeof o, .includes = ANVIL_INCLUDES_FOLLOW, .reader = null_read, .reader_user = &calls};
   expect_error(memory("include \"nothing\";", &o), "ok", "IR09: NULL of length 0 is an empty file");
   TestBit.is_equal_int(1, calls, "IR09: asked");
   expect_error(memory("include \"broken\";", &o), "4204 1:1 ", "IR09: NULL of a length is no file");
   const char nul[] = "include \"a\0b\";";
   calls = 0;
   expect_error(anvil_load_buffer_ex(nul, sizeof nul - 1, &o), "4204 1:1 ", "IR09: a NUL in the path");
   TestBit.is_equal_int(0, calls, "IR09: never asked for it");
   char longer[1100] = "include \"";
   memset(longer + 9, 'a', 1024);
   strcpy(longer + 9 + 1024, "\";");
   expect_error(memory(longer, &o), "9002 1:1 ", "IR09: the path limit holds");
}

static void test_ir10_the_size_gates_the_reader(void) {
   const mem_file files[] = {{"a.anvl", "y := 2;\n"}, {NULL, NULL}};
   mem_reader m = {.files = files};
   put("main.anvl", "include \"a.anvl\";\n");
   put("a.anvl", "y := 3;\n");
   TestBit.is_equal_int(24, (long long)offsetof(anvil_load_options, reader), "IR10: reader at 24");
   TestBit.is_equal_int((long long)(24 + sizeof(void *)), (long long)offsetof(anvil_load_options, reader_user), "IR10: then user");
   TestBit.is_equal_int((long long)(24 + 2 * sizeof(void *)), (long long)sizeof(anvil_load_options), "IR10: the size");
   const size_t sizes[] = {24, offsetof(anvil_load_options, reader_user), sizeof(anvil_load_options),
                           sizeof(anvil_load_options) + 64};
   const long long want[] = {3, 3, 2, 2};
   for (size_t i = 0; i < 4; i++) {
      anvil_load_options o = with(&m, ANVIL_INCLUDES_DEFAULT);
      o.size = sizes[i];
      anvil_document d = anvil_load_ex(in_dir("main.anvl"), &o);
      TestBit.is_equal_int(want[i], number(d, "y"), "IR10: which file was read");
      anvil_dispose(d);
   }
}

// A reader that loads another document while its own load is under way.
static bool nested_read(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length) {
   (void)path, (void)path_length;
   anvil_document other = anvil_load_buffer("k := 9;", 7);
   *(long long *)user = number(other, "k");
   anvil_dispose(other);
   *out_bytes = "y := 2;\n";
   *out_length = 8;
   return true;
}

static void test_ir11_a_reader_may_load(void) {
   long long inner = 0;
   anvil_load_options o = {.size = sizeof o, .includes = ANVIL_INCLUDES_FOLLOW, .reader = nested_read, .reader_user = &inner};
   const char *text = "include \"a\";\nx := 1;";
   anvil_document d = Anvil.load_buffer_ex(text, strlen(text), &o);
   TestBit.is_equal_int(9, inner, "IR11: the nested load");
   TestBit.is_equal_int(2, number(d, "y"), "IR11: the outer load");
   TestBit.is_equal_int(1, number(d, "x"), "IR11: its root");
   anvil_dispose(d);
}

// Gives the same document for every path, except that the one it is asked "outer.anvl" for includes nothing by name.
static bool any_read(void *user, const char *path, size_t path_length, const char **out_bytes, size_t *out_length) {
   (void)path_length;
   (*(int *)user)++;
   *out_bytes = strcmp(path, "outer.anvl") == 0 ? "\n  include \"\";" : "y := 2;\n";
   *out_length = strlen(*out_bytes);
   return true;
}

static void test_ir12_an_empty_path_is_not_asked(void) {
   int calls = 0;
   anvil_load_options o = {.size = sizeof o, .includes = ANVIL_INCLUDES_FOLLOW, .reader = any_read, .reader_user = &calls};
   expect_error(memory("include \"\";", &o), "4204 1:1 ", "IR12: from memory");
   put("main.anvl", "include \"\";\n");
   o.includes = ANVIL_INCLUDES_DEFAULT;
   expect_error(anvil_load_ex(in_dir("main.anvl"), &o), "4204 1:1 ", "IR12: by path");
   TestBit.is_equal_int(0, calls, "IR12: the reader is never asked for it");
   o.includes = ANVIL_INCLUDES_FOLLOW;
   expect_error(memory("include \"outer.anvl\";", &o), "4204 2:3 outer.anvl", "IR12: in an included document");
   TestBit.is_equal_int(1, calls, "IR12: asked for the document that holds it, only");
}

/* ---- the folder reader ----------------------------------------------------- *
 * lib/ is the folder; out.anvl and lib2/ stand beside it.                      */
static anvil_document from_folder(anvil_folder_reader folder, const char *include) {
   char text[1200];
   snprintf(text, sizeof text, "include \"%s\";\nx := 1;\n", include);
   anvil_load_options o = {.size = sizeof o, .includes = ANVIL_INCLUDES_FOLLOW, .reader = anvil_folder_reader_read,
                           .reader_user = folder};
   return memory(text, &o);
}

static void folder_reads(anvil_folder_reader folder, const char *include) {
   anvil_document d = from_folder(folder, include);
   TestBit.is_equal_int(0, code_of(d), include);
   TestBit.is_equal_int(2, number(d, "y"), include);
   anvil_dispose(d);
}

static void folder_refuses(anvil_folder_reader folder, const char *include) {
   expect_error(from_folder(folder, include), "4204 1:1 ", include);
}

static void build_folder(void) {
   make_dir("lib");
   make_dir("lib/sub");
   make_dir("lib/sub/deep");
   make_dir("lib2");
   put("lib/a.anvl", "y := 2;\n");
   put("lib/sub/b.anvl", "y := 2;\n");
   put("out.anvl", "y := 2;\n");
   put("lib2/a.anvl", "y := 2;\n");
   make_link("a.anvl", "lib/link_in");
   make_link(in_dir("lib/a.anvl"), "lib/link_in_abs");
   make_link("sub/deep", "lib/to_deep");
   make_link("../out.anvl", "lib/link_out");
   make_link("..", "lib/dir_out");
   make_link("../lib2", "lib/neighbour");
   make_link("link_out", "lib/chain_out");
   make_link("/dev/null", "lib/null");
   make_link("nowhere", "lib/dangling");
   make_link("self_link", "lib/self_link");
   mkfifo(in_dir("lib/fifo"), 0600);
}

static void test_fr01_new_and_dispose(void) {
   anvil_folder_reader folder = anvil_folder_reader_new(in_dir("lib"));
   TestBit.is_not_null(folder, "FR01: a directory");
   TestBit.is_null(anvil_folder_reader_new(in_dir("lib/a.anvl")), "FR01: a file is no folder");
   TestBit.is_null(anvil_folder_reader_new(in_dir("nope")), "FR01: nor is nothing");
   TestBit.is_null(anvil_folder_reader_new(""), "FR01: nor an empty name");
   TestBit.is_null(anvil_folder_reader_new(NULL), "FR01: nor NULL");
   anvil_folder_reader_dispose(folder);
   anvil_folder_reader_dispose(NULL);
}

static void test_fr02_reads_inside_the_folder(void) {
   anvil_folder_reader folder = anvil_folder_reader_new(in_dir("lib"));
   folder_reads(folder, "a.anvl");
   folder_reads(folder, "./a.anvl");
   folder_reads(folder, "sub/b.anvl");
   folder_reads(folder, "sub//b.anvl");
   folder_reads(folder, "sub/../a.anvl");
   folder_reads(folder, "sub/deep/../../a.anvl");
   folder_reads(folder, "link_in");
   folder_reads(folder, "link_in_abs");
   folder_reads(folder, "to_deep/../b.anvl"); // `..` after the link is followed: lib/sub
   folder_reads(folder, "to_deep/../../a.anvl");
   anvil_folder_reader_dispose(folder);
   folder = anvil_folder_reader_new(in_dir("lib/sub/.."));
   folder_reads(folder, "a.anvl");
   anvil_folder_reader_dispose(folder);
   make_link("lib", "lib_link");
   folder = anvil_folder_reader_new(in_dir("lib_link"));
   folder_reads(folder, "link_in_abs"); // the folder is resolved once, then targets are compared with it
   anvil_folder_reader_dispose(folder);
}

static void test_fr03_refuses_what_leaves_the_folder(void) {
   anvil_folder_reader folder = anvil_folder_reader_new(in_dir("lib"));
   folder_reads(folder, "a.anvl");
   folder_refuses(folder, in_dir("lib/a.anvl")); // absolute, even inside
   folder_refuses(folder, "../out.anvl");
   folder_refuses(folder, "../lib/a.anvl"); // climbs above, then comes back
   folder_refuses(folder, "sub/../../out.anvl");
   folder_refuses(folder, "link_out");
   folder_refuses(folder, "chain_out");
   folder_refuses(folder, "dir_out/out.anvl");
   folder_refuses(folder, "dir_out/lib/a.anvl");
   folder_refuses(folder, "neighbour/a.anvl"); // lib2 shares the prefix, not the folder
   folder_refuses(folder, "dangling");
   folder_refuses(folder, "self_link");
   folder_refuses(folder, "nope.anvl");
   folder_refuses(folder, "nope/../a.anvl");
   folder_refuses(folder, "a.anvl/");
   folder_refuses(folder, "a.anvl/.");
   folder_refuses(folder, "a.anvl/../a.anvl");
   anvil_folder_reader_dispose(folder);
}

static void test_fr04_refuses_what_is_no_regular_file(void) {
   anvil_folder_reader folder = anvil_folder_reader_new(in_dir("lib"));
   folder_reads(folder, "a.anvl");
   alarm(10); // a FIFO that is opened blocking would hang here
   folder_refuses(folder, "fifo");
   folder_refuses(folder, "null");
   folder_refuses(folder, "sub");
   folder_refuses(folder, "sub/");
   folder_refuses(folder, ".");
   folder_refuses(folder, "sub/..");
   folder_refuses(folder, "");
   alarm(0);
   anvil_folder_reader_dispose(folder);
}

static void test_fr05_identity_is_the_file(void) {
   put("lib/diamond.anvl", "include \"a.anvl\";\ninclude \"link_in\";\ninclude \"sub/../link_in_abs\";\n");
   put("lib/cycle.anvl", "include \"sub/cycle_link\";\n");
   make_link("../cycle.anvl", "lib/sub/cycle_link");
   put("lib/root.anvl", "include \"root.anvl\";\n");
   make_link(".", "lib/here");
   put("lib/grow.anvl", "include \"here/grow.anvl\";\n");
   anvil_folder_reader folder = anvil_folder_reader_new(in_dir("lib"));
   anvil_document d = from_folder(folder, "diamond.anvl");
   TestBit.is_equal_int(0, code_of(d), "FR05: one file by three names is one document");
   TestBit.is_equal_int(2, number(d, "y"), "FR05: y");
   anvil_dispose(d);
   expect_error(from_folder(folder, "cycle.anvl"), "4206 1:1 cycle.anvl", "FR05: a cycle through a link");
   expect_error(from_folder(folder, "grow.anvl"), "4206 1:1 grow.anvl", "FR05: a path that would grow for ever");
   anvil_load_options o = {.size = sizeof o, .reader = anvil_folder_reader_read, .reader_user = folder};
   expect_error(anvil_load_ex(in_dir("lib/root.anvl"), &o), "4206 1:1 ", "FR05: the root, by its name in the folder");
   anvil_folder_reader_dispose(folder);
}

static void test_fr06_the_function_itself(void) {
   anvil_folder_reader folder = Anvil.folder_reader_new(in_dir("lib"));
   const char *bytes = NULL;
   size_t length = 0;
   TestBit.is_true(Anvil.folder_reader_read(folder, "a.anvl", 6, &bytes, &length), "FR06: found");
   TestBit.is_equal_int(8, (long long)length, "FR06: length");
   TestBit.is_true(bytes && length == 8 && memcmp(bytes, "y := 2;\n", 8) == 0, "FR06: bytes");
   TestBit.is_true(anvil_folder_reader_read(folder, "sub/b.anvl", 10, &bytes, &length), "FR06: the next one");
   TestBit.is_false(anvil_folder_reader_read(folder, "a.anvl\0x", 8, &bytes, &length), "FR06: a NUL in the path");
   TestBit.is_true(anvil_folder_reader_read(folder, "a.anvlXY", 6, &bytes, &length), "FR06: the length, not a NUL, ends the path");
   TestBit.is_false(anvil_folder_reader_read(NULL, "a.anvl", 6, &bytes, &length), "FR06: no handle");
   TestBit.is_false(anvil_folder_reader_read(folder, NULL, 0, &bytes, &length), "FR06: no path");
   TestBit.is_false(anvil_folder_reader_read(folder, "a.anvl", 6, NULL, &length), "FR06: no out pointer");
   Anvil.folder_reader_dispose(folder);
   folder_refuses(NULL, "a.anvl");
}

static anvil_folder_reader g_shared;

static void *share(void *arg) {
   for (int i = 0; i < 200; i++) {
      anvil_document d = from_folder(g_shared, i % 2 ? "a.anvl" : "sub/b.anvl");
      *(int *)arg += number(d, "y") == 2;
      anvil_dispose(d);
   }
   return NULL;
}

static void test_fr07_one_folder_for_many_loads(void) {
   g_shared = anvil_folder_reader_new(in_dir("lib"));
   pthread_t threads[4];
   int good[4] = {0};
   for (int i = 0; i < 4; i++) {
      pthread_create(&threads[i], NULL, share, &good[i]);
   }
   for (int i = 0; i < 4; i++) {
      pthread_join(threads[i], NULL);
      TestBit.is_equal_int(200, good[i], "FR07: every load on this thread");
   }
   anvil_folder_reader_dispose(g_shared);
}

// The folder "/" holds every file: a path is read below it, and the separator is not doubled.
static void reads_from_the_root(const char *folder_name, const char *below, const char *what) {
   anvil_folder_reader folder = anvil_folder_reader_new(folder_name);
   TestBit.is_not_null(folder, what);
   const char *bytes = NULL;
   size_t length = 0;
   TestBit.is_true(anvil_folder_reader_read(folder, below, strlen(below), &bytes, &length) && length == 8, what);
   anvil_document d = from_folder(folder, below);
   TestBit.is_equal_int(2, number(d, "y"), what);
   anvil_dispose(d);
   anvil_folder_reader_dispose(folder);
}

static void test_fr08_the_folder_may_be_the_root_of_the_file_system(void) {
   char below[512];
   snprintf(below, sizeof below, "%s", in_dir("lib/a.anvl") + 1); // without the leading slash
   reads_from_the_root("/", below, "FR08: the folder /");
   TestBit.is_equal_int(0, chdir("/"), "FR08: chdir");
   reads_from_the_root(".", below, "FR08: . with / as the working directory");
   (void)!chdir(g_home);
   char climbing[600];
   snprintf(climbing, sizeof climbing, "tmp/../%s", below);
   reads_from_the_root("/", climbing, "FR08: .. back to /");
   anvil_folder_reader folder = anvil_folder_reader_new("/");
   folder_refuses(folder, "../etc/hostname");
   folder_refuses(folder, "tmp/../..");
   anvil_folder_reader_dispose(folder);
}

/* ---- anvil-dump ------------------------------------------------------------ */
static int dump(const char *args, char *out, size_t cap) {
   static int built;
   static char tool[1024];
   if (!built) {
      FILE *p = popen("make -s -C ../.. anvil-dump >/dev/null 2>&1", "r");
      built = p && pclose(p) == 0 ? 1 : -1;
      snprintf(tool, sizeof tool, "%s/%s", g_home, DUMP);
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

static void test_ds01_include_folder(void) {
   char out[8192];
   put("main.anvl", "include \"a.anvl\";\nx := 1;\n");
   put("a.anvl", "y := 9;\n");
   TestBit.is_equal_int(0, dump("--include-folder lib main.anvl", out, sizeof out), "DS01: runs");
   TestBit.is_true(strstr(out, "\ninclude-folder\n") && strstr(out, "i64=2") && !strstr(out, "i64=9"), "DS01: the folder's file");
   TestBit.is_equal_int(0, dump("--absolute-root --include-folder lib main.anvl", out, sizeof out), "DS01: absolute");
   TestBit.is_true(strstr(out, "\nstatus ok\n") && strstr(out, "i64=2"), "DS01: the same from an absolute root");
   TestBit.is_equal_int(0, dump("--from-memory --include-folder lib main.anvl", out, sizeof out), "DS01: memory");
   TestBit.is_true(strstr(out, "code=4207 ") != NULL, "DS01: a folder does not allow includes");
   TestBit.is_equal_int(2, dump("--include-folder nope main.anvl", out, sizeof out), "DS01: no such folder");
   TestBit.is_equal_int(2, dump("--include-folder lib --fragment main.anvl", out, sizeof out), "DS01: not with --fragment");
}

int main(void) {
   snprintf(g_dir, sizeof g_dir, "/tmp/anvl-reader-XXXXXX");
   if (!mkdtemp(g_dir) || !getcwd(g_home, sizeof g_home)) {
      return 1;
   }
   build_folder();

   TestBit.run_ex("IR01_the_reader_serves_the_includes", NULL, test_ir01_the_reader_serves_the_includes, th);
   TestBit.run_ex("IR02_only_the_reader_reaches_files", NULL, test_ir02_only_the_reader_reaches_files, th);
   TestBit.run_ex("IR03_paths_are_relative_to_the_root", NULL, test_ir03_paths_are_relative_to_the_root, th);
   TestBit.run_ex("IR04_refused_includes_never_ask", NULL, test_ir04_refused_includes_never_ask, th);
   TestBit.run_ex("IR05_the_bytes_are_copied", NULL, test_ir05_the_bytes_are_copied, th);
   TestBit.run_ex("IR06_refused_is_reported_as_missing", NULL, test_ir06_refused_is_reported_as_missing, th);
   TestBit.run_ex("IR07_identity_is_the_path", NULL, test_ir07_identity_is_the_path, th);
   TestBit.run_ex("IR08_the_included_file_decides", NULL, test_ir08_the_included_file_decides, th);
   TestBit.run_ex("IR09_odd_answers_and_paths", NULL, test_ir09_odd_answers_and_paths, th);
   TestBit.run_ex("IR10_the_size_gates_the_reader", NULL, test_ir10_the_size_gates_the_reader, th);
   TestBit.run_ex("IR11_a_reader_may_load", NULL, test_ir11_a_reader_may_load, th);
   TestBit.run_ex("IR12_an_empty_path_is_not_asked", NULL, test_ir12_an_empty_path_is_not_asked, th);
   TestBit.run_ex("FR01_new_and_dispose", NULL, test_fr01_new_and_dispose, th);
   TestBit.run_ex("FR02_reads_inside_the_folder", NULL, test_fr02_reads_inside_the_folder, th);
   TestBit.run_ex("FR03_refuses_what_leaves_the_folder", NULL, test_fr03_refuses_what_leaves_the_folder, th);
   TestBit.run_ex("FR04_refuses_what_is_no_regular_file", NULL, test_fr04_refuses_what_is_no_regular_file, th);
   TestBit.run_ex("FR05_identity_is_the_file", NULL, test_fr05_identity_is_the_file, th);
   TestBit.run_ex("FR06_the_function_itself", NULL, test_fr06_the_function_itself, th);
   TestBit.run_ex("FR07_one_folder_for_many_loads", NULL, test_fr07_one_folder_for_many_loads, th);
   TestBit.run_ex("FR08_the_folder_may_be_the_root_of_the_file_system", NULL,
                  test_fr08_the_folder_may_be_the_root_of_the_file_system, th);
   TestBit.run_ex("DS01_include_folder", NULL, test_ds01_include_folder, th);

   char cmd[128];
   snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_dir);
   (void)!system(cmd);
   return TestBit.report();
}
