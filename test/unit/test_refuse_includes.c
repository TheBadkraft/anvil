/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_refuse_includes.c - BR-2612-anvl-load-001: the load option        *
 * anvil_load_options.includes (ANVL Language Specification 6.8).         *
 * ---------------------------------------------------------------------- *
 * With it set, the word `include` where an include declaration may stand *
 * is ANVL_ERR_INCLUDE_REFUSED (4207) and nothing after the word is read: *
 * no path is resolved and no file is opened or looked up. The binary is  *
 * linked with -Wl,--wrap for the file calls, so a test can count them.   *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_vtable.h"
#include "errors.h"
#include "testbit.h"
// ----------------
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void th(void) {}

#define REFUSED_CODE 4207LL
#define REFUSED_TEXT "Includes are refused by the load options"

/* ---- the file calls, counted while g_counting is set ------------------ */
static bool g_counting;
static int g_file_calls;
#define COUNT_CALL() (g_file_calls += g_counting ? 1 : 0)

FILE *__real_fopen(const char *path, const char *mode);
int __real_open(const char *path, int flags, ...);
int __real_openat(int dir, const char *path, int flags, ...);
int __real_stat(const char *path, struct stat *st);
int __real_lstat(const char *path, struct stat *st);
int __real_fstat(int fd, struct stat *st);
int __real_access(const char *path, int mode);
char *__real_realpath(const char *path, char *out);
DIR *__real_opendir(const char *path);

FILE *__wrap_fopen(const char *path, const char *mode) {
   COUNT_CALL();
   return __real_fopen(path, mode);
}
int __wrap_open(const char *path, int flags, ...) {
   va_list ap;
   va_start(ap, flags);
   int mode = (flags & O_CREAT) ? va_arg(ap, int) : 0;
   va_end(ap);
   COUNT_CALL();
   return __real_open(path, flags, mode);
}
int __wrap_openat(int dir, const char *path, int flags, ...) {
   va_list ap;
   va_start(ap, flags);
   int mode = (flags & O_CREAT) ? va_arg(ap, int) : 0;
   va_end(ap);
   COUNT_CALL();
   return __real_openat(dir, path, flags, mode);
}
int __wrap_stat(const char *path, struct stat *st) {
   COUNT_CALL();
   return __real_stat(path, st);
}
int __wrap_lstat(const char *path, struct stat *st) {
   COUNT_CALL();
   return __real_lstat(path, st);
}
int __wrap_fstat(int fd, struct stat *st) {
   COUNT_CALL();
   return __real_fstat(fd, st);
}
int __wrap_access(const char *path, int mode) {
   COUNT_CALL();
   return __real_access(path, mode);
}
char *__wrap_realpath(const char *path, char *out) {
   COUNT_CALL();
   return __real_realpath(path, out);
}
DIR *__wrap_opendir(const char *path) {
   COUNT_CALL();
   return __real_opendir(path);
}

/* ---- a scratch directory ---------------------------------------------- */
static char g_dir[64];

static const char *in_dir(const char *name) {
   static char paths[8][128];
   static int next;
   char *p = paths[next++ % 8];
   snprintf(p, sizeof paths[0], "%s/%s", g_dir, name);
   return p;
}

static void put(const char *name, const char *text) {
   FILE *f = __real_fopen(in_dir(name), "wb");
   if (f) {
      fputs(text, f);
      fclose(f);
   }
}

/* ---- loading ----------------------------------------------------------- */
static const anvil_load_options REFUSE = {.size = sizeof(anvil_load_options), .includes = ANVIL_INCLUDES_REFUSE};

static anvil_document buffer_with(const char *src, const anvil_load_options *opts) {
   return anvil_load_buffer_ex(src, strlen(src), opts);
}

static long long code_of(anvil_document doc) {
   return doc && anvil_has_errors(doc) ? (long long)anvil_error_get_code(anvil_document_get_error(doc)) : 0;
}

/* Everything an error says, as one line. */
static void describe(anvil_document doc, char *out, size_t cap) {
   if (!doc || !anvil_has_errors(doc)) {
      snprintf(out, cap, "ok");
      return;
   }
   anvil_error e = anvil_document_get_error(doc);
   char name[64] = "", message[256] = "", source[256] = "";
   anvil_error_get_name(e, name, sizeof name);
   anvil_error_get_message(e, message, sizeof message);
   anvil_error_get_source(e, source, sizeof source);
   snprintf(out, cap, "%d %d %s %s [%s] %zu:%zu", (int)anvil_error_get_category(e), (int)anvil_error_get_code(e), name, message,
            source, anvil_error_get_line(e), anvil_error_get_column(e));
}

static void expect_error_at(anvil_document doc, long long code, size_t line, size_t column, const char *what) {
   TestBit.is_equal_int(code, code_of(doc), what);
   if (doc && anvil_has_errors(doc)) {
      anvil_error e = anvil_document_get_error(doc);
      TestBit.is_equal_int((long long)line, (long long)anvil_error_get_line(e), what);
      TestBit.is_equal_int((long long)column, (long long)anvil_error_get_column(e), what);
   }
   anvil_dispose(doc);
}

static void expect_refused(const char *src, size_t line, size_t column, const char *what) {
   expect_error_at(buffer_with(src, &REFUSE), REFUSED_CODE, line, column, what);
}

/* ---- the tests --------------------------------------------------------- */
static void test_ri01_the_code(void) {
   TestBit.is_equal_int(REFUSED_CODE, (long long)ANVL_ERR_INCLUDE_REFUSED, "RI01: the code is 4207");
   TestBit.is_equal_str("ANVL_ERR_INCLUDE_REFUSED", anvl_error_code_name(ANVL_ERR_INCLUDE_REFUSED), "RI01: the name");
   TestBit.is_equal_str(REFUSED_TEXT, anvl_error_code_message(ANVL_ERR_INCLUDE_REFUSED), "RI01: the message");
}

static void test_ri02_default_follows(void) {
   put("t.anvl", "y := 2;\n");
   put("main.anvl", "include \"t.anvl\";\nx := 1;\n");
   anvil_load_options zero = {.size = sizeof zero}, off = {.size = sizeof off, .includes = ANVIL_INCLUDES_FOLLOW}, empty = {0};
   const anvil_load_options *variants[] = {NULL, &zero, &off, &empty};
   for (size_t i = 0; i < 4; i++) {
      anvil_document doc = anvil_load_ex(in_dir("main.anvl"), variants[i]);
      TestBit.is_equal_int(0, code_of(doc), "RI02: without the option the include is followed");
      TestBit.is_not_null(anvil_document_find_statement(doc, "x"), "RI02: the root statement");
      TestBit.is_not_null(anvil_document_find_statement(doc, "y"), "RI02: the included statement");
      anvil_dispose(doc);
   }
   anvil_document doc = anvil_load(in_dir("main.anvl"));
   TestBit.is_equal_int(0, code_of(doc), "RI02: anvil_load is unchanged");
   anvil_dispose(doc);
}

static void test_ri03_the_size_decides(void) {
   put("t.anvl", "y := 2;\n");
   put("main.anvl", "include \"t.anvl\";\nx := 1;\n");
   /* The struct before the member ended after max_expanded_nodes: its size is what an old caller passes, and what lies past
    * it (here a set member) is not the option's to read. */
   const size_t old_size = offsetof(anvil_load_options, max_expanded_nodes) + sizeof(uint64_t);
   const size_t with_member = offsetof(anvil_load_options, includes) + sizeof(anvil_include_mode);
   TestBit.is_equal_int((long long)old_size, (long long)offsetof(anvil_load_options, includes), "RI03: appended after the old struct");
   const struct {
      size_t size;
      long long code;
      const char *what;
   } rows[] = {
       {offsetof(anvil_load_options, max_expanded_nodes), 0, "RI03: a size before max_expanded_nodes follows"},
       {old_size, 0, "RI03: an old caller's struct follows includes"},
       {with_member, REFUSED_CODE, "RI03: a size that ends at the member refuses"},
       {sizeof(anvil_load_options), REFUSED_CODE, "RI03: the whole struct, tail padding included, refuses"},
       {sizeof(anvil_load_options) + 64, REFUSED_CODE, "RI03: a larger struct refuses"},
   };
   for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
      anvil_load_options opts;
      memset(&opts, 0xff, sizeof opts); /* the tail padding holds junk */
      opts.size = rows[i].size;
      opts.max_expanded_nodes = 0;
      opts.includes = ANVIL_INCLUDES_REFUSE;
      anvil_document doc = anvil_load_ex(in_dir("main.anvl"), &opts);
      TestBit.is_equal_int(rows[i].code, code_of(doc), rows[i].what);
      anvil_dispose(doc);
   }
}

static void test_ri04_existing_and_missing_are_the_same(void) {
   put("t.anvl", "y := 2;\n");
   put("main.anvl", "include \"t.anvl\";\nx := 1;\n");
   char there[512], gone[512];
   anvil_document doc = anvil_load_ex(in_dir("main.anvl"), &REFUSE);
   describe(doc, there, sizeof there);
   anvil_dispose(doc);
   unlink(in_dir("t.anvl"));
   doc = anvil_load_ex(in_dir("main.anvl"), &REFUSE);
   describe(doc, gone, sizeof gone);
   TestBit.is_equal_int(ANVIL_ERR_HEADER, anvil_get_error(doc), "RI04: a header error");
   anvil_dispose(doc);
   TestBit.is_equal_str(there, gone, "RI04: the same error whether or not the file exists");
   char want[512];
   snprintf(want, sizeof want, "%d 4207 ANVL_ERR_INCLUDE_REFUSED %s [] 1:1", (int)ANVIL_ERR_HEADER, REFUSED_TEXT);
   TestBit.is_equal_str(want, there, "RI04: the whole error");
}

static void test_ri05_buffer_and_file_agree(void) {
   const char *text = "// c\ninclude \"t.anvl\";\nx := 1;\n";
   put("t.anvl", "y := 2;\n");
   put("main.anvl", text);
   char file[512], buffer[512];
   anvil_document doc = anvil_load_ex(in_dir("main.anvl"), &REFUSE);
   describe(doc, file, sizeof file);
   anvil_dispose(doc);
   doc = buffer_with(text, &REFUSE);
   describe(doc, buffer, sizeof buffer);
   anvil_dispose(doc);
   TestBit.is_equal_str(file, buffer, "RI05: anvil_load_buffer_ex refuses as anvil_load_ex does");
   expect_refused(text, 2, 1, "RI05: at the word");
}

static void test_ri06_nothing_after_the_word_is_read(void) {
   const char *texts[] = {"include 'a.anvl';", "include := 1;",        "include \"a.anvl",     "include",
                          "include;",          "include \"a.anvl\"",  "include(",             "include \"\";",
                          "include /* open",   "include \"a\" x := 1;", "include#!aml"};
   for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
      expect_refused(texts[i], 1, 1, texts[i]);
   }
}

static void test_ri07_where_it_is_reported(void) {
   expect_refused("include \"a.anvl\";\ninclude \"b.anvl\";\n", 1, 1, "RI07: the first of several");
   expect_refused("// two\ninclude \"a.anvl\";\ninclude \"b.anvl\";\n", 2, 1, "RI07: after a line comment");
   expect_refused("#!aml\n/* header */\n  include \"a.anvl\";\nx := 1;\n", 3, 3, "RI07: after a shebang, a comment and blanks");
}

static void test_ri08_the_message_holds_no_path(void) {
   anvil_document doc = buffer_with("include \"/etc/very-secret-name\";", &REFUSE);
   TestBit.is_equal_int(REFUSED_CODE, code_of(doc), "RI08: refused");
   char line[512];
   describe(doc, line, sizeof line);
   TestBit.is_true(strstr(line, "secret") == NULL && strstr(line, "etc") == NULL, "RI08: no part of the path");
   anvil_dispose(doc);
}

static void test_ri09_no_file_access(void) {
   put("t.anvl", "y := 2;\n");
   put("plain.anvl", "x := 1;\n");
   put("inc.anvl", "include \"t.anvl\";\n");
   put("self.anvl", "include \"self.anvl\";\n");
   put("dir.anvl", "include \".\";\n");
   char absolute[256];
   snprintf(absolute, sizeof absolute, "include \"%s\";", in_dir("t.anvl"));

   /* the counter does see an include being followed */
   g_file_calls = 0;
   g_counting = true;
   const anvil_load_options follow = {.size = sizeof follow, .includes = ANVIL_INCLUDES_FOLLOW};
   anvil_document doc = buffer_with(absolute, &follow);
   g_counting = false;
   TestBit.is_true(!anvil_has_errors(doc) && g_file_calls > 0, "RI09: the counter sees a followed include");
   anvil_dispose(doc);

   g_file_calls = 0;
   g_counting = true;
   doc = buffer_with(absolute, &REFUSE);
   g_counting = false;
   TestBit.is_equal_int(REFUSED_CODE, code_of(doc), "RI09: refused");
   TestBit.is_equal_int(0, g_file_calls, "RI09: a refused buffer load makes no file call at all");
   anvil_dispose(doc);

   /* a file load reads its own file, and nothing else */
   g_file_calls = 0;
   g_counting = true;
   doc = anvil_load_ex(in_dir("plain.anvl"), &REFUSE);
   g_counting = false;
   int own = g_file_calls;
   TestBit.is_equal_int(0, code_of(doc), "RI09: an include-free file loads");
   anvil_dispose(doc);
   const char *names[] = {"inc.anvl", "self.anvl", "dir.anvl"};
   for (size_t i = 0; i < 3; i++) {
      const char *path = in_dir(names[i]);
      g_file_calls = 0;
      g_counting = true;
      doc = anvil_load_ex(path, &REFUSE);
      g_counting = false;
      TestBit.is_equal_int(REFUSED_CODE, code_of(doc), names[i]);
      TestBit.is_equal_int(own, g_file_calls, "RI09: only the root file is touched");
      anvil_dispose(doc);
   }
}

static void test_ri10_nothing_else_changes(void) {
   expect_error_at(buffer_with("#!nodialect\ninclude \"a\";", &REFUSE), ANVL_ERR_PARSER_INVALID_SHEBANG_DIALECT, 1, 1,
                   "RI10: an earlier fault is reported first");
   expect_error_at(buffer_with("x := 1;\ninclude \"a\";", &REFUSE), ANVL_ERR_INCLUDE_NOT_FIRST, 2, 1, "RI10: a late include is 4201");
   expect_error_at(buffer_with("@[a]\ninclude \"a\";", &REFUSE), ANVL_ERR_INCLUDE_NOT_FIRST, 2, 1, "RI10: after attributes it is 4201");
   expect_error_at(buffer_with("#!amp\ninclude \"a\";", &REFUSE), ANVL_ERR_INCLUDE_AMP_FORBIDDEN, 2, 1, "RI10: AMP is 4202");
   anvil_document doc = buffer_with("/* include \"a\"; */\nincludes := 1;\nx := \"include \\\"a\\\";\";\n", &REFUSE);
   TestBit.is_equal_int(0, code_of(doc), "RI10: the word in a name, a string or a comment loads");
   anvil_dispose(doc);
   doc = buffer_with("", &REFUSE);
   TestBit.is_true(doc != NULL, "RI10: empty text");
   anvil_dispose(doc);
}

static void test_ri11_through_the_vtable(void) {
   put("main.anvl", "include \"t.anvl\";\n");
   anvil_document doc = Anvil.load_ex(in_dir("main.anvl"), &REFUSE);
   TestBit.is_equal_int(REFUSED_CODE, code_of(doc), "RI11: Anvil.load_ex");
   Anvil.dispose(doc);
   doc = Anvil.load_buffer_ex("include \"t.anvl\";", 17, &REFUSE);
   TestBit.is_equal_int(REFUSED_CODE, code_of(doc), "RI11: Anvil.load_buffer_ex");
   Anvil.dispose(doc);
}

static void test_ri12_the_budget_still_works(void) {
   anvil_load_options opts = {.size = sizeof opts, .max_expanded_nodes = 3, .includes = ANVIL_INCLUDES_REFUSE};
   expect_error_at(buffer_with("a := [1, 2, 3];", &opts), ANVL_ERR_RESOLVER_EXPANSION_LIMIT, 1, 1, "RI12: both options together");
   opts.max_expanded_nodes = 100;
   anvil_document doc = buffer_with("a := [1, 2, 3];", &opts);
   TestBit.is_equal_int(0, code_of(doc), "RI12: under the budget it loads");
   anvil_dispose(doc);
}

int main(void) {
   snprintf(g_dir, sizeof g_dir, "/tmp/anvl-refuse-XXXXXX");
   if (!mkdtemp(g_dir)) {
      return 1;
   }
   TestBit.run_ex("RI01_the_code", NULL, test_ri01_the_code, th);
   TestBit.run_ex("RI02_default_follows", NULL, test_ri02_default_follows, th);
   TestBit.run_ex("RI03_the_size_decides", NULL, test_ri03_the_size_decides, th);
   TestBit.run_ex("RI04_existing_and_missing_are_the_same", NULL, test_ri04_existing_and_missing_are_the_same, th);
   TestBit.run_ex("RI05_buffer_and_file_agree", NULL, test_ri05_buffer_and_file_agree, th);
   TestBit.run_ex("RI06_nothing_after_the_word_is_read", NULL, test_ri06_nothing_after_the_word_is_read, th);
   TestBit.run_ex("RI07_where_it_is_reported", NULL, test_ri07_where_it_is_reported, th);
   TestBit.run_ex("RI08_the_message_holds_no_path", NULL, test_ri08_the_message_holds_no_path, th);
   TestBit.run_ex("RI09_no_file_access", NULL, test_ri09_no_file_access, th);
   TestBit.run_ex("RI10_nothing_else_changes", NULL, test_ri10_nothing_else_changes, th);
   TestBit.run_ex("RI11_through_the_vtable", NULL, test_ri11_through_the_vtable, th);
   TestBit.run_ex("RI12_the_budget_still_works", NULL, test_ri12_the_budget_still_works, th);
   const char *names[] = {"t.anvl", "main.anvl", "plain.anvl", "inc.anvl", "self.anvl", "dir.anvl"};
   for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
      unlink(in_dir(names[i]));
   }
   rmdir(g_dir);
   return TestBit.report();
}
