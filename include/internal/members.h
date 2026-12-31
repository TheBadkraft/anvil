/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * members.h - the seam for an object's members (BR-2612-anvl-resolve-001)*
 * ---------------------------------------------------------------------- *
 * Internal. The only code that may touch anvl_value.object.statements    *
 * and anvl_statement.body (scripts/check-member-seam.sh).                *
 * ********************************************************************** */
#pragma once

#include "internal/module.h"
#include "internal/source.h"
#include <string.h>

typedef struct {
   const anvl_value_t *obj;
   usize next, count;
} anvl_member_cursor;

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations" // the two fields are this file's alone
#endif

// The number of members of an object value.
static inline usize anvl_members_count(const anvl_value_t *obj) {
   return List.size(obj->object.statements);
}

// The member at `index` of an object value; NULL when out of range.
static inline anvl_statement anvl_members_at(const anvl_value_t *obj, usize index) {
   anvl_statement stmt = NULL;
   List.get(obj->object.statements, index, (object *)&stmt);
   return stmt;
}

// The first member named by the `len` bytes at `name`; NULL when there is none.
static inline anvl_statement anvl_members_find(const anvl_value_t *obj, const char *name, usize len) {
   usize count = anvl_members_count(obj);
   for (usize i = 0; i < count; i++) {
      anvl_statement stmt = anvl_members_at(obj, i);
      if (stmt && stmt->name.start && Source.slice_length(stmt->name) == len && (len == 0 || memcmp(stmt->name.start, name, len) == 0)) {
         return stmt;
      }
   }
   return NULL;
}

// A forward walk of an object value's members, in index order.
static inline anvl_member_cursor anvl_members_cursor(const anvl_value_t *obj) {
   return (anvl_member_cursor){obj, 0, anvl_members_count(obj)};
}

static inline bool anvl_members_next(anvl_member_cursor *cursor, anvl_statement *out) {
   if (cursor->next >= cursor->count) {
      return false;
   }
   *out = anvl_members_at(cursor->obj, cursor->next++);
   return true;
}

// The object value holding a statement's members (a block body, or an object after ':='); NULL when it has none.
static inline anvl_value anvl_statement_object(const anvl_statement_t *stmt) {
   anvl_value value = stmt->value; // a block statement has a synthesized object value sharing its body
   return value && value->type == ANVL_VALUE_OBJECT && value->object.statements ? value : NULL;
}

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
