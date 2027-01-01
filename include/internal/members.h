/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * members.h - the seam for an object's members (BR-2612-anvl-resolve-001)*
 * ---------------------------------------------------------------------- *
 * Internal. The only code that may touch anvl_value.object, an array's   *
 * collection.items and anvl_statement.own_body                           *
 * (scripts/check-member-seam.sh). A derived object's own list holds only *
 * what its text declares; Resolution attaches a view                     *
 * (internal/member_view.h) that answers for the whole object. Every      *
 * function below answers for the whole object unless it says "own".      *
 * ********************************************************************** */
#pragma once

#include "internal/member_view.h"
#include "internal/module.h"
#include "internal/source.h"
#include <string.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations" // the marked fields are this file's alone
#endif

// An object's members as a handle, taken once for a loop over many of them: reading them through the value would
// load the list from it again after every call.
typedef struct {
   list own;
   const anvl_view *view; // answers for a derived object; NULL: `own` does
} anvl_member_set;

typedef struct {
   anvl_member_set set;
   usize next, count;     // the walk of an own list
   anvl_view_cursor walk; // the walk of a view
} anvl_member_cursor;

static inline anvl_member_set anvl_members_of(const anvl_value_t *obj) {
   return (anvl_member_set){obj->object.own, obj->object.view};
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
   return (anvl_member_set){obj->object.own, NULL};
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

// A forward walk of an object value's members, in index order: a whole walk is O(count).
static inline anvl_member_cursor anvl_members_cursor(const anvl_value_t *obj) {
   anvl_member_cursor cursor;
   cursor.set = anvl_members_of(obj);
   cursor.next = 0;
   cursor.count = 0;
   if (cursor.set.view) {
      cursor.walk = anvl_view_walk(cursor.set.view);
   } else {
      cursor.count = List.size(cursor.set.own);
   }
   return cursor;
}

static inline bool anvl_members_next(anvl_member_cursor *cursor, anvl_statement *out) {
   if (cursor->set.view) {
      return anvl_view_next(&cursor->walk, out);
   }
   if (cursor->next >= cursor->count) {
      return false;
   }
   *out = anvl_member_set_at(cursor->set, cursor->next++);
   return true;
}

// The object value of a statement (a block body, or an object after ':='); NULL when it has none.
static inline anvl_value anvl_statement_object(const anvl_statement_t *stmt) {
   anvl_value value = stmt->value; // a block statement has a synthesized object value sharing its body
   return value && value->type == ANVL_VALUE_OBJECT ? value : NULL; // its own list may be empty (NULL)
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

// Gives an object value its own member list.
static inline void anvl_members_adopt(anvl_value_t *obj, list statements) {
   obj->object.own = statements;
}

// Gives a block statement its parsed body.
static inline void anvl_members_adopt_body(anvl_statement_t *stmt, list body) {
   stmt->own_body = body;
}

// Gives `value`, a block statement's synthesized object value, the list of its body.
static inline void anvl_members_share_body(anvl_value_t *value, const anvl_statement_t *stmt) {
   value->object.own = stmt->own_body;
}

// Gives a derived object value the view that answers for it.
static inline void anvl_members_attach(anvl_value_t *obj, const anvl_view *view) {
   obj->object.view = view;
}

// The view that answers for the attributes of the derived statement whose value `obj` is (its own, then those it
// inherits); NULL for a statement that reads its own list.
static inline const anvl_view *anvl_members_attribute_view(const anvl_value_t *obj) {
   return obj->object.attrs;
}

// Gives a derived object value the view of its statement's attributes.
static inline void anvl_members_attach_attributes(anvl_value_t *obj, const anvl_view *view) {
   obj->object.attrs = view;
}

// Releases an object value's own member list (not the members: the arena owns them; not the view: the context does).
static inline void anvl_members_dispose(anvl_value_t *obj) {
   List.dispose(obj->object.own);
}

// Releases the body of a statement that no value shares: a block statement that never got one.
static inline void anvl_members_dispose_body(const anvl_statement_t *stmt) {
   if (stmt->own_body && !(stmt->kind == ANVL_STMT_OBJECT_BLOCK && stmt->value)) {
      List.dispose(stmt->own_body);
   }
}

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
