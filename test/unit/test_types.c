/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * test_types.c - Unit tests for Anvil's opt-in type registry (types.c)   *
 * ---------------------------------------------------------------------- *
 * First slice: load a @[types]-attributed document, find a definition by *
 * name, read its kind. See notes/native-schema.md.                       *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_type_registry.h"
#include "anvil_type_registry_vtable.h"
#include "anvil_vtable.h"
#include "anvil_types.h"
#include "internal/format.h"
#include "internal/numeric_bound.h"
#include "internal/source_registry.h"
#include "testbit.h"
// ----------------
#include "../utilities/helpers.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void th(void) {
   (void)reset_context_spec_defaults(NULL);
}

/* ---------------------------------------------------------------------- *
 * TYP01 — a @[types] document's own definitions are loadable and
 * findable by name, each reporting the right kind
 * ---------------------------------------------------------------------- */
static void test_typ01_load_and_find(void) {
   anvil_document doc = anvil_load(fixture_path("types_basic.anvl"));
   TestBit.is_not_null(doc, "TYP01: document loaded");
   if (!doc) {
      return;
   }

   anvil_type_registry reg = anvil_type_registry_load(doc);
   TestBit.is_not_null(reg, "TYP01: registry loaded from a @[types] document");
   if (reg) {
      anvil_type_def vin = anvil_type_registry_find(reg, "VIN");
      TestBit.is_not_null(vin, "TYP01: 'VIN' found");
      if (vin) {
         TestBit.is_equal_int(ANVIL_TYPE_STRING, anvil_type_def_get_kind(vin),
                              "TYP01: 'VIN' is kind String");
      }

      anvil_type_def status = anvil_type_registry_find(reg, "AssetStatus");
      TestBit.is_not_null(status, "TYP01: 'AssetStatus' found");
      if (status) {
         TestBit.is_equal_int(ANVIL_TYPE_ENUM, anvil_type_def_get_kind(status),
                              "TYP01: 'AssetStatus' is kind Enum");
      }

      TestBit.is_null(anvil_type_registry_find(reg, "Nonexistent"),
                      "TYP01: a nonexistent name is not found");

      anvil_type_registry_dispose(reg);
   }
   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * TYP02 — a document without @[types] is rejected, not silently treated
 * as an empty registry
 * ---------------------------------------------------------------------- */
static void test_typ02_reject_non_types_document(void) {
   anvil_document doc = anvil_load(fixture_path("f01_bare_literal.anvl"));
   TestBit.is_not_null(doc, "TYP02: document loaded");
   if (doc) {
      TestBit.is_null(anvil_type_registry_load(doc),
                      "TYP02: a document without @[types] is rejected");
      anvil_dispose(doc);
   }
}
/* ---------------------------------------------------------------------- *
 * TYP03 — NULL safety throughout, and dispose(NULL) is a no-op
 * ---------------------------------------------------------------------- */
static void test_typ03_null_safety(void) {
   TestBit.is_null(anvil_type_registry_load(NULL), "TYP03: load(NULL) is NULL");
   anvil_type_registry_dispose(NULL); // must not crash

   anvil_document doc = anvil_load(fixture_path("types_basic.anvl"));
   TestBit.is_not_null(doc, "TYP03: document loaded");
   if (doc) {
      anvil_type_registry reg = anvil_type_registry_load(doc);
      TestBit.is_not_null(reg, "TYP03: registry loaded");
      if (reg) {
         TestBit.is_null(anvil_type_registry_find(NULL, "VIN"),
                         "TYP03: find(NULL, ...) is NULL");
         TestBit.is_null(anvil_type_registry_find(reg, NULL),
                         "TYP03: find(reg, NULL) is NULL");
         anvil_type_registry_dispose(reg);
      }
      anvil_dispose(doc);
   }

   TestBit.is_equal_int(ANVIL_TYPE_UNKNOWN, anvil_type_def_get_kind(NULL),
                        "TYP03: get_kind(NULL) is ANVIL_TYPE_UNKNOWN");
}
/* ---------------------------------------------------------------------- *
 * TYP04 — constraint fields (size/min/max/values) are readable off a
 * type definition
 * ---------------------------------------------------------------------- */
static void test_typ04_constraints(void) {
   anvil_document doc = anvil_load(fixture_path("types_basic.anvl"));
   TestBit.is_not_null(doc, "TYP04: document loaded");
   if (!doc) {
      return;
   }

   anvil_type_registry reg = anvil_type_registry_load(doc);
   TestBit.is_not_null(reg, "TYP04: registry loaded");
   if (reg) {
      anvil_type_def vin = anvil_type_registry_find(reg, "VIN");
      TestBit.is_not_null(vin, "TYP04: 'VIN' found");
      if (vin) {
         long long size = 0;
         TestBit.is_true(anvil_type_def_get_size(vin, &size), "TYP04: 'VIN' declares a size");
         TestBit.is_equal_int(17, size, "TYP04: 'VIN' size is 17");

         long long unused = 0;
         TestBit.is_false(anvil_type_def_get_min(vin, &unused), "TYP04: 'VIN' has no min");
         TestBit.is_false(anvil_type_def_get_max(vin, &unused), "TYP04: 'VIN' has no max");
      }

      anvil_type_def year = anvil_type_registry_find(reg, "AssetYear");
      TestBit.is_not_null(year, "TYP04: 'AssetYear' found");
      if (year) {
         long long min = 0, max = 0;
         TestBit.is_true(anvil_type_def_get_min(year, &min), "TYP04: 'AssetYear' declares a min");
         TestBit.is_equal_int(1900, min, "TYP04: 'AssetYear' min is 1900");
         TestBit.is_true(anvil_type_def_get_max(year, &max), "TYP04: 'AssetYear' declares a max");
         TestBit.is_equal_int(2100, max, "TYP04: 'AssetYear' max is 2100");

         long long unused = 0;
         TestBit.is_false(anvil_type_def_get_size(year, &unused), "TYP04: 'AssetYear' has no size");
      }

      anvil_type_def status = anvil_type_registry_find(reg, "AssetStatus");
      TestBit.is_not_null(status, "TYP04: 'AssetStatus' found");
      if (status) {
         TestBit.is_equal_int(3, (long long)anvil_type_def_get_value_count(status),
                              "TYP04: 'AssetStatus' has three enum values");

         char label[32] = {0};
         anvil_type_def_get_value(status, 0, label, sizeof(label));
         TestBit.is_true(strcmp(label, "active") == 0, "TYP04: value 0 is 'active'");

         memset(label, 0, sizeof(label));
         anvil_type_def_get_value(status, 1, label, sizeof(label));
         TestBit.is_true(strcmp(label, "maintenance") == 0, "TYP04: value 1 is 'maintenance'");

         memset(label, 0, sizeof(label));
         anvil_type_def_get_value(status, 2, label, sizeof(label));
         TestBit.is_true(strcmp(label, "out_of_service") == 0, "TYP04: value 2 is 'out_of_service'");

         TestBit.is_equal_int(0, (long long)anvil_type_def_get_value(status, 3, label, sizeof(label)),
                              "TYP04: an out-of-bounds value index returns 0");
      }

      anvil_type_registry_dispose(reg);
   }
   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * TYP05 — constraint-accessor NULL safety
 * ---------------------------------------------------------------------- */
static void test_typ05_constraint_null_safety(void) {
   long long unused = 0;
   TestBit.is_false(anvil_type_def_get_size(NULL, &unused), "TYP05: get_size(NULL, ...) is false");
   TestBit.is_false(anvil_type_def_get_min(NULL, &unused), "TYP05: get_min(NULL, ...) is false");
   TestBit.is_false(anvil_type_def_get_max(NULL, &unused), "TYP05: get_max(NULL, ...) is false");
   TestBit.is_equal_int(0, (long long)anvil_type_def_get_value_count(NULL),
                        "TYP05: get_value_count(NULL) is 0");
   TestBit.is_equal_int(0, (long long)anvil_type_def_get_value(NULL, 0, NULL, 0),
                        "TYP05: get_value(NULL, ...) is 0");
}
/* ---------------------------------------------------------------------- *
 * TYP06 — types.X resolution: a document that never carries @[types]
 * itself resolves types from its own direct includes
 * ---------------------------------------------------------------------- */
static void test_typ06_load_from_includes(void) {
   anvil_document doc = anvil_load(fixture_path("types_consumer.anvl"));
   TestBit.is_not_null(doc, "TYP06: consumer document loaded");
   if (!doc) {
      return;
   }

   anvil_type_registry reg = anvil_type_registry_load_from_includes(doc);
   TestBit.is_not_null(reg, "TYP06: registry built from includes");
   if (reg) {
      anvil_type_def vin = anvil_type_registry_find(reg, "VIN");
      TestBit.is_not_null(vin, "TYP06: 'VIN' (from the includeed types file) is resolvable");
      if (vin) {
         TestBit.is_equal_int(ANVIL_TYPE_STRING, anvil_type_def_get_kind(vin),
                              "TYP06: 'VIN' is kind String");
      }

      anvil_type_def status = anvil_type_registry_find(reg, "AssetStatus");
      TestBit.is_not_null(status, "TYP06: 'AssetStatus' is also resolvable");

      anvil_type_registry_dispose(reg);
   }

   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * TYP07 — load_from_includes on a document with no @[types] includes at
 * all still yields a real, empty registry, not NULL
 * ---------------------------------------------------------------------- */
static void test_typ07_load_from_includes_empty(void) {
   TestBit.is_null(anvil_type_registry_load_from_includes(NULL),
                   "TYP07: load_from_includes(NULL) is NULL");

   anvil_document doc = anvil_load(fixture_path("f01_bare_literal.anvl")); // no includes at all
   TestBit.is_not_null(doc, "TYP07: document with no includes loaded");
   if (doc) {
      anvil_type_registry reg = anvil_type_registry_load_from_includes(doc);
      TestBit.is_not_null(reg, "TYP07: a document with no includes still yields a real registry");
      if (reg) {
         TestBit.is_null(anvil_type_registry_find(reg, "VIN"),
                         "TYP07: nothing is resolvable from an empty registry");
         anvil_type_registry_dispose(reg);
      }
      anvil_dispose(doc);
   }
}
/* ---------------------------------------------------------------------- *
 * TYP08 — anvil_type_resolve resolves the native/enum vocabulary with no
 * registry at all, and reports no constraints of their own
 * ---------------------------------------------------------------------- */
static void test_typ08_resolve_native(void) {
   anvil_type_def numeric = anvil_type_resolve(NULL, "Numeric");
   TestBit.is_not_null(numeric, "TYP08: 'Numeric' resolves with no registry");
   if (numeric) {
      TestBit.is_equal_int(ANVIL_TYPE_NUMERIC, anvil_type_def_get_kind(numeric),
                           "TYP08: 'Numeric' resolves to kind Numeric");
      long long unused = 0;
      TestBit.is_false(anvil_type_def_get_size(numeric, &unused),
                       "TYP08: native 'Numeric' declares no size of its own");
   }

   anvil_type_def str = anvil_type_resolve(NULL, "String");
   TestBit.is_not_null(str, "TYP08: 'String' resolves");
   if (str) {
      TestBit.is_equal_int(ANVIL_TYPE_STRING, anvil_type_def_get_kind(str),
                           "TYP08: 'String' resolves to kind String");
   }

   anvil_type_def en = anvil_type_resolve(NULL, "enum");
   TestBit.is_not_null(en, "TYP08: bare 'enum' resolves");
   if (en) {
      TestBit.is_equal_int(ANVIL_TYPE_ENUM, anvil_type_def_get_kind(en),
                           "TYP08: 'enum' resolves to kind Enum");
      TestBit.is_equal_int(0, (long long)anvil_type_def_get_value_count(en),
                           "TYP08: native 'enum' declares no values of its own");
   }

   TestBit.is_null(anvil_type_resolve(NULL, "NotARealType"),
                   "TYP08: an unrecognized name with no registry is NULL");
}
/* ---------------------------------------------------------------------- *
 * TYP09 — anvil_type_resolve falls through to a registry for a custom
 * type, and native names are checked first regardless
 * ---------------------------------------------------------------------- */
static void test_typ09_resolve_custom_falls_through(void) {
   anvil_document doc = anvil_load(fixture_path("types_basic.anvl"));
   TestBit.is_not_null(doc, "TYP09: document loaded");
   if (!doc) {
      return;
   }
   anvil_type_registry reg = anvil_type_registry_load(doc);
   TestBit.is_not_null(reg, "TYP09: registry loaded");
   if (reg) {
      anvil_type_def vin = anvil_type_resolve(reg, "VIN");
      TestBit.is_not_null(vin, "TYP09: 'VIN' resolves through the registry");
      if (vin) {
         TestBit.is_equal_int(ANVIL_TYPE_STRING, anvil_type_def_get_kind(vin),
                              "TYP09: 'VIN' resolves to kind String");
         long long size = 0;
         TestBit.is_true(anvil_type_def_get_size(vin, &size), "TYP09: 'VIN' declares a size");
         TestBit.is_equal_int(17, size, "TYP09: 'VIN' size is 17");
      }

      anvil_type_def numeric = anvil_type_resolve(reg, "Numeric");
      TestBit.is_not_null(numeric, "TYP09: native names still resolve with a registry present");
      TestBit.is_equal_int(ANVIL_TYPE_NUMERIC, anvil_type_def_get_kind(numeric),
                           "TYP09: 'Numeric' still resolves to kind Numeric, not a registry miss");

      TestBit.is_null(anvil_type_resolve(reg, "NotRegistered"),
                      "TYP09: a name that's neither native nor registered is NULL");

      anvil_type_registry_dispose(reg);
   }
   anvil_dispose(doc);
}
/* ---------------------------------------------------------------------- *
 * TYP10 — anvil_type_resolve NULL safety
 * ---------------------------------------------------------------------- */
static void test_typ10_resolve_null_safety(void) {
   TestBit.is_null(anvil_type_resolve(NULL, NULL), "TYP10: resolve(NULL, NULL) is NULL");

   anvil_document doc = anvil_load(fixture_path("types_basic.anvl"));
   if (doc) {
      anvil_type_registry reg = anvil_type_registry_load(doc);
      if (reg) {
         TestBit.is_null(anvil_type_resolve(reg, NULL), "TYP10: resolve(reg, NULL) is NULL");
         anvil_type_registry_dispose(reg);
      }
      anvil_dispose(doc);
   }
}


/* ---------------------------------------------------------------------- *
 * TYP11 (BR-2610-anvl-types-001) — numeric constraints are never truncated:
 * a fractional bound is not reported through the long long getters, a
 * malformed one is "not declared"
 * ---------------------------------------------------------------------- */
static void test_typ11_numeric_constraints_not_truncated(void) {
   const char *src =
      "#!aml\n@[types]\n"
      "Half := { type := Numeric; min := 0.5; max := 10; };\n"
      "Exp := { type := Numeric; max := 1e+3; };\n"
      "Bad := { type := Numeric; min := \"abc\"; max := 1e+999; size := 2.5; };\n";
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   TestBit.is_not_null(doc, "TYP11: document loaded");
   anvil_type_registry reg = doc ? anvil_type_registry_load(doc) : NULL;
   TestBit.is_not_null(reg, "TYP11: registry loaded");
   if (reg) {
      long long v = -1;
      anvil_type_def half = anvil_type_registry_find(reg, "Half");
      TestBit.is_not_null(half, "TYP11: 'Half' found");
      if (half) {
         TestBit.is_false(anvil_type_def_get_min(half, &v),
                          "TYP11: fractional min is not reported as a truncated integer");
         TestBit.is_true(anvil_type_def_get_max(half, &v), "TYP11: integral max is reported");
         TestBit.is_equal_int(10, v, "TYP11: max is 10");
      }
      anvil_type_def ex = anvil_type_registry_find(reg, "Exp");
      if (ex) {
         TestBit.is_false(anvil_type_def_get_max(ex, &v),
                          "TYP11: exponent-form max is not reported as 1");
      }
      anvil_type_def bad = anvil_type_registry_find(reg, "Bad");
      TestBit.is_not_null(bad, "TYP11: 'Bad' found");
      if (bad) {
         TestBit.is_false(anvil_type_def_get_min(bad, &v), "TYP11: non-numeric min not declared");
         TestBit.is_false(anvil_type_def_get_max(bad, &v), "TYP11: overflowing max not declared");
         TestBit.is_false(anvil_type_def_get_size(bad, &v), "TYP11: fractional size not declared");
      }
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


/* ---------------------------------------------------------------------- *
 * TYP12 (BR-2610-anvl-schema-001) — type names are stored and looked up in
 * full: two 80-char names sharing their first 63 chars stay distinct
 * ---------------------------------------------------------------------- */
static void test_typ12_long_type_names(void) {
   char a[81], b[81], prefix[64], src[512];
   memset(a, 'x', 63); memset(a + 63, 'A', 17); a[80] = '\0';
   memset(b, 'x', 63); memset(b + 63, 'B', 17); b[80] = '\0';
   memcpy(prefix, a, 63); prefix[63] = '\0';
   snprintf(src, sizeof(src),
            "#!aml\n@[types]\n%s := { type := String; size := 3; };\n%s := { type := Numeric; };\n",
            b, a);
   anvil_document doc = anvil_load_buffer(src, strlen(src));
   anvil_type_registry reg = doc ? anvil_type_registry_load(doc) : NULL;
   TestBit.is_not_null(reg, "TYP12: registry loaded");
   if (reg) {
      anvil_type_def da = anvil_type_registry_find(reg, a);
      anvil_type_def db = anvil_type_registry_find(reg, b);
      TestBit.is_not_null(da, "TYP12: first 80-char name found");
      TestBit.is_not_null(db, "TYP12: second 80-char name found");
      if (da && db) {
         TestBit.is_equal_int(ANVIL_TYPE_NUMERIC, anvil_type_def_get_kind(da),
                              "TYP12: first name keeps its own kind");
         TestBit.is_equal_int(ANVIL_TYPE_STRING, anvil_type_def_get_kind(db),
                              "TYP12: second name is not overwritten by the first");
      }
      TestBit.is_true(anvil_type_registry_find(reg, prefix) == NULL,
                      "TYP12: the shared 63-char prefix is not a type");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


/* ---------------------------------------------------------------------- *
 * FR-2610-anvl-types-001 — registry diagnostics
 * ---------------------------------------------------------------------- */

// Loads a one-document registry from buffer source.
static anvil_type_registry diag_registry(const char *src, anvil_document *out_doc) {
   *out_doc = anvil_load_buffer(src, strlen(src));
   return *out_doc ? anvil_type_registry_load(*out_doc) : NULL;
}

static size_t diag_text(size_t (*getter)(anvil_type_diagnostic, char *, size_t),
                        anvil_type_diagnostic d, char *out, size_t cap) {
   out[0] = '\0';
   return getter(d, out, cap);
}

static void test_typ13_name_collision_reported(void) {
   anvil_document consumer = anvil_load(fixture_path("types_dup_consumer.anvl"));
   TestBit.is_not_null(consumer, "TYP13: consumer loaded");
   anvil_type_registry reg = consumer ? anvil_type_registry_load_from_includes(consumer) : NULL;
   TestBit.is_not_null(reg, "TYP13: registry loaded");
   if (reg) {
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP13: exactly one diagnostic");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_not_null(d, "TYP13: diagnostic readable");
      if (d) {
         char out[512];
         TestBit.is_equal_int(ANVIL_TYPE_DIAG_NAME_COLLISION, anvil_type_diagnostic_get_category(d),
                              "TYP13: category is NAME_COLLISION");
         diag_text(anvil_type_diagnostic_get_name, d, out, sizeof(out));
         TestBit.is_true(strcmp(out, "VIN") == 0, "TYP13: names VIN");
         diag_text(anvil_type_diagnostic_get_message, d, out, sizeof(out));
         TestBit.is_true(strstr(out, "types_dup_a.anvl") && strstr(out, "types_dup_b.anvl"),
                         "TYP13: message names both include paths");
         diag_text(anvil_type_diagnostic_get_source, d, out, sizeof(out));
         TestBit.is_true(strstr(out, "types_dup_b.anvl") != NULL,
                         "TYP13: source is the later document");
      }
      // last-write-wins stays the behavior: the later include's VIN (size 20) is the one found.
      long long size = 0;
      anvil_type_def vin = anvil_type_resolve(reg, "VIN");
      TestBit.is_true(vin && anvil_type_def_get_size(vin, &size) && size == 20,
                      "TYP13: resolve returns the later include's definition");
      // Plate (only in the first include) is unaffected.
      TestBit.is_not_null(anvil_type_resolve(reg, "Plate"), "TYP13: non-colliding type resolves");
      anvil_type_registry_dispose(reg);
   }
   if (consumer) {
      anvil_dispose(consumer);
   }
}

static void test_typ14_unknown_base_type(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\nFoo := { type := Strng; };\nBar := { size := 3; };\n", &doc);
   TestBit.is_not_null(reg, "TYP14: registry loaded");
   if (reg) {
      TestBit.is_equal_int(2, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP14: one diagnostic per bad definition");
      char out[128];
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_UNKNOWN_BASE_TYPE, anvil_type_diagnostic_get_category(d),
                           "TYP14: misspelled base is UNKNOWN_BASE_TYPE");
      diag_text(anvil_type_diagnostic_get_name, d, out, sizeof(out));
      TestBit.is_true(strcmp(out, "Foo") == 0, "TYP14: names Foo");
      d = anvil_type_registry_get_diagnostic(reg, 1);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_UNKNOWN_BASE_TYPE, anvil_type_diagnostic_get_category(d),
                           "TYP14: a missing `type :=` is UNKNOWN_BASE_TYPE too");
      diag_text(anvil_type_diagnostic_get_name, d, out, sizeof(out));
      TestBit.is_true(strcmp(out, "Bar") == 0, "TYP14: names Bar");
      TestBit.is_true(anvil_type_registry_find(reg, "Foo") == NULL,
                      "TYP14: an unknown-base definition is not registered");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ15_malformed_constraint(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\nFoo := { type := String; size := abc; };\n", &doc);
   TestBit.is_not_null(reg, "TYP15: registry loaded");
   if (reg) {
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP15: one diagnostic");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT,
                           anvil_type_diagnostic_get_category(d),
                           "TYP15: category is MALFORMED_CONSTRAINT");
      char out[128];
      diag_text(anvil_type_diagnostic_get_name, d, out, sizeof(out));
      TestBit.is_true(strcmp(out, "Foo") == 0, "TYP15: names Foo");
      diag_text(anvil_type_diagnostic_get_message, d, out, sizeof(out));
      TestBit.is_true(strstr(out, "size") != NULL, "TYP15: message names the constraint");
      long long size = -1;
      anvil_type_def foo = anvil_type_registry_find(reg, "Foo");
      TestBit.is_not_null(foo, "TYP15: the definition itself is still registered");
      TestBit.is_false(foo && anvil_type_def_get_size(foo, &size),
                       "TYP15: the malformed size is not a declared 0");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ16_malformed_constraint_variants(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "A := { type := Numeric; min := \"x\"; max := 1e+999; };\n"
      "B := { type := String; size := 2.5; };\n", &doc);
   if (reg) {
      TestBit.is_equal_int(3, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP16: min, max and fractional size each reported once");
      for (size_t i = 0; i < anvil_type_registry_get_diagnostic_count(reg); i++) {
         TestBit.is_equal_int(ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT,
                              anvil_type_diagnostic_get_category(
                                 anvil_type_registry_get_diagnostic(reg, i)),
                              "TYP16: each is MALFORMED_CONSTRAINT");
      }
      anvil_type_registry_dispose(reg);
   } else {
      TestBit.is_not_null(reg, "TYP16: registry loaded");
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ17_malformed_enum_values(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\nE := { type := enum; values := red; };\n", &doc);
   TestBit.is_not_null(reg, "TYP17: registry loaded");
   if (reg) {
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP17: one diagnostic");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_MALFORMED_ENUM_VALUES,
                           anvil_type_diagnostic_get_category(d),
                           "TYP17: category is MALFORMED_ENUM_VALUES");
      char out[128];
      diag_text(anvil_type_diagnostic_get_name, d, out, sizeof(out));
      TestBit.is_true(strcmp(out, "E") == 0, "TYP17: names E");
      anvil_type_def e = anvil_type_registry_find(reg, "E");
      TestBit.is_equal_int(0, (long long)(e ? anvil_type_def_get_value_count(e) : 99),
                           "TYP17: no labels are declared");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ18_clean_registry_has_no_diagnostics(void) {
   anvil_document doc = anvil_load(fixture_path("types_basic.anvl"));
   anvil_type_registry reg = doc ? anvil_type_registry_load(doc) : NULL;
   TestBit.is_not_null(reg, "TYP18: registry loaded");
   if (reg) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP18: a clean registry reports 0 diagnostics");
      TestBit.is_true(anvil_type_registry_get_diagnostic(reg, 0) == NULL,
                      "TYP18: get_diagnostic is NULL out of bounds");
      anvil_type_registry_dispose(reg);
   }
   anvil_document consumer = anvil_load(fixture_path("types_clean_consumer.anvl"));
   anvil_type_registry reg2 = consumer ? anvil_type_registry_load_from_includes(consumer) : NULL;
   TestBit.is_not_null(reg2, "TYP18: include registry loaded");
   if (reg2) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg2),
                           "TYP18: clean includes report 0 diagnostics");
      anvil_type_registry_dispose(reg2);
   }
   if (consumer) {
      anvil_dispose(consumer);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ19_diagnostics_survive_document_disposal(void) {
   anvil_document consumer = anvil_load(fixture_path("types_dup_consumer.anvl"));
   anvil_type_registry reg = consumer ? anvil_type_registry_load_from_includes(consumer) : NULL;
   TestBit.is_not_null(reg, "TYP19: registry loaded");
   if (consumer) {
      anvil_dispose(consumer);
   }
   if (reg) {
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_not_null(d, "TYP19: diagnostic still present after the documents are disposed");
      if (d) {
         char out[512];
         diag_text(anvil_type_diagnostic_get_message, d, out, sizeof(out));
         TestBit.is_true(strstr(out, "types_dup_a.anvl") && strstr(out, "types_dup_b.anvl"),
                         "TYP19: message still names both paths");
         TestBit.is_true(anvil_type_diagnostic_get_message(d, NULL, 0) == strlen(out),
                         "TYP19: length query matches the full text");
      }
      anvil_type_registry_dispose(reg);
   }
}

static void test_typ20_diagnostic_null_safety(void) {
   char out[8] = "x";
   TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(NULL),
                        "TYP20: count(NULL) is 0");
   TestBit.is_true(anvil_type_registry_get_diagnostic(NULL, 0) == NULL, "TYP20: get(NULL) is NULL");
   TestBit.is_equal_int(ANVIL_TYPE_DIAG_NONE, anvil_type_diagnostic_get_category(NULL),
                        "TYP20: category(NULL) is NONE");
   TestBit.is_equal_int(0, (long long)anvil_type_diagnostic_get_name(NULL, out, sizeof(out)),
                        "TYP20: name(NULL) is 0");
   TestBit.is_equal_int(0, (long long)anvil_type_diagnostic_get_source(NULL, out, sizeof(out)),
                        "TYP20: source(NULL) is 0");
   TestBit.is_equal_int(0, (long long)anvil_type_diagnostic_get_message(NULL, out, sizeof(out)),
                        "TYP20: message(NULL) is 0");
}


static void test_typ21_document_get_path(void) {
   anvil_document doc = anvil_load(fixture_path("types_basic.anvl"));
   TestBit.is_not_null(doc, "TYP21: document loaded");
   if (doc) {
      size_t len = anvil_document_get_path(doc, NULL, 0);
      char out[512] = {0};
      TestBit.is_true(len > 0 && len < sizeof(out), "TYP21: path length is reported");
      TestBit.is_equal_int((long long)len, (long long)anvil_document_get_path(doc, out, sizeof(out)),
                           "TYP21: copy returns the same length");
      TestBit.is_true(strstr(out, "types_basic.anvl") != NULL, "TYP21: path names the file");
      char tiny[4];
      anvil_document_get_path(doc, tiny, sizeof(tiny));
      TestBit.is_true(strlen(tiny) == 3, "TYP21: a short buffer is truncated and terminated");
      anvil_dispose(doc);
   }
   TestBit.is_equal_int(0, (long long)anvil_document_get_path(NULL, NULL, 0),
                        "TYP21: NULL document returns 0");
}


/* ---------------------------------------------------------------------- *
 * FR-2610-anvl-types-002 — @[types] resolution follows nested includes
 * ---------------------------------------------------------------------- */
static anvil_type_registry include_registry(const char *fixture, anvil_document *out_doc) {
   *out_doc = anvil_load(fixture_path(fixture));
   return *out_doc ? anvil_type_registry_load_from_includes(*out_doc) : NULL;
}

static void test_typ22_transitive_include(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("trans_consumer.anvl", &doc);
   TestBit.is_not_null(reg, "TYP22: registry loaded");
   if (reg) {
      TestBit.is_not_null(anvil_type_resolve(reg, "TicketId"), "TYP22: direct include's type resolves");
      anvil_type_def id = anvil_type_resolve(reg, "Id");
      TestBit.is_not_null(id, "TYP22: a type two includes deep resolves");
      long long min = 0;
      TestBit.is_true(id && anvil_type_def_get_min(id, &min) && min == 1,
                      "TYP22: it is the deep definition, constraints intact");
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP22: no diagnostics");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

// The core treats an include cycle as a load error (ANVL_ERR_INCLUDE_CYCLIC) and never parses the
// bodies of a cyclic graph, so no definition inside one is reachable; what the walk must guarantee
// is that it terminates, doesn't crash, and invents no collision. (FR-2610-anvl-types-002 assumed
// the core resolved cycles - see the ticket's Resolution.)
static void test_typ23_include_cycle_terminates(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("cyc_consumer.anvl", &doc);
   TestBit.is_not_null(doc, "TYP23: cyclic include graph loaded");
   TestBit.is_not_null(reg, "TYP23: registry loaded (the walk terminated)");
   if (reg) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP23: a cycle produces no self-collision");
      TestBit.is_true(anvil_type_registry_find(reg, "Alpha") == NULL,
                      "TYP23: nothing from an unparsed cyclic graph is registered");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ24_non_types_document_is_traversed(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("trans_via_mid_consumer.anvl", &doc);
   TestBit.is_not_null(reg, "TYP24: registry loaded");
   if (reg) {
      TestBit.is_not_null(anvil_type_resolve(reg, "Id"),
                          "TYP24: Id resolves through a non-@[types] document");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ25_closer_definition_overrides_deeper(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("ovr_consumer.anvl", &doc);
   TestBit.is_not_null(reg, "TYP25: registry loaded");
   if (reg) {
      long long max = 0;
      anvil_type_def id = anvil_type_resolve(reg, "Id");
      TestBit.is_true(id && anvil_type_def_get_max(id, &max) && max == 5,
                      "TYP25: the including document's Id (max 5) wins over the deeper one");
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP25: the override is reported once");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_NAME_COLLISION, anvil_type_diagnostic_get_category(d),
                           "TYP25: as a NAME_COLLISION");
      char out[512] = {0};
      anvil_type_diagnostic_get_message(d, out, sizeof(out));
      TestBit.is_true(strstr(out, "ovr_a.types.anvl") && strstr(out, "ovr_b.types.anvl"),
                      "TYP25: naming both documents");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ26_shared_include_visited_once(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("dia_consumer.anvl", &doc);
   TestBit.is_not_null(reg, "TYP26: registry loaded");
   if (reg) {
      TestBit.is_not_null(anvil_type_resolve(reg, "Shared"), "TYP26: the shared type resolves");
      TestBit.is_not_null(anvil_type_resolve(reg, "X"), "TYP26: X resolves");
      TestBit.is_not_null(anvil_type_resolve(reg, "Y"), "TYP26: Y resolves");
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP26: a diamond include is not a collision with itself");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


static void test_typ27_object_type_fields(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Good := { type := Object; fields := { id := { type := Numeric; }; }; };\n"
      "Plain := { type := Object; };\n"
      "Bad := { type := Object; fields := 5; };\n", &doc);
   TestBit.is_not_null(reg, "TYP27: registry loaded");
   if (reg) {
      const char *text = anvil_type_def_fields_text(anvil_type_registry_find(reg, "Good"));
      TestBit.is_true(text != NULL && strstr(text, "id") != NULL,
                      "TYP27: a type's `fields` source text is kept");
      TestBit.is_true(anvil_type_def_fields_text(anvil_type_registry_find(reg, "Plain")) == NULL,
                      "TYP27: a type without `fields` has none");
      TestBit.is_true(anvil_type_def_fields_text(NULL) == NULL, "TYP27: NULL def has none");
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP27: only the malformed `fields` is reported");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT, anvil_type_diagnostic_get_category(d),
                           "TYP27: as MALFORMED_CONSTRAINT");
      TestBit.is_true(anvil_type_def_fields_text(anvil_type_registry_find(reg, "Bad")) == NULL,
                      "TYP27: and carries no fields");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


static void test_typ28_nullable_declaration(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Yes := { type := Numeric; nullable := true; };\n"
      "No := { type := Numeric; nullable := false; };\n"
      "Unset := { type := Numeric; };\n"
      "Bad := { type := Numeric; nullable := maybe; };\n", &doc);
   TestBit.is_not_null(reg, "TYP28: registry loaded");
   if (reg) {
      bool declared = false;
      TestBit.is_true(anvil_type_def_nullable(anvil_type_registry_find(reg, "Yes"), &declared) &&
                         declared,
                      "TYP28: nullable := true is declared and true");
      TestBit.is_true(!anvil_type_def_nullable(anvil_type_registry_find(reg, "No"), &declared) &&
                         declared,
                      "TYP28: nullable := false is declared and false");
      TestBit.is_true(!anvil_type_def_nullable(anvil_type_registry_find(reg, "Unset"), &declared) &&
                         !declared,
                      "TYP28: an absent nullable is not declared");
      TestBit.is_true(!anvil_type_def_nullable(anvil_type_registry_find(reg, "Bad"), &declared) &&
                         !declared,
                      "TYP28: a malformed nullable is not declared");
      TestBit.is_true(!anvil_type_def_nullable(NULL, &declared) && !declared,
                      "TYP28: NULL def");
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP28: only the malformed one is reported");
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT,
                           anvil_type_diagnostic_get_category(anvil_type_registry_get_diagnostic(reg, 0)),
                           "TYP28: as MALFORMED_CONSTRAINT");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


static void test_typ29_numeric_bound_getters(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Frac := { type := Numeric; min := 0.25; max := 1e+3; };\n"
      "Whole := { type := Numeric; min := 1; max := 9; };\n"
      "None := { type := Numeric; };\n"
      "Bare := { type := Numeric; max := 1e3; };\n"
      "Bad := { type := Numeric; min := \"x\"; max := 1e+999; };\n", &doc);
   TestBit.is_not_null(reg, "TYP29: registry loaded");
   if (reg) {
      anvil_numeric_t n = {0};
      long long ll = -1;
      anvil_type_def frac = anvil_type_registry_find(reg, "Frac");
      TestBit.is_true(anvil_type_def_get_min_numeric(frac, &n) && !n.is_integral && n.as_double == 0.25,
                      "TYP29: min := 0.25 reads exactly through the numeric getter");
      TestBit.is_false(anvil_type_def_get_min(frac, &ll), "TYP29: and not through the long long one");
      TestBit.is_true(anvil_type_def_get_max_numeric(frac, &n) && n.as_double == 1000.0,
                      "TYP29: max := 1e+3 reads as 1000");
      TestBit.is_false(anvil_type_def_get_max(frac, &ll), "TYP29: exponent form is not truncated");

      anvil_type_def unsigned_exp = anvil_type_registry_find(reg, "Bare");
      TestBit.is_true(anvil_type_def_get_max_numeric(unsigned_exp, &n) && n.as_double == 1000.0,
                      "TYP29: max := 1e3 (unsigned exponent) reads as 1000");

      anvil_type_def whole = anvil_type_registry_find(reg, "Whole");
      TestBit.is_true(anvil_type_def_get_min_numeric(whole, &n) && n.is_integral && n.as_int64 == 1,
                      "TYP29: min := 1 via the numeric getter");
      TestBit.is_true(anvil_type_def_get_min(whole, &ll) && ll == 1, "TYP29: and the long long one");
      TestBit.is_true(anvil_type_def_get_max_numeric(whole, &n) && n.as_int64 == 9, "TYP29: max");
      TestBit.is_true(anvil_type_def_get_max(whole, &ll) && ll == 9, "TYP29: max long long");

      anvil_type_def none = anvil_type_registry_find(reg, "None");
      TestBit.is_false(anvil_type_def_get_min_numeric(none, &n), "TYP29: undeclared min");
      TestBit.is_false(anvil_type_def_get_max_numeric(none, &n), "TYP29: undeclared max");
      anvil_type_def bad = anvil_type_registry_find(reg, "Bad");
      TestBit.is_false(anvil_type_def_get_min_numeric(bad, &n), "TYP29: malformed min is not declared");
      TestBit.is_false(anvil_type_def_get_max_numeric(bad, &n), "TYP29: overflowing max is not declared");
      TestBit.is_false(anvil_type_def_get_min_numeric(NULL, &n), "TYP29: NULL def (min)");
      TestBit.is_false(anvil_type_def_get_max_numeric(NULL, &n), "TYP29: NULL def (max)");
      TestBit.is_false(anvil_type_def_get_min_numeric(whole, NULL), "TYP29: NULL out (min)");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ30_integer_declaration(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Yes := { type := Numeric; integer := true; };\n"
      "No := { type := Numeric; integer := false; };\n"
      "Unset := { type := Numeric; };\n"
      "Bad := { type := Numeric; integer := maybe; };\n", &doc);
   TestBit.is_not_null(reg, "TYP30: registry loaded");
   if (reg) {
      bool declared = false;
      TestBit.is_true(anvil_type_def_integer(anvil_type_registry_find(reg, "Yes"), &declared) && declared,
                      "TYP30: integer := true");
      TestBit.is_true(!anvil_type_def_integer(anvil_type_registry_find(reg, "No"), &declared) && declared,
                      "TYP30: integer := false is declared and false");
      TestBit.is_true(!anvil_type_def_integer(anvil_type_registry_find(reg, "Unset"), &declared) && !declared,
                      "TYP30: absent");
      TestBit.is_true(!anvil_type_def_integer(anvil_type_registry_find(reg, "Bad"), &declared) && !declared,
                      "TYP30: malformed is not declared");
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP30: and reported once");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


static void test_typ31_blob_primitive(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Raw := { type := Blob; };\n"
      "Png := { type := Blob; tag := png; };\n"
      "Quoted := { type := Blob; tag := \"jpg\"; };\n", &doc);
   TestBit.is_not_null(reg, "TYP31: registry loaded");
   if (reg) {
      TestBit.is_equal_int(ANVIL_TYPE_BLOB, anvil_type_def_get_kind(anvil_type_registry_find(reg, "Raw")),
                           "TYP31: `type := Blob` in a @[types] document is ANVIL_TYPE_BLOB");
      anvil_type_def native = anvil_type_resolve(NULL, "Blob");
      TestBit.is_not_null(native, "TYP31: Blob is a native primitive, resolvable without a registry");
      TestBit.is_equal_int(ANVIL_TYPE_BLOB, anvil_type_def_get_kind(native), "TYP31: of kind BLOB");
      TestBit.is_true(anvil_type_def_tag(anvil_type_registry_find(reg, "Raw")) == NULL,
                      "TYP31: no tag declared");
      const char *tag = anvil_type_def_tag(anvil_type_registry_find(reg, "Png"));
      TestBit.is_true(tag && strcmp(tag, "png") == 0, "TYP31: tag := png (bare)");
      tag = anvil_type_def_tag(anvil_type_registry_find(reg, "Quoted"));
      TestBit.is_true(tag && strcmp(tag, "jpg") == 0, "TYP31: tag := \"jpg\" (quoted)");
      TestBit.is_true(anvil_type_def_tag(NULL) == NULL, "TYP31: NULL def");
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP31: no diagnostics");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


static void test_typ32_format_validators(void) {
   const struct { const char *fmt; const char *text; bool ok; } cases[] = {
      {"iso8601_date", "2026-02-28", true},
      {"iso8601_date", "2026-02-29", false},      // 2026 is not a leap year
      {"iso8601_date", "2028-02-29", true},
      {"iso8601_date", "2100-02-29", false},      // divisible by 100, not 400
      {"iso8601_date", "2000-02-29", true},       // divisible by 400
      {"iso8601_date", "2026-13-01", false},
      {"iso8601_date", "2026-00-10", false},
      {"iso8601_date", "2026-04-31", false},
      {"iso8601_date", "2026-04-30", true},
      {"iso8601_date", "2026-12-31", true},
      {"iso8601_date", "2026-1-01", false},
      {"iso8601_date", "2026-01-1", false},
      {"iso8601_date", "2026/01/01", false},
      {"iso8601_date", "2026-01-011", false},
      {"iso8601_date", "", false},
      {"iso8601_date", "2026-01-0x", false},
      {"iso8601_datetime", "2026-10-25T14:03:00Z", true},
      {"iso8601_datetime", "2026-10-25T14:03:00.123-05:00", true},
      {"iso8601_datetime", "2026-10-25T14:03:00+05:30", true},
      {"iso8601_datetime", "2026-10-25T14:03:00.1Z", true},
      {"iso8601_datetime", "2026-10-25T23:59:60Z", true},   // leap second
      {"iso8601_datetime", "2026-10-25 14:03:00Z", false},  // space, not T
      {"iso8601_datetime", "2026-10-25T14:03:00", false},   // no offset
      {"iso8601_datetime", "2026-10-25T24:00:00Z", false},
      {"iso8601_datetime", "2026-10-25T14:60:00Z", false},
      {"iso8601_datetime", "2026-10-25T14:03:61Z", false},
      {"iso8601_datetime", "2026-02-30T14:03:00Z", false},  // bad calendar date
      {"iso8601_datetime", "2026-10-25T14:03:00.Z", false}, // empty fraction
      {"iso8601_datetime", "2026-10-25T14:03:00+5:30", false},
      {"iso8601_datetime", "2026-10-25T14:03:00+24:00", false},
      {"iso8601_datetime", "2026-10-25T14:03:00+05:60", false},
      {"iso8601_datetime", "2026-10-25T14:03:00Zjunk", false},
      {"iso8601_datetime", "2026-10-25t14:03:00z", false},  // upper case only
      {"iso8601_datetime", "2026-10-25", false},
      {"uuid", "0f8fad5b-d9cb-469f-a165-70867728950e", true},
      {"uuid", "0F8FAD5B-D9CB-469F-A165-70867728950E", true},
      {"uuid", "0f8fad5b-d9cb-469f-a165-70867728950", false},   // 35 chars
      {"uuid", "0f8fad5b-d9cb-469f-a165-70867728950ef", false}, // 37 chars
      {"uuid", "0f8fad5bd9cb469fa16570867728950e", false},      // no hyphens
      {"uuid", "0f8fad5b-d9cb-469f-a165-7086772895xx", false},  // not hex
      {"uuid", "0f8fad5b_d9cb-469f-a165-70867728950e", false},
      {"nope", "anything", false},
   };
   for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
      TestBit.is_true(anvil_format_valid(cases[i].fmt, cases[i].text) == cases[i].ok, cases[i].text);
   }
   TestBit.is_true(anvil_format_known("iso8601_date") && anvil_format_known("iso8601_datetime") &&
                      anvil_format_known("uuid"),
                   "TYP32: the three formats are known");
   TestBit.is_false(anvil_format_known("nope"), "TYP32: an unknown name is not known");
   TestBit.is_false(anvil_format_known(NULL), "TYP32: NULL name");
   TestBit.is_false(anvil_format_valid("uuid", NULL), "TYP32: NULL text");
}

static void test_typ33_format_declaration(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Ts := { type := String; format := iso8601_datetime; };\n"
      "Quoted := { type := String; format := \"uuid\"; };\n"
      "Plain := { type := String; };\n"
      "Nope := { type := String; format := nope; };\n", &doc);
   TestBit.is_not_null(reg, "TYP33: registry loaded");
   if (reg) {
      char buf[64] = {0};
      anvil_type_def ts = anvil_type_registry_find(reg, "Ts");
      TestBit.is_equal_int(16, (long long)anvil_type_def_get_format(ts, NULL, 0),
                           "TYP33: the full length is reported for a NULL buffer");
      TestBit.is_equal_int(16, (long long)anvil_type_def_get_format(ts, buf, sizeof(buf)),
                           "TYP33: and for a real one");
      TestBit.is_true(strcmp(buf, "iso8601_datetime") == 0, "TYP33: format := iso8601_datetime");
      char tiny[4] = {0};
      anvil_type_def_get_format(ts, tiny, sizeof(tiny));
      TestBit.is_true(strcmp(tiny, "iso") == 0, "TYP33: a short buffer is truncated and terminated");
      anvil_type_def_get_format(anvil_type_registry_find(reg, "Quoted"), buf, sizeof(buf));
      TestBit.is_true(strcmp(buf, "uuid") == 0, "TYP33: a quoted format name reads the same");
      TestBit.is_equal_int(0, (long long)anvil_type_def_get_format(anvil_type_registry_find(reg, "Plain"), buf, sizeof(buf)),
                           "TYP33: no format declared");
      TestBit.is_equal_int(0, (long long)anvil_type_def_get_format(anvil_type_registry_find(reg, "Nope"), buf, sizeof(buf)),
                           "TYP33: an unknown format is treated as not declared");
      TestBit.is_equal_int(0, (long long)anvil_type_def_get_format(NULL, buf, sizeof(buf)), "TYP33: NULL def");
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP33: the unknown format is reported once");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      char msg[256] = {0};
      anvil_type_diagnostic_get_message(d, msg, sizeof(msg));
      TestBit.is_true(anvil_type_diagnostic_get_category(d) == ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT &&
                         strstr(msg, "nope") != NULL,
                      "TYP33: as MALFORMED_CONSTRAINT naming the format");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}


struct vt_entry {
   const char *flat_name;
   const void *flat_fn;
   const void *vtable_member;
};
#define VT_MEMBER(flat, member) {#flat, (const void *)flat, (const void *)(member)}

// Every function declared in `header` must have a vtable member (pointer-identical to it), and
// the table must not name one the header no longer declares: a function added to the flat header
// without a member fails here.
static void check_vtable_complete(const char *header, const struct vt_entry *table, size_t table_len,
                                  const char *label) {
   char *text = test_read_whole_file(header);
   TestBit.is_not_null(text, label);
   if (!text) {
      return;
   }
   static char names[256][96];
   size_t found = test_header_function_names(text, names, 256);
   free(text);
   TestBit.is_true(found > 10, label);
   for (size_t i = 0; i < found; i++) {
      const struct vt_entry *entry = NULL;
      for (size_t j = 0; j < table_len; j++) {
         if (strcmp(table[j].flat_name, names[i]) == 0) {
            entry = &table[j];
         }
      }
      if (!entry) {
         printf("    %s: %s is declared but has no vtable member\n", label, names[i]);
      }
      TestBit.is_true(entry != NULL && entry->vtable_member != NULL &&
                         entry->vtable_member == entry->flat_fn, names[i]);
   }
   for (size_t j = 0; j < table_len; j++) {
      bool declared = false;
      for (size_t i = 0; i < found; i++) {
         declared = declared || strcmp(table[j].flat_name, names[i]) == 0;
      }
      TestBit.is_true(declared, table[j].flat_name);
   }
}

static void test_typ34_type_registry_vtable_matches_flat_and_is_complete(void) {
   const struct vt_entry table[] = {
      VT_MEMBER(anvil_type_registry_load, TypeRegistry.load),
      VT_MEMBER(anvil_type_registry_load_from_includes, TypeRegistry.load_from_includes),
      VT_MEMBER(anvil_type_registry_dispose, TypeRegistry.dispose),
      VT_MEMBER(anvil_type_registry_find, TypeRegistry.find),
      VT_MEMBER(anvil_type_resolve, TypeRegistry.resolve),
      VT_MEMBER(anvil_type_def_get_kind, TypeRegistry.def_get_kind),
      VT_MEMBER(anvil_type_def_get_size, TypeRegistry.def_get_size),
      VT_MEMBER(anvil_type_def_get_min, TypeRegistry.def_get_min),
      VT_MEMBER(anvil_type_def_get_min_numeric, TypeRegistry.def_get_min_numeric),
      VT_MEMBER(anvil_type_def_get_max, TypeRegistry.def_get_max),
      VT_MEMBER(anvil_type_def_get_max_numeric, TypeRegistry.def_get_max_numeric),
      VT_MEMBER(anvil_type_def_get_format, TypeRegistry.def_get_format),
      VT_MEMBER(anvil_type_def_get_value_count, TypeRegistry.def_get_value_count),
      VT_MEMBER(anvil_type_def_get_value, TypeRegistry.def_get_value),
      VT_MEMBER(anvil_type_registry_get_diagnostic_count, TypeRegistry.get_diagnostic_count),
      VT_MEMBER(anvil_type_registry_get_diagnostic, TypeRegistry.get_diagnostic),
      VT_MEMBER(anvil_type_diagnostic_get_category, TypeRegistry.diagnostic_get_category),
      VT_MEMBER(anvil_type_diagnostic_get_name, TypeRegistry.diagnostic_get_name),
      VT_MEMBER(anvil_type_diagnostic_get_source, TypeRegistry.diagnostic_get_source),
      VT_MEMBER(anvil_type_diagnostic_get_message, TypeRegistry.diagnostic_get_message),
      VT_MEMBER(anvil_type_registry_load_ex, TypeRegistry.load_ex),
      VT_MEMBER(anvil_type_err_code_name, TypeRegistry.err_code_name),
      VT_MEMBER(anvil_type_err_code_message, TypeRegistry.err_code_message),
      VT_MEMBER(anvil_type_registry_get_warning_count, TypeRegistry.get_warning_count),
      VT_MEMBER(anvil_type_registry_get_warning, TypeRegistry.get_warning),
   };
   check_vtable_complete("../../include/anvil_type_registry.h", table,
                         sizeof(table) / sizeof(table[0]), "TYP34");
}

static void test_typ35_type_registry_vtable_round_trip(void) {
   if (!TypeRegistry.load || !TypeRegistry.find || !TypeRegistry.def_get_kind) {
      TestBit.is_true(false, "TYP35: the TypeRegistry vtable is populated");
      return;
   }
   const char *src = "#!aml\n@[types]\nVIN := { type := String; size := 17; };\n"
                     "Half := { type := Numeric; min := 0.5; };\nBad := { type := Strng; };\n";
   anvil_document doc = Anvil.load_buffer(src, strlen(src));
   anvil_type_registry reg = TypeRegistry.load(doc);
   TestBit.is_not_null(reg, "TYP35: TypeRegistry.load");
   if (reg) {
      anvil_type_def vin = TypeRegistry.find(reg, "VIN");
      long long size = 0;
      TestBit.is_true(vin && TypeRegistry.def_get_kind(vin) == ANVIL_TYPE_STRING &&
                         TypeRegistry.def_get_size(vin, &size) && size == 17,
                      "TYP35: find and read a definition");
      anvil_numeric_t n;
      TestBit.is_true(TypeRegistry.def_get_min_numeric(TypeRegistry.find(reg, "Half"), &n) &&
                         n.as_double == 0.5, "TYP35: fractional min");
      TestBit.is_not_null(TypeRegistry.resolve(reg, "VIN"), "TYP35: resolve");
      TestBit.is_equal_int(1, (long long)TypeRegistry.get_diagnostic_count(reg), "TYP35: one diagnostic");
      char name[16] = {0};
      TypeRegistry.diagnostic_get_name(TypeRegistry.get_diagnostic(reg, 0), name, sizeof(name));
      TestBit.is_true(strcmp(name, "Bad") == 0, "TYP35: and it names Bad");
      TypeRegistry.dispose(reg);
   }
   Anvil.dispose(doc);
}


/* ---------------------------------------------------------------------- *
 * BR-2610-anvl-nul-001 - strings containing a NUL are carried exactly (never truncated at the NUL)
 * ---------------------------------------------------------------------- */
#define LOAD_LIT(lit) anvil_load_buffer((lit), sizeof(lit) - 1)

static void test_typ36_enum_label_with_nul(void) {
   anvil_document doc = LOAD_LIT("#!aml\n@[types]\nT := { type := enum; values := [ ok, \"a\0b\", \"\0\", tail ]; };\n");
   anvil_type_registry reg = doc ? anvil_type_registry_load(doc) : NULL;
   TestBit.is_not_null(reg, "TYP36: registry loaded from a document with NUL bytes");
   if (reg) {
      anvil_type_def t = anvil_type_registry_find(reg, "T");
      TestBit.is_equal_int(4, (long long)anvil_type_def_get_value_count(t), "TYP36: four labels");
      char buf[8];
      memset(buf, 0x7f, sizeof(buf));
      TestBit.is_equal_int(3, (long long)anvil_type_def_get_value(t, 1, NULL, 0),
                           "TYP36: the length query for \"a\\0b\" is 3, not 1");
      TestBit.is_equal_int(3, (long long)anvil_type_def_get_value(t, 1, buf, sizeof(buf)),
                           "TYP36: and the copy reports 3");
      TestBit.is_true(memcmp(buf, "a\0b", 3) == 0 && buf[3] == '\0', "TYP36: bytes 61 00 62, then a terminator");
      memset(buf, 0x7f, sizeof(buf));
      TestBit.is_equal_int(3, (long long)anvil_type_def_get_value(t, 1, buf, 2),
                           "TYP36: a short buffer still reports the full length");
      TestBit.is_true(buf[0] == 'a' && buf[1] == '\0' && buf[2] == 0x7f,
                      "TYP36: and copies buflen-1 bytes plus a terminator");
      TestBit.is_equal_int(1, (long long)anvil_type_def_get_value(t, 2, buf, sizeof(buf)),
                           "TYP36: a label that is a single NUL has length 1");
      TestBit.is_true(buf[0] == '\0', "TYP36: and is that NUL");
      TestBit.is_equal_int(4, (long long)anvil_type_def_get_value(t, 3, buf, sizeof(buf)),
                           "TYP36: ordinary labels after it are unaffected");
      TestBit.is_true(memcmp(buf, "tail", 4) == 0, "TYP36: tail");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

// Identifier-like positions (a type's `type`, `format`, `tag`, and the true/false flags) are read as
// text; a value with a NUL there must be malformed, never truncated into a match.
static void test_typ37_nul_in_identifier_positions_is_malformed(void) {
   anvil_document doc = LOAD_LIT(
      "#!aml\n@[types]\n"
      "A := { type := \"Numeric\0x\"; };\n"
      "B := { type := String; format := \"uuid\0x\"; };\n"
      "C := { type := Blob; tag := \"png\0x\"; };\n"
      "D := { type := Numeric; nullable := \"true\0x\"; integer := \"true\0x\"; };\n");
   anvil_type_registry reg = doc ? anvil_type_registry_load(doc) : NULL;
   TestBit.is_not_null(reg, "TYP37: registry loaded");
   if (reg) {
      TestBit.is_true(anvil_type_registry_find(reg, "A") == NULL,
                      "TYP37: `Numeric<NUL>x` is not the Numeric type (definition not registered)");
      char buf[32];
      TestBit.is_equal_int(0, (long long)anvil_type_def_get_format(anvil_type_registry_find(reg, "B"), buf, sizeof(buf)),
                           "TYP37: `uuid<NUL>x` is not the uuid format");
      TestBit.is_true(anvil_type_def_tag(anvil_type_registry_find(reg, "C")) == NULL,
                      "TYP37: a tag with a NUL is not declared");
      bool declared = true;
      anvil_type_def d = anvil_type_registry_find(reg, "D");
      TestBit.is_true(!anvil_type_def_nullable(d, &declared) && !declared,
                      "TYP37: `true<NUL>x` is not nullable := true");
      TestBit.is_true(!anvil_type_def_integer(d, &declared) && !declared,
                      "TYP37: `true<NUL>x` is not integer := true");
      TestBit.is_equal_int(5, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP37: each is reported (unknown base, format, tag, nullable, integer)");
      for (size_t i = 0; i < anvil_type_registry_get_diagnostic_count(reg); i++) {
         char msg[256] = {0};
         anvil_type_diagnostic_get_message(anvil_type_registry_get_diagnostic(reg, i), msg, sizeof(msg));
         TestBit.is_true(strstr(msg, "NUL") != NULL, "TYP37: and the message says the value contains a NUL");
      }
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

/* ---------------------------------------------------------------------- *
 * Test runner
 * ---------------------------------------------------------------------- */
/* ---------------------------------------------------------------------- *
 * TYP38-40 (BR-2610-anvl-schema-005) - the root document's own @[types] are part of
 * the registry load_from_includes builds, and they are the closest definitions.
 * ---------------------------------------------------------------------- */
static void test_typ38_root_types_are_included(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("rt_root.types.anvl", &doc);
   TestBit.is_not_null(reg, "TYP38: registry loaded");
   if (reg) {
      TestBit.is_not_null(anvil_type_registry_find(reg, "Own"), "TYP38: the root's own type is registered");
      TestBit.is_not_null(anvil_type_registry_find(reg, "Base"), "TYP38: the included type is registered");
      long long max = 0;
      anvil_type_def id = anvil_type_resolve(reg, "Id");
      TestBit.is_true(id && anvil_type_def_get_max(id, &max) && max == 5,
                      "TYP38: the root's Id (max 5) overrides the included one (max 9)");
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP38: the override is reported once");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_NAME_COLLISION, anvil_type_diagnostic_get_category(d),
                           "TYP38: as a NAME_COLLISION");
      char out[512] = {0};
      anvil_type_diagnostic_get_message(d, out, sizeof(out));
      TestBit.is_true(strstr(out, "rt_root.types.anvl") && strstr(out, "rt_base.types.anvl"),
                      "TYP38: naming both documents");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ39_root_types_without_includes(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("rt_solo.types.anvl", &doc);
   TestBit.is_not_null(reg, "TYP39: registry loaded");
   if (reg) {
      TestBit.is_not_null(anvil_type_registry_find(reg, "Solo"),
                          "TYP39: a root with @[types] and no includes still yields its own types");
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP39: no diagnostics");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ40_root_without_types_is_unchanged(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = include_registry("ovr_consumer.anvl", &doc);
   TestBit.is_not_null(reg, "TYP40: registry loaded");
   if (reg) {
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP40: a root without @[types] contributes nothing, as before");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

/* TYP41 - FR-2610-anvl-schema-009: a document without @[types] reports a specific load error. */
static void test_typ41_load_without_types_attribute_has_a_code(void) {
   const char *plain = "#!aml\nn := 1;\n";
   anvil_document doc = anvil_load_buffer(plain, strlen(plain));
   anvil_type_err_code err = (anvil_type_err_code)99;
   anvil_type_registry reg = anvil_type_registry_load_ex(doc, &err);
   TestBit.is_null(reg, "TYP41: no @[types], no registry");
   TestBit.is_equal_int(ANVIL_TYPE_ERR_ATTRIBUTE_MISSING, err, "TYP41: the specific code");
   TestBit.is_equal_int(1, (long long)ANVIL_TYPE_ERR_ATTRIBUTE_MISSING, "TYP41: numbered 1");
   TestBit.is_null(anvil_type_registry_load_ex(doc, NULL), "TYP41: out_err is optional");
   TestBit.is_null(anvil_type_registry_load(doc), "TYP41: anvil_type_registry_load still returns NULL");
   anvil_dispose(doc);

   err = (anvil_type_err_code)99;
   TestBit.is_null(anvil_type_registry_load_ex(NULL, &err), "TYP41: NULL document, no registry");
   TestBit.is_equal_int(ANVIL_TYPE_ERR_ATTRIBUTE_MISSING, err, "TYP41: NULL document reports the same code");

   const char *good = "#!aml\n@[types]\nVIN := { type := String; size := 17; };\n";
   doc = anvil_load_buffer(good, strlen(good));
   err = (anvil_type_err_code)99;
   reg = anvil_type_registry_load_ex(doc, &err);
   TestBit.is_not_null(reg, "TYP41: with @[types] a registry is returned");
   TestBit.is_equal_int(ANVIL_TYPE_ERR_NONE, err, "TYP41: and the code is NONE");
   anvil_type_registry_dispose(reg);
   anvil_dispose(doc);
}

/* TYP42 - every public type-registry load code has its own name and a message. */
static void test_typ42_type_error_codes_have_names_and_messages(void) {
   TestBit.is_true(strcmp(anvil_type_err_code_name(ANVIL_TYPE_ERR_NONE), "ANVIL_TYPE_ERR_NONE") == 0, "TYP42: NONE name");
   TestBit.is_true(strcmp(anvil_type_err_code_name(ANVIL_TYPE_ERR_ATTRIBUTE_MISSING), "ANVIL_TYPE_ERR_ATTRIBUTE_MISSING") == 0,
                   "TYP42: ATTRIBUTE_MISSING name");
   const char *m0 = anvil_type_err_code_message(ANVIL_TYPE_ERR_NONE);
   const char *m1 = anvil_type_err_code_message(ANVIL_TYPE_ERR_ATTRIBUTE_MISSING);
   TestBit.is_true(m0 && *m0 && strcmp(m0, "Unknown error") != 0, "TYP42: NONE message");
   TestBit.is_true(m1 && *m1 && strstr(m1, "@[types]") != NULL, "TYP42: the message names the missing attribute");
   TestBit.is_true(strcmp(anvil_type_err_code_name((anvil_type_err_code)99), "ANVIL_TYPE_ERR_UNNAMED") == 0,
                   "TYP42: an unknown value has the placeholder name");
   TestBit.is_true(strcmp(anvil_type_err_code_message((anvil_type_err_code)99), "Unknown error") == 0,
                   "TYP42: and the placeholder message");
}

/* BR-2612-anvl-schema-004 - a Numeric type's `values` members must be numbers */
static void test_typ43_numeric_values_non_numeric_member(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\nFoo := { type := Numeric; values := [1, two, 3]; };\n", &doc);
   TestBit.is_not_null(reg, "TYP43: registry loaded");
   if (reg) {
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP43: one diagnostic");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT,
                           d ? (int)anvil_type_diagnostic_get_category(d) : -1,
                           "TYP43: category is MALFORMED_CONSTRAINT");
      anvil_type_def foo = anvil_type_resolve(reg, "Foo");
      TestBit.is_not_null(foo, "TYP43: the type is still registered");
      TestBit.is_equal_int(0, foo ? (long long)anvil_type_def_get_value_count(foo) : -1,
                           "TYP43: the bad list is treated as not declared");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
   reg = diag_registry("#!aml\n@[types]\nFoo := { type := Numeric; values := [1, 2.0, 1e2, -0]; };\n", &doc);
   if (reg) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP43: numeric members in any spelling are fine");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

/* ---------------------------------------------------------------------- *
 * BR-2612-anvl-schema-003 - a type definition carries items, min_items and
 * max_items, and a registry warns about keys a type does not consume
 * ---------------------------------------------------------------------- */
static void test_typ44_items_and_counts_are_read(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Vec3d := { type := Tuple; items := { type := Numeric; }; min_items := 3; max_items := 3; };\n"
      "Ids := { type := Array; items := { type := String; size := 3; }; max_items := 1; };\n"
      "Plain := { type := String; };\n", &doc);
   TestBit.is_not_null(reg, "TYP44: registry loaded");
   if (reg) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg), "TYP44: no diagnostics");
      anvil_type_def vec = anvil_type_registry_find(reg, "Vec3d");
      long long n = -1;
      TestBit.is_true(anvil_type_def_get_min_items(vec, &n) && n == 3, "TYP44: Vec3d min_items is 3");
      TestBit.is_true(anvil_type_def_get_max_items(vec, &n) && n == 3, "TYP44: Vec3d max_items is 3");
      const char *text = anvil_type_def_items_text(vec);
      TestBit.is_true(text != NULL && strstr(text, "Numeric") != NULL, "TYP44: Vec3d keeps its items rule text");
      TestBit.is_true(text != NULL && anvil_type_def_items_length(vec) == strlen(text), "TYP44: and its length");
      anvil_type_def ids = anvil_type_registry_find(reg, "Ids");
      TestBit.is_false(anvil_type_def_get_min_items(ids, &n), "TYP44: Ids declares no min_items");
      TestBit.is_true(anvil_type_def_get_max_items(ids, &n) && n == 1, "TYP44: Ids max_items is 1");
      anvil_type_def plain = anvil_type_registry_find(reg, "Plain");
      TestBit.is_true(anvil_type_def_items_text(plain) == NULL && anvil_type_def_items_length(plain) == 0 &&
                         !anvil_type_def_get_max_items(plain, &n), "TYP44: a type that declares none has none");
      TestBit.is_true(anvil_type_def_items_text(NULL) == NULL && !anvil_type_def_get_min_items(NULL, &n) &&
                         !anvil_type_def_get_max_items(vec, NULL), "TYP44: NULL-safe");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ45_malformed_items_and_counts_are_diagnosed(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "A := { type := Array; min_items := -1; };\n"
      "B := { type := Array; max_items := 1.5; };\n"
      "C := { type := Array; items := 5; };\n", &doc);
   TestBit.is_not_null(reg, "TYP45: registry loaded");
   if (reg) {
      TestBit.is_equal_int(3, (long long)anvil_type_registry_get_diagnostic_count(reg), "TYP45: one diagnostic each");
      for (size_t i = 0; i < anvil_type_registry_get_diagnostic_count(reg); i++) {
         TestBit.is_equal_int(ANVIL_TYPE_DIAG_MALFORMED_CONSTRAINT,
                              anvil_type_diagnostic_get_category(anvil_type_registry_get_diagnostic(reg, i)),
                              "TYP45: MALFORMED_CONSTRAINT");
      }
      long long n = 0;
      TestBit.is_false(anvil_type_def_get_min_items(anvil_type_registry_find(reg, "A"), &n),
                       "TYP45: a bad min_items is treated as not declared");
      TestBit.is_false(anvil_type_def_get_max_items(anvil_type_registry_find(reg, "B"), &n),
                       "TYP45: a bad max_items is treated as not declared");
      TestBit.is_true(anvil_type_def_items_text(anvil_type_registry_find(reg, "C")) == NULL,
                      "TYP45: a non-object items is treated as not declared");
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_warning_count(reg),
                           "TYP45: items, min_items and max_items are not unknown keys");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ46_conflicting_counts_in_a_type(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "Bad := { type := Tuple; min_items := 3; max_items := 2; };\n"
      "Same := { type := Tuple; min_items := 2; max_items := 2; };\n", &doc);
   TestBit.is_not_null(reg, "TYP46: registry loaded");
   if (reg) {
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_diagnostic_count(reg), "TYP46: one diagnostic");
      anvil_type_diagnostic d = anvil_type_registry_get_diagnostic(reg, 0);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_CONFLICTING_CONSTRAINTS, anvil_type_diagnostic_get_category(d),
                           "TYP46: category is CONFLICTING_CONSTRAINTS");
      char name[16] = "", msg[256] = "";
      anvil_type_diagnostic_get_name(d, name, sizeof name);
      anvil_type_diagnostic_get_message(d, msg, sizeof msg);
      TestBit.is_true(strcmp(name, "Bad") == 0, "TYP46: it names Bad");
      TestBit.is_true(strstr(msg, "'min_items' is greater than 'max_items'") != NULL &&
                         strstr(msg, "no value can satisfy it") != NULL, "TYP46: neutral wording");
      TestBit.is_not_null(anvil_type_registry_find(reg, "Bad"), "TYP46: the type is still registered");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ47_unknown_key_is_a_registry_warning(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry(
      "#!aml\n@[types]\n"
      "P := { type := String; pattern := \"^a\"; size := 3; };\n"
      "D := { type := Numeric; default := 5; descripton := \"typo\"; };\n"
      "Clean := { type := Numeric; min := 0; };\n", &doc);
   TestBit.is_not_null(reg, "TYP47: registry loaded");
   if (reg) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg),
                           "TYP47: an unknown key is not a diagnostic");
      TestBit.is_equal_int(3, (long long)anvil_type_registry_get_warning_count(reg), "TYP47: three warnings");
      const char *keys[3] = {"pattern", "default", "descripton"};
      const char *owner[3] = {"P", "D", "D"};
      for (size_t i = 0; i < 3; i++) {
         anvil_type_diagnostic w = anvil_type_registry_get_warning(reg, i);
         TestBit.is_equal_int(ANVIL_TYPE_DIAG_UNKNOWN_KEY, anvil_type_diagnostic_get_category(w),
                              "TYP47: category is UNKNOWN_KEY");
         char name[16] = "", msg[256] = "", want[64];
         anvil_type_diagnostic_get_name(w, name, sizeof name);
         anvil_type_diagnostic_get_message(w, msg, sizeof msg);
         snprintf(want, sizeof want, "unknown rule key '%s'", keys[i]);
         TestBit.is_true(strcmp(name, owner[i]) == 0 && strstr(msg, want) != NULL, "TYP47: names the type and the key");
      }
      TestBit.is_not_null(anvil_type_registry_find(reg, "P"), "TYP47: the type is still registered");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ48_required_in_a_type_says_it_belongs_on_the_field(void) {
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry("#!aml\n@[types]\nR := { type := String; required := true; };\n", &doc);
   TestBit.is_not_null(reg, "TYP48: registry loaded");
   if (reg) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_diagnostic_count(reg), "TYP48: not a diagnostic");
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_warning_count(reg), "TYP48: one warning");
      anvil_type_diagnostic w = anvil_type_registry_get_warning(reg, 0);
      char msg[256] = "";
      anvil_type_diagnostic_get_message(w, msg, sizeof msg);
      TestBit.is_equal_int(ANVIL_TYPE_DIAG_UNKNOWN_KEY, anvil_type_diagnostic_get_category(w), "TYP48: UNKNOWN_KEY");
      TestBit.is_true(strstr(msg, "'required'") != NULL && strstr(msg, "field rule") != NULL &&
                         strstr(msg, "not enforced") != NULL, "TYP48: says required belongs on the field rule");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ49_warning_accessors_codes_and_bounds(void) {
   TestBit.is_equal_int(5, ANVIL_TYPE_DIAG_UNKNOWN_KEY, "TYP49: UNKNOWN_KEY is appended as 5");
   TestBit.is_equal_int(6, ANVIL_TYPE_DIAG_CONFLICTING_CONSTRAINTS, "TYP49: CONFLICTING_CONSTRAINTS is appended as 6");
   TestBit.is_equal_int(4, ANVIL_TYPE_DIAG_MALFORMED_ENUM_VALUES, "TYP49: existing codes keep their numbers");
   TestBit.is_equal_int(0, (long long)anvil_type_registry_get_warning_count(NULL), "TYP49: count(NULL)");
   TestBit.is_null(anvil_type_registry_get_warning(NULL, 0), "TYP49: get(NULL)");
   anvil_document doc = NULL;
   anvil_type_registry reg = diag_registry("#!aml\n@[types]\nA := { type := String; note := 1; };\nB := { type := Bool; };\n", &doc);
   if (reg) {
      TestBit.is_equal_int(1, (long long)anvil_type_registry_get_warning_count(reg), "TYP49: one warning");
      TestBit.is_null(anvil_type_registry_get_warning(reg, 1), "TYP49: out of bounds is NULL");
      TestBit.is_not_null(anvil_type_registry_get_warning(reg, 0), "TYP49: in bounds is not");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
   reg = diag_registry("#!aml\n@[types]\nA := { type := Object; fields := { a := { type := String; }; }; };\n"
                       "B := { type := enum; values := [x]; nullable := true; };\n", &doc);
   if (reg) {
      TestBit.is_equal_int(0, (long long)anvil_type_registry_get_warning_count(reg),
                           "TYP49: every consumed key is silent: no warnings");
      anvil_type_registry_dispose(reg);
   }
   if (doc) {
      anvil_dispose(doc);
   }
}

static void test_typ50_warnings_through_the_vtable(void) {
   if (!TypeRegistry.get_warning_count || !TypeRegistry.get_warning) {
      TestBit.is_true(false, "TYP50: the TypeRegistry vtable carries the warning accessors");
      return;
   }
   const char *src = "#!aml\n@[types]\nA := { type := String; note := 1; };\n";
   anvil_document doc = Anvil.load_buffer(src, strlen(src));
   anvil_type_registry reg = TypeRegistry.load(doc);
   TestBit.is_not_null(reg, "TYP50: registry loaded");
   if (reg) {
      TestBit.is_equal_int(1, (long long)TypeRegistry.get_warning_count(reg), "TYP50: one warning through the vtable");
      anvil_type_diagnostic w = TypeRegistry.get_warning(reg, 0);
      TestBit.is_true(w != NULL && TypeRegistry.diagnostic_get_category(w) == ANVIL_TYPE_DIAG_UNKNOWN_KEY,
                      "TYP50: the diagnostic accessors read a warning");
      TypeRegistry.dispose(reg);
   }
   Anvil.dispose(doc);
}

int main(void) {
   TestBit.run_ex("TYP01_load_and_find", NULL, test_typ01_load_and_find, th);
   TestBit.run_ex("TYP02_reject_non_types_document", NULL,
                  test_typ02_reject_non_types_document, th);
   TestBit.run_ex("TYP03_null_safety", NULL, test_typ03_null_safety, th);
   TestBit.run_ex("TYP04_constraints", NULL, test_typ04_constraints, th);
   TestBit.run_ex("TYP05_constraint_null_safety", NULL, test_typ05_constraint_null_safety, th);
   TestBit.run_ex("TYP06_load_from_includes", NULL, test_typ06_load_from_includes, th);
   TestBit.run_ex("TYP07_load_from_includes_empty", NULL, test_typ07_load_from_includes_empty, th);
   TestBit.run_ex("TYP08_resolve_native", NULL, test_typ08_resolve_native, th);
   TestBit.run_ex("TYP09_resolve_custom_falls_through", NULL,
                  test_typ09_resolve_custom_falls_through, th);
   TestBit.run_ex("TYP10_resolve_null_safety", NULL, test_typ10_resolve_null_safety, th);
   TestBit.run_ex("TYP11_numeric_constraints_not_truncated", NULL,
                  test_typ11_numeric_constraints_not_truncated, th);
   TestBit.run_ex("TYP12_long_type_names", NULL, test_typ12_long_type_names, th);
   TestBit.run_ex("TYP13_name_collision_reported", NULL,
                  test_typ13_name_collision_reported, th);
   TestBit.run_ex("TYP14_unknown_base_type", NULL,
                  test_typ14_unknown_base_type, th);
   TestBit.run_ex("TYP15_malformed_constraint", NULL,
                  test_typ15_malformed_constraint, th);
   TestBit.run_ex("TYP16_malformed_constraint_variants", NULL,
                  test_typ16_malformed_constraint_variants, th);
   TestBit.run_ex("TYP17_malformed_enum_values", NULL,
                  test_typ17_malformed_enum_values, th);
   TestBit.run_ex("TYP18_clean_registry_has_no_diagnostics", NULL,
                  test_typ18_clean_registry_has_no_diagnostics, th);
   TestBit.run_ex("TYP19_diagnostics_survive_document_disposal", NULL,
                  test_typ19_diagnostics_survive_document_disposal, th);
   TestBit.run_ex("TYP20_diagnostic_null_safety", NULL,
                  test_typ20_diagnostic_null_safety, th);
   TestBit.run_ex("TYP21_document_get_path", NULL, test_typ21_document_get_path, th);
   TestBit.run_ex("TYP22_TRANSITIVE_INCLUDE", NULL, test_typ22_transitive_include, th);
   TestBit.run_ex("TYP23_INCLUDE_CYCLE_TERMINATES", NULL, test_typ23_include_cycle_terminates, th);
   TestBit.run_ex("TYP24_NON_TYPES_DOCUMENT_IS_TRAVERSED", NULL, test_typ24_non_types_document_is_traversed, th);
   TestBit.run_ex("TYP25_CLOSER_DEFINITION_OVERRIDES_DEEPER", NULL, test_typ25_closer_definition_overrides_deeper, th);
   TestBit.run_ex("TYP26_SHARED_INCLUDE_VISITED_ONCE", NULL, test_typ26_shared_include_visited_once, th);

   TestBit.run_ex("TYP27_object_type_fields", NULL, test_typ27_object_type_fields, th);

   TestBit.run_ex("TYP28_nullable_declaration", NULL, test_typ28_nullable_declaration, th);

   TestBit.run_ex("TYP29_numeric_bound_getters", NULL, test_typ29_numeric_bound_getters, th);
   TestBit.run_ex("TYP30_integer_declaration", NULL, test_typ30_integer_declaration, th);

   TestBit.run_ex("TYP31_blob_primitive", NULL, test_typ31_blob_primitive, th);

   TestBit.run_ex("TYP32_format_validators", NULL, test_typ32_format_validators, th);
   TestBit.run_ex("TYP33_format_declaration", NULL, test_typ33_format_declaration, th);

   TestBit.run_ex("TYP34_TYPE_REGISTRY_VTABLE_MATCHES_FLAT_AND_IS_COMPLETE", NULL,
                  test_typ34_type_registry_vtable_matches_flat_and_is_complete, th);
   TestBit.run_ex("TYP35_TYPE_REGISTRY_VTABLE_ROUND_TRIP", NULL,
                  test_typ35_type_registry_vtable_round_trip, th);

   TestBit.run_ex("TYP36_ENUM_LABEL_WITH_NUL", NULL, test_typ36_enum_label_with_nul, th);
   TestBit.run_ex("TYP37_NUL_IN_IDENTIFIER_POSITIONS_IS_MALFORMED", NULL,
                  test_typ37_nul_in_identifier_positions_is_malformed, th);
   TestBit.run_ex("TYP38_root_types_are_included", NULL, test_typ38_root_types_are_included, th);
   TestBit.run_ex("TYP39_root_types_without_includes", NULL, test_typ39_root_types_without_includes, th);
   TestBit.run_ex("TYP40_root_without_types_is_unchanged", NULL, test_typ40_root_without_types_is_unchanged, th);
   TestBit.run_ex("TYP41_load_without_types_attribute_has_a_code", NULL,
                  test_typ41_load_without_types_attribute_has_a_code, th);
   TestBit.run_ex("TYP42_type_error_codes_have_names_and_messages", NULL,
                  test_typ42_type_error_codes_have_names_and_messages, th);
   TestBit.run_ex("TYP43_numeric_values_non_numeric_member", NULL,
                  test_typ43_numeric_values_non_numeric_member, th);
   TestBit.run_ex("TYP44_ITEMS_AND_COUNTS_ARE_READ", NULL, test_typ44_items_and_counts_are_read, th);
   TestBit.run_ex("TYP45_MALFORMED_ITEMS_AND_COUNTS_ARE_DIAGNOSED", NULL,
                  test_typ45_malformed_items_and_counts_are_diagnosed, th);
   TestBit.run_ex("TYP46_CONFLICTING_COUNTS_IN_A_TYPE", NULL, test_typ46_conflicting_counts_in_a_type, th);
   TestBit.run_ex("TYP47_UNKNOWN_KEY_IS_A_REGISTRY_WARNING", NULL, test_typ47_unknown_key_is_a_registry_warning, th);
   TestBit.run_ex("TYP48_REQUIRED_IN_A_TYPE_BELONGS_ON_THE_FIELD", NULL,
                  test_typ48_required_in_a_type_says_it_belongs_on_the_field, th);
   TestBit.run_ex("TYP49_WARNING_ACCESSORS_CODES_AND_BOUNDS", NULL, test_typ49_warning_accessors_codes_and_bounds, th);
   TestBit.run_ex("TYP50_WARNINGS_THROUGH_THE_VTABLE", NULL, test_typ50_warnings_through_the_vtable, th);

   return TestBit.report();
}
