/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_asl_gate.c - the per-load flag that lets a load read AnvilScript  *
 * ---------------------------------------------------------------------- *
 * Author: BadKraft                                                       *
 * File: test/unit/test_asl_gate.c                                        *
 * ---------------------------------------------------------------------- *
 * FR-2612-anvl-asl-001 (option D, slice (a) on main). The boundary         *
 * reader is always compiled; whether a load may read a '#!asl' document  *
 * is the internal flag module_context.allow_script, false by default.    *
 * Nothing public changes. Built in the ordinary unit build, with no      *
 * compile switch.                                                        *
 * ********************************************************************** */

#include "anvil.h"
#include "anvil_flat.h"
#include "types.h"
#include "internal/constants.h"
#include "internal/asl_parser.h"
#include "internal/module.h"
#include "internal/source.h"
#include "internal/source_registry.h"
#include "testbit.h"
#include "std.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
// ----------------
#include "../utilities/debug.h"
#include "../utilities/helpers.h"
#include <sigma/list.h>
#include <sigma/types.h>

static void th(void) {
   (void)reset_context_spec_defaults(NULL);
}

/* Registers a fixture and scans its header with the flag as given. */
static module_document gate_doc(const char *fixture, bool allow, module_context *out_ctx,
                                anvl_result *out_scan, anvl_err_code *out_err) {
   module_document doc = setup_registered_file(fixture, out_ctx);
   if (!doc) {
      return NULL;
   }
   (*out_ctx)->allow_script = allow;
   *out_err = ANVL_ERR_NONE;
   *out_scan = doc_scan_header(doc, out_err);
   if (ANVL_RES_OK == *out_scan) {
      usize size_hint = 0;
      (void)mod_load_includes(*out_ctx, doc, &size_hint, out_err);
      mod_ctx_create_arena(*out_ctx, mod_ctx_arena_size_hint(size_hint), out_err);
   }
   return doc;
}

/* The first statement of a flag-set document that parsed, or NULL after reporting why. */
static anvl_statement first_statement(const char *tag, const char *fixture, module_context *out_ctx) {
   anvl_result scan = ANVL_RES_ERR;
   anvl_err_code err = ANVL_ERR_NONE;
   module_document doc = gate_doc(fixture, true, out_ctx, &scan, &err);
   TestBit.is_not_null(doc, tag);
   if (!doc) {
      return NULL;
   }
   TestBit.is_equal_int(ANVL_RES_OK, scan, tag);
   if (ANVL_RES_OK != scan) {
      return NULL;
   }
   anvl_result res = doc_parse_body(doc, &err);
   TestBit.is_equal_int(ANVL_RES_OK, res, tag);
   anvl_statement stmt = NULL;
   if (ANVL_RES_OK == res) {
      FArray.get(doc->body, 0, sizeof(anvl_statement), (object *)&stmt);
   }
   TestBit.is_not_null(stmt, tag);
   return stmt;
}

/* AG01 - with no flag set, a '#!asl' document is refused with 2012 at header scan. */
static void test_ag01_default_load_refuses_shebang_asl(void) {
   module_context ctx = NULL;
   anvl_result scan = ANVL_RES_OK;
   anvl_err_code err = ANVL_ERR_NONE;
   module_document doc = gate_doc("anvil_err_header_asl_not_supported.anvl", false, &ctx, &scan, &err);
   TestBit.is_not_null(doc, "AG01: document registered");
   if (doc) {
      TestBit.is_equal_int(ANVL_RES_ERR, scan, "AG01: header scan refuses");
      TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, err, "AG01: the code is 2012");
   }
   mod_ctx_dispose(ctx);
}

/* AG02 - the flag set, the same document's header scans clean. */
static void test_ag02_flag_set_reads_shebang_asl(void) {
   module_context ctx = NULL;
   anvl_result scan = ANVL_RES_ERR;
   anvl_err_code err = ANVL_ERR_NONE;
   module_document doc = gate_doc("anvil_err_header_asl_not_supported.anvl", true, &ctx, &scan, &err);
   TestBit.is_not_null(doc, "AG02: document registered");
   if (doc) {
      TestBit.is_equal_int(ANVL_RES_OK, scan, "AG02: header scan accepts '#!asl'");
      TestBit.is_equal_int(ANVL_ERR_NONE, err, "AG02: no error code");
   }
   mod_ctx_dispose(ctx);
}

/* AG03 - flag set: a function statement carries its parameter names. */
static void test_ag03_flag_set_function_carries_params(void) {
   module_context ctx = NULL;
   anvl_statement stmt = first_statement("AG03: reads", "asl_function_decl_params.anvl", &ctx);
   if (stmt && stmt->value) {
      TestBit.is_equal_int(ANVL_STMT_FUNCTION, (long long)stmt->kind, "AG03: kind is ANVL_STMT_FUNCTION");
      TestBit.is_equal_int(3, (long long)List.size(stmt->value->function.params), "AG03: three parameters");
      anvl_asl_param p = NULL;
      List.get(stmt->value->function.params, 2, (object *)&p);
      TestBit.is_true(p && Source.slice_equals(p->name, "c"), "AG03: the third parameter is 'c'");
   }
   mod_ctx_dispose(ctx);
}

/* AG04 - flag set: a parameter's default literal is kept. */
static void test_ag04_flag_set_function_carries_defaults(void) {
   module_context ctx = NULL;
   anvl_statement stmt = first_statement("AG04: reads", "asl_function_decl_default_string.anvl", &ctx);
   if (stmt && stmt->value) {
      anvl_asl_param p = NULL;
      List.get(stmt->value->function.params, 1, (object *)&p);
      TestBit.is_true(p && p->default_value && Source.slice_equals(p->default_value->text, "Hello"),
                      "AG04: 'greeting' defaults to Hello");
   }
   mod_ctx_dispose(ctx);
}

/* AG05 - flag set: the trailing [] marker is kept. */
static void test_ag05_flag_set_function_carries_vararg_marker(void) {
   module_context ctx = NULL;
   anvl_statement stmt = first_statement("AG05: reads", "asl_function_decl_vararg.anvl", &ctx);
   if (stmt && stmt->value) {
      anvl_asl_param p = NULL;
      List.get(stmt->value->function.params, 0, (object *)&p);
      TestBit.is_true(p && p->is_vararg, "AG05: 'args' is the [] parameter array");
   }
   mod_ctx_dispose(ctx);
}

/* AG06 - flag set: the body span is the brace-aware interior. */
static void test_ag06_flag_set_function_carries_body_span(void) {
   module_context ctx = NULL;
   anvl_statement stmt = first_statement("AG06: reads", "asl_function_decl_nested_braces.anvl", &ctx);
   if (stmt && stmt->value) {
      anvl_slice body = anvl_function_body(stmt->value);
      TestBit.is_equal_int(2, (long long)Source.slice_length(body), "AG06: body interior is '{}'");
   }
   mod_ctx_dispose(ctx);
}

/* The body of a non-AnvilScript document that has a '(' where ':=' belongs, read with the flag as given. */
static anvl_err_code body_error(const char *fixture, bool allow) {
   module_context ctx = NULL;
   anvl_result scan = ANVL_RES_ERR;
   anvl_err_code err = ANVL_ERR_NONE;
   module_document doc = gate_doc(fixture, allow, &ctx, &scan, &err);
   anvl_err_code code = ANVL_ERR_NONE;
   if (doc && ANVL_RES_OK == scan) {
      TestBit.is_equal_int(ANVL_RES_ERR, doc_parse_body(doc, &code), "the body is refused");
   }
   mod_ctx_dispose(ctx);
   return code;
}

/* AG07 - default load: a '(' after a name in an AML or AMP document is the generic
 * "expected ':='" error, as it always was; only a load that may read AnvilScript reaches the
 * function-declaration reader (which names the dialect mismatch, 3100). */
static void test_ag07_default_load_reads_no_function_declaration_in_aml(void) {
   TestBit.is_equal_int(ANVL_ERR_PARSER_EXPECTED_ASSIGN, body_error("asl_function_decl_in_aml.anvl", false),
                        "AG07: AML, no flag: expected ':='");
   TestBit.is_equal_int(ANVL_ERR_PARSER_EXPECTED_ASSIGN, body_error("asl_function_decl_in_amp.anvl", false),
                        "AG07: AMP, no flag: expected ':='");
}

/* A '#!asl' value fragment read with the flag as given: the parse result, and the code it recorded. */
static anvl_result fragment_scan(bool allow, anvl_err_code *out_err) {
   static const char text[] = "#!asl\n[1, 2]";
   module_context ctx = NULL;
   module_document doc = NULL;
   anvl_result res = ANVL_RES_ERR;
   *out_err = ANVL_ERR_NONE;
   if (ANVL_RES_OK != mod_ctx_initialize(NULL, &ctx, out_err) || !ctx) {
      return res;
   }
   if (ANVL_RES_OK != doc_initialize(&doc, out_err) || !doc) {
      mod_ctx_dispose(ctx);
      return res;
   }
   if (ANVL_RES_OK != doc_load_source(doc, ANVL_SOURCE_FROM_BUFFER, text, sizeof text - 1, out_err) ||
       ANVL_RES_OK != mod_ctx_register_doc(ctx, doc, "<fragment>", out_err)) {
      doc_dispose(doc);
      mod_ctx_dispose(ctx);
      return res;
   }
   ctx->allow_script = allow;
   if (ANVL_RES_OK == mod_ctx_create_arena(ctx, mod_ctx_arena_size_hint(sizeof text), out_err)) {
      anvl_value value = NULL;
      res = anvl_parse_value_fragment(doc, &value, out_err);
   }
   mod_ctx_dispose(ctx);
   return res;
}

/* AG08 - flag set: a '#!asl' value fragment is read; with no flag it is refused with 2012. */
static void test_ag08_flag_set_reads_a_shebang_asl_fragment(void) {
   anvl_err_code err = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, fragment_scan(true, &err), "AG08: the fragment is read");
   TestBit.is_equal_int(ANVL_RES_ERR, fragment_scan(false, &err), "AG08: no flag: refused");
   TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, err, "AG08: no flag: 2012");
}

/* AG09 - flag set: a shebang-less '.asl' file's header scans clean. */
static void test_ag09_flag_set_reads_a_shebangless_asl_file(void) {
   char dir[] = "/tmp/anvl_asl_gate_XXXXXX";
   char path[128];
   TestBit.is_not_null(mkdtemp(dir), "AG09: temp dir");
   snprintf(path, sizeof path, "%s/a.asl", dir);
   FILE *f = fopen(path, "wb");
   TestBit.is_not_null(f, "AG09: temp file");
   if (!f) {
      rmdir(dir);
      return;
   }
   fputs("name := David;\n", f);
   fclose(f);

   module_context ctx = NULL;
   module_document doc = NULL;
   anvl_err_code err = ANVL_ERR_NONE;
   if (ANVL_RES_OK == mod_ctx_initialize(NULL, &ctx, &err) && ctx && ANVL_RES_OK == doc_initialize(&doc, &err) && doc) {
      if (ANVL_RES_OK == doc_load_source(doc, ANVL_SOURCE_FROM_FILE, path, 0, &err) &&
          ANVL_RES_OK == mod_ctx_register_doc(ctx, doc, path, &err)) {
         ctx->allow_script = true;
         TestBit.is_equal_int(ANVL_RES_OK, doc_scan_header(doc, &err), "AG09: header scan accepts a.asl");
         TestBit.is_equal_int(ANVL_ERR_NONE, err, "AG09: no error code");
      } else {
         doc_dispose(doc);
         TestBit.is_true(false, "AG09: a.asl loads and registers");
      }
   }
   mod_ctx_dispose(ctx);
   unlink(path);
   rmdir(dir);
}

/* AG10 - no library source reads WITH_ASL: each preprocesses the same with no define, -DWITH_ASL=0 (what the
 * downstream builds pass) and -DWITH_ASL=1. The shell prints the files that differ, or a failed preprocessor run. */
static void test_ag10_no_library_source_depends_on_with_asl(void) {
   static const char cmd[] =
       "n=0; for f in ../../src/core/[!_]*.c ../../src/*.c ../../src/schema/*.c ../../src/writer/*.c; do "
       "for d in '' -DWITH_ASL=0 -DWITH_ASL=1; do "
       "out=$(gcc -E -P -std=c2x -I../../include -I/usr/local/include -D_POSIX_C_SOURCE=200809L -DANVL_BUILD=0 $d $f) "
       "|| { echo \"preprocess failed: $f $d\" >&2; n=$((n+1)); continue; }; "
       "if [ -z \"$d\" ]; then base=$out; elif [ \"$out\" != \"$base\" ]; then echo \"differs: $f $d\" >&2; n=$((n+1)); fi; "
       "done; done; [ $n -eq 0 ]";
   TestBit.is_equal_int(0, system(cmd), "AG10: every library source preprocesses the same with and without WITH_ASL");
}

/* Shell helpers for the Makefile tests. `mk` runs make free of the outer make's flags and of any WITH_ASL in the
 * environment; a dry run (-n -B) prints every recipe without running one. */
#define MK_PRELUDE                                                                                                    \
   "mk() { env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL -u MAKEOVERRIDES -u WITH_ASL make --no-print-directory \"$@\" " \
   "2>&1; }; "                                                                                                         \
   "warn='WITH_ASL no longer does anything'; "
/* $out holds a run that was given WITH_ASL, $base one that was not: one warning line, and otherwise the same. */
#define MK_SAME_BUT_ONE_WARNING(what)                                                                                 \
   "n=$(printf '%s\\n' \"$out\" | grep -c \"$warn\"); "                                                              \
   "[ $rc -eq 0 ] || { echo \"" what ": make failed\" >&2; exit 1; }; "                                              \
   "[ \"$n\" = 1 ] || { echo \"" what ": $n warning lines\" >&2; exit 1; }; "                                       \
   "[ \"$(printf '%s\\n' \"$out\" | grep -v \"$warn\")\" = \"$base\" ] || "                                         \
   "{ echo \"" what ": the recipes differ\" >&2; exit 1; }; "

/* AG11 - WITH_ASL on the make command line (downstream builds may pass it) warns once and changes nothing. */
static void test_ag11_with_asl_on_the_make_line_warns_and_changes_nothing(void) {
   static const char cmd[] =
       MK_PRELUDE "cd ../.. || exit 1; base=$(mk -n -B so-release) || exit 1; "
       "for v in 0 1; do out=$(mk -n -B so-release WITH_ASL=$v); rc=$?; " MK_SAME_BUT_ONE_WARNING("command line") "done";
   TestBit.is_equal_int(0, system(cmd), "AG11: WITH_ASL=0 and =1 are accepted with one warning");
}

/* AG12 - the same for WITH_ASL in the environment. */
static void test_ag12_with_asl_in_the_environment_warns_and_changes_nothing(void) {
   static const char cmd[] =
       MK_PRELUDE "cd ../.. || exit 1; base=$(mk -n -B so-release) || exit 1; "
       "out=$(env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL -u MAKEOVERRIDES WITH_ASL=1 "
       "make --no-print-directory -n -B so-release 2>&1); rc=$?; " MK_SAME_BUT_ONE_WARNING("environment");
   TestBit.is_equal_int(0, system(cmd), "AG12: WITH_ASL=1 in the environment is accepted with one warning");
}

/* AG13 - the unit-test Makefile accepts it the same way. */
static void test_ag13_with_asl_on_the_unit_make_line_warns(void) {
   static const char cmd[] =
       MK_PRELUDE "base=$(mk -n clean) || exit 1; out=$(mk -n clean WITH_ASL=1); rc=$?; "
       MK_SAME_BUT_ONE_WARNING("test/unit");
   TestBit.is_equal_int(0, system(cmd), "AG13: WITH_ASL=1 is accepted with one warning");
}

/* AG14 - the plain library build passes no WITH_ASL define and does not compile the engine's body parser. */
static void test_ag14_the_library_build_has_no_switch_and_no_body_parser(void) {
   static const char cmd[] =
       MK_PRELUDE "cd ../.. || exit 1; base=$(mk -n -B so-release) || exit 1; "
       "! printf '%s\\n' \"$base\" | grep -q 'WITH_ASL\\|asl_body_parser' && "
       "printf '%s\\n' \"$base\" | grep -q 'src/core/asl_parser.c'";
   TestBit.is_equal_int(0, system(cmd), "AG14: no -DWITH_ASL, no body parser, the boundary reader is compiled");
}

/* ----------------------------------------------------------------------- *
 * The library dialect, '#!anvs' and '.anvs' (FR-2612-anvl-asl-013)        *
 * ----------------------------------------------------------------------- */
#define ASL_SHEBANG_TEXT                                                                                              \
   "Document declares '#!asl' but this build of Anvil Native was compiled without AnvilScript support (WITH_ASL=0)"
#define ASL_EXT_TEXT                                                                                                  \
   "Document is AnvilScript by its '.asl' extension, but this build of Anvil Native was compiled without "            \
   "AnvilScript support (WITH_ASL=0)"
#define LIB_SHEBANG_TEXT                                                                                              \
   "Document declares '#!anvs', an AnvilScript library, but this build of Anvil Native has no AnvilScript support"
#define LIB_EXT_TEXT                                                                                                  \
   "Document is an AnvilScript library by its '.anvs' extension, but this build of Anvil Native has no "              \
   "AnvilScript support"

/* What a public load or fragment reported: "ok", or "code line:column message". */
static const char *outcome(anvil_document doc) {
   static char out[400];
   if (doc && !anvil_has_errors(doc)) {
      snprintf(out, sizeof out, "ok");
   } else if (doc) {
      anvil_error e = anvil_document_get_error(doc);
      char message[300] = "";
      anvil_error_get_message(e, message, sizeof message);
      snprintf(out, sizeof out, "%d %zu:%zu %s", (int)anvil_error_get_code(e), anvil_error_get_line(e),
               anvil_error_get_column(e), message);
   } else {
      snprintf(out, sizeof out, "no handle");
   }
   anvil_dispose(doc);
   return out;
}

static void expect_text(const char *text, const char *expected, const char *what) {
   TestBit.is_equal_str(expected, outcome(anvil_load_buffer(text, strlen(text))), what);
}

/* The dialect the source loader gives a text or a file. */
static anvl_dialect dialect_of(anvl_source_origin origin, const char *source) {
   module_document doc = NULL;
   anvl_err_code err = ANVL_ERR_NONE;
   anvl_dialect dialect = ANVL_DIALECT_ERROR;
   if (ANVL_RES_OK != doc_initialize(&doc, &err) || !doc) {
      return dialect;
   }
   if (ANVL_RES_OK == doc_load_source(doc, origin, source, strlen(source), &err)) {
      dialect = Source.dialect(doc->source);
   }
   doc_dispose(doc);
   return dialect;
}

/* Writes dir/name. */
static bool put_file(const char *dir, const char *name, const char *text) {
   char path[160];
   snprintf(path, sizeof path, "%s/%s", dir, name);
   FILE *f = fopen(path, "wb");
   if (!f) {
      return false;
   }
   bool written = fputs(text, f) >= 0;
   return 0 == fclose(f) && written;
}

static const char *file_outcome(const char *dir, const char *name) {
   char path[160];
   snprintf(path, sizeof path, "%s/%s", dir, name);
   return outcome(anvil_load(path));
}

static void drop_file(const char *dir, const char *name) {
   char path[160];
   snprintf(path, sizeof path, "%s/%s", dir, name);
   unlink(path);
}

/* A '#!anvs' or '.anvs' load with allow_script set: the header scan's result and code. */
static anvl_result flagged_scan(anvl_source_origin origin, const char *source, const char *path,
                                anvl_err_code *out_err) {
   module_context ctx = NULL;
   module_document doc = NULL;
   anvl_result res = ANVL_RES_OK;
   *out_err = ANVL_ERR_NONE;
   if (ANVL_RES_OK == mod_ctx_initialize(NULL, &ctx, out_err) && ctx && ANVL_RES_OK == doc_initialize(&doc, out_err) &&
       doc) {
      if (ANVL_RES_OK == doc_load_source(doc, origin, source, strlen(source), out_err) &&
          ANVL_RES_OK == mod_ctx_register_doc(ctx, doc, path, out_err)) {
         ctx->allow_script = true;
         res = doc_scan_header(doc, out_err);
      } else {
         doc_dispose(doc);
      }
   }
   mod_ctx_dispose(ctx);
   return res;
}

/* AG15 - '#!anvs' and an LF: 2012 at 2:1 with its own message, dialect ASL; '#!asl' keeps its message. */
static void test_ag15_shebang_anvs_is_refused_with_2012(void) {
   expect_text("#!anvs\nf() => {};\n", "2012 2:1 " LIB_SHEBANG_TEXT, "AG15: '#!anvs' and an LF");
   expect_text("\n  #!anvs\n", "2012 3:1 " LIB_SHEBANG_TEXT, "AG15: after blank space");
   expect_text("#!asl\nx := 1;\n", "2012 2:1 " ASL_SHEBANG_TEXT, "AG15: the '#!asl' message is unchanged");
   TestBit.is_equal_int(ANVL_DIALECT_ASL, dialect_of(ANVL_SOURCE_FROM_BUFFER, "#!anvs\n"), "AG15: dialect ASL");
}

/* AG16 - nothing need follow the four bytes: 2012 at 1:7; '#!anv', '#!anvl' and '#!ANVS' stay 2011. */
static void test_ag16_shebang_anvs_needs_nothing_after_it(void) {
   static const char *const no_dialect =
       "2011 1:1 Shebang dialect not recognized (must be #!aml, #!amp, or #!asl)";
   expect_text("#!anvsx := 1;\n", "2012 1:7 " LIB_SHEBANG_TEXT, "AG16: a statement directly after");
   expect_text("#!anvs\r\nx := 1;\n", "2012 1:7 " LIB_SHEBANG_TEXT, "AG16: CR LF");
   expect_text("#!anvs", "2012 1:7 " LIB_SHEBANG_TEXT, "AG16: the end of the input");
   expect_text("#!anv", no_dialect, "AG16: '#!anv' at the end");
   expect_text("#!anv\nx := 1;\n", no_dialect, "AG16: '#!anv'");
   expect_text("#!anvl\nx := 1;\n", no_dialect, "AG16: '#!anvl'");
   expect_text("#!ANVS\nx := 1;\n", no_dialect, "AG16: upper case");
}

/* AG17 - a shebang-less '.anvs' file is 2012 at 1:1, before any other header check; '.ANVS' and a shebang decide
 * otherwise. */
static void test_ag17_anvs_extension_is_refused_with_2012(void) {
   char dir[] = "/tmp/anvl_asl_gate_XXXXXX";
   TestBit.is_not_null(mkdtemp(dir), "AG17: temp dir");
   TestBit.is_true(put_file(dir, "a.anvs", "x := 1;\n") && put_file(dir, "b.anvs", "/*c*/#!aml\nx := 1;\n") &&
                       put_file(dir, "c.anvs", "#!aml\nx := 1;\n") && put_file(dir, "d.ANVS", "x := 1;\n") &&
                       put_file(dir, "e.asl", "x := 1;\n"),
                   "AG17: files");
   TestBit.is_equal_str("2012 1:1 " LIB_EXT_TEXT, file_outcome(dir, "a.anvs"), "AG17: '.anvs'");
   TestBit.is_equal_str("2012 1:1 " LIB_EXT_TEXT, file_outcome(dir, "b.anvs"), "AG17: a comment, then '#!aml'");
   TestBit.is_equal_str("ok", file_outcome(dir, "c.anvs"), "AG17: '#!aml' beats the extension");
   TestBit.is_equal_str("ok", file_outcome(dir, "d.ANVS"), "AG17: '.ANVS' is AML");
   TestBit.is_equal_str("2012 1:1 " ASL_EXT_TEXT, file_outcome(dir, "e.asl"), "AG17: the '.asl' message is unchanged");
   char path[160];
   snprintf(path, sizeof path, "%s/a.anvs", dir);
   TestBit.is_equal_int(ANVL_DIALECT_ASL, dialect_of(ANVL_SOURCE_FROM_FILE, path), "AG17: dialect ASL");
   const char *names[] = {"a.anvs", "b.anvs", "c.anvs", "d.ANVS", "e.asl"};
   for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
      drop_file(dir, names[i]);
   }
   rmdir(dir);
}

/* AG18 - an included '.anvs' file, or one with '#!anvs', is 2012 in that file. */
static void test_ag18_an_included_library_is_refused_with_2012(void) {
   char dir[] = "/tmp/anvl_asl_gate_XXXXXX";
   TestBit.is_not_null(mkdtemp(dir), "AG18: temp dir");
   TestBit.is_true(put_file(dir, "a.anvs", "f() => {};\n") && put_file(dir, "b.anvl", "#!anvs\n") &&
                       put_file(dir, "m.anvl", "include \"a.anvs\";\n") &&
                       put_file(dir, "n.anvl", "include \"b.anvl\";\n"),
                   "AG18: files");
   TestBit.is_equal_str("2012 1:1 " LIB_EXT_TEXT, file_outcome(dir, "m.anvl"), "AG18: by extension");
   TestBit.is_equal_str("2012 2:1 " LIB_SHEBANG_TEXT, file_outcome(dir, "n.anvl"), "AG18: by shebang");
   const char *names[] = {"a.anvs", "b.anvl", "m.anvl", "n.anvl"};
   for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
      drop_file(dir, names[i]);
   }
   rmdir(dir);
}

/* AG19 - the allow_script flag does not open a library: main reads none. */
static void test_ag19_flag_set_still_refuses_a_library(void) {
   anvl_err_code err = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_ERR, flagged_scan(ANVL_SOURCE_FROM_BUFFER, "#!anvs\n", "<buffer>", &err),
                        "AG19: '#!anvs' refused");
   TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, err, "AG19: '#!anvs' is 2012");
   char dir[] = "/tmp/anvl_asl_gate_XXXXXX";
   char path[160];
   TestBit.is_not_null(mkdtemp(dir), "AG19: temp dir");
   snprintf(path, sizeof path, "%s/a.anvs", dir);
   TestBit.is_true(put_file(dir, "a.anvs", "x := 1;\n"), "AG19: file");
   TestBit.is_equal_int(ANVL_RES_ERR, flagged_scan(ANVL_SOURCE_FROM_FILE, path, path, &err), "AG19: '.anvs' refused");
   TestBit.is_equal_int(ANVL_ERR_HEADER_ASL_NOT_SUPPORTED, err, "AG19: '.anvs' is 2012");
   drop_file(dir, "a.anvs");
   rmdir(dir);
}

/* AG20 - a '#!anvs' value fragment is 2012 as a document is, with the flag or without. */
static void test_ag20_a_library_fragment_is_refused_with_2012(void) {
   static const char text[] = "#!anvs\n[1, 2]";
   TestBit.is_equal_str("2012 2:1 " LIB_SHEBANG_TEXT, outcome(anvil_parse_value_fragment(text, sizeof text - 1)),
                        "AG20: the fragment");
}

int main(void) {
   TestBit.run_ex("AG01_default_load_refuses_shebang_asl", NULL, test_ag01_default_load_refuses_shebang_asl, th);
   TestBit.run_ex("AG02_flag_set_reads_shebang_asl", NULL, test_ag02_flag_set_reads_shebang_asl, th);
   TestBit.run_ex("AG03_flag_set_function_carries_params", NULL, test_ag03_flag_set_function_carries_params, th);
   TestBit.run_ex("AG04_flag_set_function_carries_defaults", NULL, test_ag04_flag_set_function_carries_defaults, th);
   TestBit.run_ex("AG05_flag_set_function_carries_vararg_marker", NULL,
                  test_ag05_flag_set_function_carries_vararg_marker, th);
   TestBit.run_ex("AG06_flag_set_function_carries_body_span", NULL, test_ag06_flag_set_function_carries_body_span, th);
   TestBit.run_ex("AG07_default_load_reads_no_function_declaration_in_aml", NULL,
                  test_ag07_default_load_reads_no_function_declaration_in_aml, th);
   TestBit.run_ex("AG08_flag_set_reads_a_shebang_asl_fragment", NULL, test_ag08_flag_set_reads_a_shebang_asl_fragment, th);
   TestBit.run_ex("AG09_flag_set_reads_a_shebangless_asl_file", NULL, test_ag09_flag_set_reads_a_shebangless_asl_file, th);
   TestBit.run_ex("AG10_no_library_source_depends_on_with_asl", NULL, test_ag10_no_library_source_depends_on_with_asl, th);
   TestBit.run_ex("AG11_with_asl_on_the_make_line_warns_and_changes_nothing", NULL, test_ag11_with_asl_on_the_make_line_warns_and_changes_nothing, th);
   TestBit.run_ex("AG12_with_asl_in_the_environment_warns_and_changes_nothing", NULL, test_ag12_with_asl_in_the_environment_warns_and_changes_nothing, th);
   TestBit.run_ex("AG13_with_asl_on_the_unit_make_line_warns", NULL, test_ag13_with_asl_on_the_unit_make_line_warns, th);
   TestBit.run_ex("AG14_the_library_build_has_no_switch_and_no_body_parser", NULL, test_ag14_the_library_build_has_no_switch_and_no_body_parser, th);
   TestBit.run_ex("AG15_shebang_anvs_is_refused_with_2012", NULL, test_ag15_shebang_anvs_is_refused_with_2012, th);
   TestBit.run_ex("AG16_shebang_anvs_needs_nothing_after_it", NULL, test_ag16_shebang_anvs_needs_nothing_after_it, th);
   TestBit.run_ex("AG17_anvs_extension_is_refused_with_2012", NULL, test_ag17_anvs_extension_is_refused_with_2012, th);
   TestBit.run_ex("AG18_an_included_library_is_refused_with_2012", NULL, test_ag18_an_included_library_is_refused_with_2012, th);
   TestBit.run_ex("AG19_flag_set_still_refuses_a_library", NULL, test_ag19_flag_set_still_refuses_a_library, th);
   TestBit.run_ex("AG20_a_library_fragment_is_refused_with_2012", NULL, test_ag20_a_library_fragment_is_refused_with_2012, th);
   return TestBit.report();
}
