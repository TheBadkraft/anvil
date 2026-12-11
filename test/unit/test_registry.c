/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_registry.c - Unit tests for the context-scoped source registry    *
 * ---------------------------------------------------------------------- *
 * Author: BadKraft                                                       *
 * File: test/unit/test_registry.c                                        *
 * ********************************************************************** */

#include "anvil.h"
#include "types.h"
#include "internal/constants.h"
#include "internal/module.h"
#include "internal/source.h"
#include "internal/source_registry.h"
#include "testbit.h"
#include "std.h"
// ----------------
#include "../utilities/debug.h"
#include <sigma/list.h>
#include <sigma/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The registry is scoped to one module_context (BR-2610-anvl-registry-001): these tests build their
 * own contexts, and two contexts never see each other's documents. */

// A stub document whose source holds `text`, not yet registered anywhere.
static module_document make_doc(const char *text) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   module_document doc = Debug.stub_doc(NULL);
   Source.create(&doc->source, &err_code);
   Source.from_buffer(&doc->source, text, strlen(text), &err_code);
   return doc;
}

static module_context make_ctx(void) {
   module_context ctx = NULL;
   anvl_err_code err_code = ANVL_ERR_NONE;
   mod_ctx_initialize(NULL, &ctx, &err_code);
   return ctx;
}

/* REG00 - a fresh context's registry starts empty */
static void test_reg00_registry_starts_empty(void) {
   module_context ctx = make_ctx();
   TestBit.is_not_null(ctx, "REG00: context created");
   TestBit.is_equal_int(0, (long long)Registry.count(ctx), "REG00: registry count is 0 at start");
   TestBit.is_equal_int(0, (long long)Registry.count(NULL), "REG00: count(NULL) is 0");
   Debug.dispose_ctx(ctx);
}

/* REG01 - add a document; its source points back at it */
static void test_reg01_add_and_find(void) {
   module_context ctx = make_ctx();
   module_document doc = make_doc("name := test\n");
   uint64_t hash = Source.hash(doc->source);
   TestBit.is_true(hash != 0, "REG01: source hash is non-zero");
   TestBit.is_true(doc->source->owner == NULL, "REG01: no owner before registration");

   anvl_err_code err_code = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(ctx, doc, &err_code), "REG01: add returns OK");
   TestBit.is_equal_int(1, (long long)Registry.count(ctx), "REG01: count is 1 after add");
   TestBit.is_true(doc->source->owner == doc, "REG01: the source's owner is its document");

   Registry.remove(ctx, doc);
   Debug.dispose_doc(doc);
   Debug.dispose_ctx(ctx);
}

/* REG02 - find on an unknown file identity, or with no context, returns NULL */
static void test_reg02_find_unknown_returns_null(void) {
   module_context ctx = make_ctx();
   TestBit.is_null(Registry.find(ctx, UINT64_MAX, UINT64_MAX), "REG02: unknown identity returns NULL");
   TestBit.is_null(Registry.find(ctx, 5, 0), "REG02: inode 0 (no file identity) returns NULL");
   TestBit.is_null(Registry.find(NULL, 1, 1), "REG02: no context returns NULL");
   Debug.dispose_ctx(ctx);
}

/* REG03 - identical content is NOT identity: two distinct documents (two buffers) both register, and
 * each keeps its own source owner (BR-2611-anvl-include-002) */
static void test_reg03_identical_content_registers_both(void) {
   module_context ctx = make_ctx();
   module_document doc1 = make_doc("name := test\n");
   module_document doc2 = make_doc("name := test\n");
   TestBit.is_equal_int((long long)Source.hash(doc1->source), (long long)Source.hash(doc2->source),
                        "REG03: identical buffers have identical hashes");
   anvl_err_code err_code = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(ctx, doc1, &err_code), "REG03: first add succeeds");
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(ctx, doc2, &err_code),
                        "REG03: the second, with the same bytes, registers too");
   TestBit.is_true(doc2->source->owner == doc2 && doc1->source->owner == doc1,
                   "REG03: each source points at its own document");
   TestBit.is_equal_int(2, (long long)Registry.count(ctx), "REG03: two registrations");
   Registry.remove(ctx, doc1);
   TestBit.is_true(doc2->source->owner == doc2 && Registry.count(ctx) == 1,
                   "REG03: removing one leaves the other registered");
   Registry.remove(ctx, doc2);
   Debug.dispose_doc(doc1);
   Debug.dispose_doc(doc2);
   Debug.dispose_ctx(ctx);
}

/* REG04 - the SAME hash in two different contexts is fine, and they never see each other */
static void test_reg04_contexts_are_independent(void) {
   module_context a = make_ctx(), b = make_ctx();
   module_document da = make_doc("name := test\n");
   module_document db = make_doc("name := test\n");
   anvl_err_code err_code = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(a, da, &err_code), "REG04: add to context A");
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(b, db, &err_code),
                        "REG04: identical content added to context B succeeds");
   TestBit.is_true(Registry.count(a) == 1 && Registry.count(b) == 1, "REG04: each context counts its own");
   TestBit.is_true(da->source->owner == da && db->source->owner == db,
                   "REG04: each source points at its own document");
   Registry.remove(a, da);
   TestBit.is_true(Registry.count(a) == 0, "REG04: removing from A unregisters it there");
   TestBit.is_true(Registry.count(b) == 1 && db->source->owner == db,
                   "REG04: and leaves B's registration untouched");
   Registry.remove(b, db);
   Debug.dispose_doc(da);
   Debug.dispose_doc(db);
   Debug.dispose_ctx(a);
   Debug.dispose_ctx(b);
}

/* REG05 - remove unregisters the document and clears its source's owner */
static void test_reg05_remove_unregisters(void) {
   module_context ctx = make_ctx();
   module_document doc = make_doc("name := test\n");
   anvl_err_code err_code = ANVL_ERR_NONE;
   Registry.add(ctx, doc, &err_code);
   TestBit.is_equal_int(1, (long long)Registry.count(ctx), "REG05: count is 1 before remove");
   Registry.remove(ctx, doc);
   TestBit.is_equal_int(0, (long long)Registry.count(ctx), "REG05: count is 0 after remove");
   TestBit.is_null(doc->source->owner, "REG05: and its source has no owner any more");
   Registry.remove(ctx, doc); // removing something absent is a no-op
   Registry.remove(NULL, doc);
   Registry.remove(ctx, NULL);
   Debug.dispose_doc(doc);
   Debug.dispose_ctx(ctx);
}

/* REG06 - add rejects a NULL context/document and a source without a hash */
static void test_reg06_add_rejects_invalid(void) {
   module_context ctx = make_ctx();
   anvl_err_code err_code = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_ERR, Registry.add(ctx, NULL, &err_code), "REG06: NULL document");
   TestBit.is_equal_int(ANVL_ERR_INVALID_ARGUMENT, err_code, "REG06: INVALID_ARGUMENT for NULL doc");
   module_document doc = Debug.stub_doc(NULL);
   TestBit.is_equal_int(ANVL_RES_ERR, Registry.add(ctx, doc, &err_code),
                        "REG06: a document without a source fails");
   module_document ok = make_doc("name := test\n");
   TestBit.is_equal_int(ANVL_RES_ERR, Registry.add(NULL, ok, &err_code), "REG06: NULL context fails");
   Debug.dispose_doc(doc);
   Debug.dispose_doc(ok);
   Debug.dispose_ctx(ctx);
}

/* REG07 - clear unregisters everything in a context and clears the owners */
static void test_reg07_clear_empties_registry(void) {
   module_context ctx = make_ctx();
   module_document doc = make_doc("name := test\n");
   anvl_err_code err_code = ANVL_ERR_NONE;
   Registry.add(ctx, doc, &err_code);
   List.append(ctx->docs, doc);
   TestBit.is_equal_int(1, (long long)Registry.count(ctx), "REG07: count is 1 before clear");
   Registry.clear(ctx);
   TestBit.is_equal_int(0, (long long)Registry.count(ctx), "REG07: count is 0 after clear");
   TestBit.is_null(doc->source->owner, "REG07: the owner is cleared");
   Registry.clear(ctx); // idempotent
   List.remove(ctx->docs, 0);
   Debug.dispose_doc(doc);
   Debug.dispose_ctx(ctx);
}

/* REG08 - the dedicated code has a real message and name */
static void test_reg08_already_loaded_code_has_message(void) {
   const char *msg = anvl_error_code_message(ANVL_ERR_SOURCE_ALREADY_LOADED);
   TestBit.is_true(strcmp(msg, "Unknown error") != 0 && strstr(msg, "identical") != NULL,
                   "REG08: the message says an identical document is already loaded");
   const char *name = anvl_error_code_name(ANVL_ERR_SOURCE_ALREADY_LOADED);
   TestBit.is_true(strcmp(name, "ANVL_ERR_SOURCE_ALREADY_LOADED") == 0, "REG08: and it has a name");
}

/* REG09 - a source with no owner (never registered, or unregistered) is handled cleanly by every
 * Source function that used to ask the registry: false / error / NULL, never a crash. This is what
 * "Registry.find returned NULL" meant before the back-pointer. */
static void test_reg09_ownerless_source_is_handled_cleanly(void) {
   module_context ctx = make_ctx();
   module_document doc = make_doc("name := test\n");
   anvl_err_code err_code = ANVL_ERR_NONE;
   Registry.add(ctx, doc, &err_code);
   doc->context = ctx; // mod_ctx_register_doc does this; the facade alone only registers
   mod_ctx_create_arena(ctx, 4096, &err_code);

   // Registered: everything works.
   TestBit.is_true(Source.get_arena(doc->source, &err_code) != NULL, "REG09: arena while registered");
   TestBit.is_equal_int(ANVL_RES_OK,
                        Source.set_error(doc->source, ANVL_ERR_PARSER_UNEXPECTED_TOKEN, 1, 1, NULL, &err_code),
                        "REG09: set_error while registered");
   TestBit.is_true(Source.has_errors(doc->source), "REG09: has_errors while registered");

   // Unregistered with the source still alive: the same calls fail cleanly.
   Registry.remove(ctx, doc);
   err_code = ANVL_ERR_NONE;
   TestBit.is_false(Source.has_errors(doc->source), "REG09: has_errors is false without an owner");
   TestBit.is_equal_int(ANVL_RES_ERR,
                        Source.set_error(doc->source, ANVL_ERR_PARSER_UNEXPECTED_CHAR, 1, 1, NULL, &err_code),
                        "REG09: set_error fails without an owner");
   TestBit.is_true(err_code != ANVL_ERR_NONE, "REG09: with an error code");
   TestBit.is_null(Source.get_arena(doc->source, &err_code), "REG09: no arena without an owner");
   TestBit.is_null(Source.new_node(doc->source, ANVL_NODE_VALUE, &err_code),
                   "REG09: no node without an owner");
   TestBit.is_false(Source.has_errors(NULL), "REG09: NULL source");

   Debug.dispose_doc(doc);
   Debug.dispose_ctx(ctx);
}

// 1 when the header file holds a line containing every one of the (NULL-terminated) fragments.
static bool public_header_has(const char *const *needles) {
   FILE *f = fopen("../../include/anvil_error_codes.h", "rb");
   if (!f) {
      return false;
   }
   char line[256];
   bool all = true;
   for (size_t i = 0; needles[i]; i++) {
      bool found = false;
      rewind(f);
      while (fgets(line, sizeof line, f)) {
         if (strstr(line, needles[i])) {
            found = true;
            break;
         }
      }
      all = all && found;
   }
   fclose(f);
   return all;
}

static bool errors_h_defines_the_enum(void) {
   FILE *f = fopen("../../include/errors.h", "rb");
   char line[256];
   bool found = false;
   while (f && fgets(line, sizeof line, f)) {
      if (strstr(line, "} anvl_err_code;")) {
         found = true;
      }
   }
   if (f) {
      fclose(f);
   }
   return found;
}

/* REG10 (BR-2610-anvl-errors-001) - the message and name tables are COMPLETE: every anvl_err_code
 * declared in anvil_error_codes.h has a specific message and a name. The errors analogue of VT11: the codes are
 * read from the header, so a code added without a table entry fails here. */
static void test_reg10_error_tables_are_complete(void) {
   FILE *f = fopen("../../include/anvil_error_codes.h", "rb");
   TestBit.is_not_null(f, "REG10: anvil_error_codes.h readable");
   if (!f) {
      return;
   }
   char line[256];
   int checked = 0;
   while (fgets(line, sizeof(line), f)) {
      char name[96];
      unsigned long value;
      const char *p = strstr(line, "ANVL_ERR_");
      if (p && sscanf(p, "%95[A-Z0-9_] = %lu", name, &value) == 2) {
         const char *msg = anvl_error_code_message((anvl_err_code)value);
         const char *nm = anvl_error_code_name((anvl_err_code)value);
         bool ok = msg && *msg && strcmp(msg, "Unknown error") != 0 && nm &&
                   strcmp(nm, "ANVL_ERR_UNKNOWN") != 0 && strncmp(nm, "ANVL_ERR_", 9) == 0;
         if (!ok) {
            printf("    REG10: %s (%lu) has no message (\"%s\") or name (\"%s\")\n", name, value,
                   msg ? msg : "(null)", nm ? nm : "(null)");
         }
         TestBit.is_true(ok, name);
         checked++;
      }
   }
   fclose(f);
   TestBit.is_true(checked > 90, "REG10: the header scan found the whole enum");
   TestBit.is_true(strcmp(anvl_error_code_message((anvl_err_code)123456), "Unknown error") == 0,
                   "REG10: a genuinely unknown code still reads \"Unknown error\" (defensive)");
}

/* REG11 - every code's name string is its enum identifier, spelled exactly (BR-2610-anvl-errors-002). */
static void test_reg11_error_names_are_the_identifiers(void) {
   FILE *f = fopen("../../include/anvil_error_codes.h", "rb");
   TestBit.is_not_null(f, "REG11: anvil_error_codes.h readable");
   if (!f) {
      return;
   }
   char line[256];
   int checked = 0;
   while (fgets(line, sizeof(line), f)) {
      char name[96];
      unsigned long value;
      const char *p = strstr(line, "ANVL_ERR_");
      if (p && sscanf(p, "%95[A-Z0-9_] = %lu", name, &value) == 2) {
         const char *nm = anvl_error_code_name((anvl_err_code)value);
         bool ok = nm && strcmp(nm, name) == 0;
         if (!ok) {
            printf("    REG11: %s (%lu) is named \"%s\"\n", name, value, nm ? nm : "(null)");
         }
         TestBit.is_true(ok, name);
         checked++;
      }
   }
   fclose(f);
   TestBit.is_true(checked > 90, "REG11: the header scan found the whole enum");
}

/* REG12 to REG17 (FR-2611-anvl-errors-002) - the codes are public ABI: include/anvil_error_codes.h is the one
 * definition of anvl_err_code. The enum moves there in parts; each part has its test. */
static void test_reg12_public_header_has_the_first_codes(void) {
   const char *const needles[] = {"ANVL_ERR_NONE = 0", "ANVL_ERR_IO_FILE_NOT_FOUND = 1002",
                                  "ANVL_ERR_PARSER_UNEXPECTED_TOKEN = 3100", NULL};
   TestBit.is_true(public_header_has(needles), "REG12: codes 0 to 3100 are in the public header");
}

static void test_reg13_public_header_has_the_semantic_and_resolver_codes(void) {
   const char *const needles[] = {"ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT = 4001", "ANVL_ERR_PARSER_NESTED_BASE = 4022",
                                  "ANVL_ERR_RESOLVER_REFERENCE_CYCLE = 4054", NULL};
   TestBit.is_true(public_header_has(needles), "REG13: codes 4001 to 4054 are in the public header");
}

static void test_reg14_public_header_has_the_vars_include_and_schema_codes(void) {
   const char *const needles[] = {"ANVL_ERR_VARS_BLOCK_ALREADY_DEFINED = 4101", "ANVL_ERR_INCLUDE_CYCLIC = 4206",
                                  "ANVL_ERR_SCHEMA_ATTR_MISSING = 4601", "ANVL_ERR_ASL_UNTERMINATED_BODY = 4703", NULL};
   TestBit.is_true(public_header_has(needles), "REG14: codes 4101 to 4703 are in the public header");
}

static void test_reg15_public_header_has_the_lexer_and_generic_codes(void) {
   const char *const needles[] = {"ANVL_ERR_PARSER_UNEXPECTED_CHAR = 5001", "ANVL_ERR_ASL_NESTING_TOO_DEEP = 5106",
                                  "ANVL_ERR_MEMORY_ALLOC_FAILED = 7001", "ANVL_ERR_NOT_IMPLEMENTED = 9999", NULL};
   TestBit.is_true(public_header_has(needles), "REG15: codes 5001 to 9999 are in the public header");
}

static void test_reg16_public_header_declares_the_type(void) {
   const char *const needles[] = {"typedef enum {", "} anvl_err_code;", NULL};
   TestBit.is_true(public_header_has(needles), "REG16: the public header declares anvl_err_code");
}

static void test_reg17_errors_h_does_not_define_the_enum(void) {
   TestBit.is_true(!errors_h_defines_the_enum(), "REG17: errors.h has no second definition of anvl_err_code");
}

/* REG18 - a file is found by its (st_dev, st_ino); the content plays no part */
static void test_reg18_file_identity_is_found(void) {
   module_context ctx = make_ctx();
   module_document doc = make_doc("name := test\n");
   doc->file.dev = 7;
   doc->file.ino = 42;
   anvl_err_code err_code = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(ctx, doc, &err_code), "REG18: add a file document");
   TestBit.is_true(Registry.find(ctx, 7, 42) == doc, "REG18: found by (dev, ino)");
   TestBit.is_null(Registry.find(ctx, 7, 43), "REG18: another inode is another file");
   TestBit.is_null(Registry.find(ctx, 8, 42), "REG18: another device is another file");
   Registry.remove(ctx, doc);
   TestBit.is_null(Registry.find(ctx, 7, 42), "REG18: gone after remove");
   Debug.dispose_doc(doc);
   Debug.dispose_ctx(ctx);
}

/* REG19 - two files with identical bytes are two documents; one file twice is refused */
static void test_reg19_same_file_refused_identical_bytes_not(void) {
   module_context ctx = make_ctx();
   module_document d1 = make_doc("name := test\n");
   module_document d2 = make_doc("name := test\n");
   module_document again = make_doc("other := 1;\n"); // other bytes, but the same file as d1
   d1->file.dev = d2->file.dev = again->file.dev = 7;
   d1->file.ino = 42;
   d2->file.ino = 43;
   again->file.ino = 42;
   anvl_err_code err_code = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(ctx, d1, &err_code), "REG19: first file");
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(ctx, d2, &err_code),
                        "REG19: a second file with identical bytes registers");
   TestBit.is_true(Registry.find(ctx, 7, 42) == d1 && Registry.find(ctx, 7, 43) == d2,
                   "REG19: each file finds its own document");
   TestBit.is_equal_int(ANVL_RES_ERR, Registry.add(ctx, again, &err_code),
                        "REG19: the same file again is refused");
   TestBit.is_equal_int(ANVL_ERR_SOURCE_ALREADY_LOADED, err_code, "REG19: with the already-loaded code");
   TestBit.is_true(again->source->owner == NULL && d1->source->owner == d1, "REG19: the owner stays");
   Registry.remove(ctx, again); // not the registered document: must not unregister d1
   TestBit.is_true(Registry.find(ctx, 7, 42) == d1, "REG19: removing the loser leaves the winner");
   Registry.remove(ctx, d1);
   Registry.remove(ctx, d2);
   Debug.dispose_doc(d1);
   Debug.dispose_doc(d2);
   Debug.dispose_doc(again);
   Debug.dispose_ctx(ctx);
}

/* REG20 - the same buffer (one document) registered twice is refused */
static void test_reg20_same_document_twice_refused(void) {
   module_context ctx = make_ctx();
   module_document doc = make_doc("name := test\n");
   anvl_err_code err_code = ANVL_ERR_NONE;
   TestBit.is_equal_int(ANVL_RES_OK, Registry.add(ctx, doc, &err_code), "REG20: first add");
   TestBit.is_equal_int(ANVL_RES_ERR, Registry.add(ctx, doc, &err_code), "REG20: the same document again fails");
   TestBit.is_equal_int(ANVL_ERR_SOURCE_ALREADY_LOADED, err_code, "REG20: with the already-loaded code");
   TestBit.is_equal_int(1, (long long)Registry.count(ctx), "REG20: still one registration");
   Registry.remove(ctx, doc);
   Debug.dispose_doc(doc);
   Debug.dispose_ctx(ctx);
}

int main(void) {
   TestBit.run_ex("REG00_registry_starts_empty", NULL, test_reg00_registry_starts_empty, NULL);
   TestBit.run_ex("REG01_add_and_find", NULL, test_reg01_add_and_find, NULL);
   TestBit.run_ex("REG02_find_unknown_returns_null", NULL, test_reg02_find_unknown_returns_null, NULL);
   TestBit.run_ex("REG03_identical_content_registers_both", NULL, test_reg03_identical_content_registers_both, NULL);
   TestBit.run_ex("REG04_contexts_are_independent", NULL, test_reg04_contexts_are_independent, NULL);
   TestBit.run_ex("REG05_remove_unregisters", NULL, test_reg05_remove_unregisters, NULL);
   TestBit.run_ex("REG06_add_rejects_invalid", NULL, test_reg06_add_rejects_invalid, NULL);
   TestBit.run_ex("REG07_clear_empties_registry", NULL, test_reg07_clear_empties_registry, NULL);
   TestBit.run_ex("REG08_already_loaded_code_has_message", NULL,
                  test_reg08_already_loaded_code_has_message, NULL);
   TestBit.run_ex("REG09_ownerless_source_is_handled_cleanly", NULL,
                  test_reg09_ownerless_source_is_handled_cleanly, NULL);

   TestBit.run_ex("REG10_error_tables_are_complete", NULL, test_reg10_error_tables_are_complete, NULL);
   TestBit.run_ex("REG11_error_names_are_the_identifiers", NULL,
                  test_reg11_error_names_are_the_identifiers, NULL);
   TestBit.run_ex("REG12_public_header_has_the_first_codes", NULL, test_reg12_public_header_has_the_first_codes, NULL);
   TestBit.run_ex("REG13_public_header_has_the_semantic_and_resolver_codes", NULL,
                  test_reg13_public_header_has_the_semantic_and_resolver_codes, NULL);
   TestBit.run_ex("REG14_public_header_has_the_vars_include_and_schema_codes", NULL,
                  test_reg14_public_header_has_the_vars_include_and_schema_codes, NULL);
   TestBit.run_ex("REG15_public_header_has_the_lexer_and_generic_codes", NULL,
                  test_reg15_public_header_has_the_lexer_and_generic_codes, NULL);
   TestBit.run_ex("REG16_public_header_declares_the_type", NULL, test_reg16_public_header_declares_the_type, NULL);
   TestBit.run_ex("REG17_errors_h_does_not_define_the_enum", NULL, test_reg17_errors_h_does_not_define_the_enum, NULL);
   TestBit.run_ex("REG18_file_identity_is_found", NULL, test_reg18_file_identity_is_found, NULL);
   TestBit.run_ex("REG19_same_file_refused_identical_bytes_not", NULL,
                  test_reg19_same_file_refused_identical_bytes_not, NULL);
   TestBit.run_ex("REG20_same_document_twice_refused", NULL, test_reg20_same_document_twice_refused, NULL);

   return TestBit.report();
}
