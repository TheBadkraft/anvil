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

#include "internal/member_view.h"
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

// An object's members as a handle, taken once for a loop over many of them: reading them through the value would
// load the list from it again after every call.
typedef struct {
   list own;
   const anvl_view *view; // answers for a derived object; NULL: `own` does
} anvl_member_set;

static inline anvl_member_set anvl_members_of(const anvl_value_t *obj) {
   return (anvl_member_set){obj->object.statements, obj->object.view};
}

static inline usize anvl_member_set_count(anvl_member_set set) {
   return set.view ? anvl_view_count(set.view) : List.size(set.own);
}

static inline anvl_statement anvl_member_set_at(anvl_member_set set, usize index) {
   anvl_statement stmt = NULL;
   if (set.view) {
      return anvl_view_at(set.view, index);
   }
   List.get(set.own, index, (object *)&stmt);
   return stmt;
}

// The members an object value's own text declares, without any it inherits.
static inline anvl_member_set anvl_members_own(const anvl_value_t *obj) {
   return (anvl_member_set){obj->object.statements, NULL};
}

// The view that answers for a derived object value; NULL for one that reads its own list.
static inline const anvl_view *anvl_members_view(const anvl_value_t *obj) {
   return obj->object.view;
}

// The number of members of an object value.
static inline usize anvl_members_count(const anvl_value_t *obj) {
   return anvl_member_set_count(anvl_members_of(obj));
}

// The member at `index` of an object value; NULL when out of range.
static inline anvl_statement anvl_members_at(const anvl_value_t *obj, usize index) {
   return anvl_member_set_at(anvl_members_of(obj), index);
}

// The first member named by the `len` bytes at `name`; NULL when there is none.
static inline anvl_statement anvl_members_find(const anvl_value_t *obj, const char *name, usize len) {
   if (obj->object.view) {
      return anvl_view_find(obj->object.view, name, len);
   }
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

// The elements of an array or tuple value; NULL for any other. An object's list shares their place in the value's union,
// so the field is this file's too.
static inline list anvl_elements(const anvl_value_t *v) {
   return v->type == ANVL_VALUE_ARRAY || v->type == ANVL_VALUE_TUPLE ? v->collection.items : NULL;
}

// Construction and disposal, for the parser and the context.

// Gives an array or tuple value its element list.
static inline void anvl_elements_adopt(anvl_value_t *v, list items) {
   v->collection.items = items;
}

// Gives an object value its member list.
static inline void anvl_members_adopt(anvl_value_t *obj, list statements) {
   obj->object.statements = statements;
}

// Gives a block statement its parsed body, and `value`, its synthesized object value, the same list.
static inline void anvl_members_adopt_body(anvl_statement_t *stmt, list body) {
   stmt->body = body;
}

static inline void anvl_members_share_body(anvl_value_t *value, const anvl_statement_t *stmt) {
   value->object.statements = stmt->body;
}

// Gives a derived object value the view that answers for it.
static inline void anvl_members_attach(anvl_value_t *obj, const anvl_view *view) {
   obj->object.view = view;
}

// Appends a member to an object value (inheritance merge).
static inline void anvl_members_append(anvl_value_t *obj, anvl_statement_t *stmt) {
   List.append(obj->object.statements, stmt);
}

// Releases an object value's member list (not the members: the arena owns them).
static inline void anvl_members_dispose(anvl_value_t *obj) {
   List.dispose(obj->object.statements);
}

// Releases the body of a statement that no value shares: a block statement that never got one.
static inline void anvl_members_dispose_body(const anvl_statement_t *stmt) {
   if (stmt->body && !(stmt->kind == ANVL_STMT_OBJECT_BLOCK && stmt->value)) {
      List.dispose(stmt->body);
   }
}

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
