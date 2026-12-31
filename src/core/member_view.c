/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * member_view.c - Views of inherited members                             *
 * (BR-2612-anvl-resolve-001 phase 2). See internal/member_view.h.        *
 * ********************************************************************** */

#include "internal/member_view.h"
#include "internal/members.h"
// ----------------
#include <stdlib.h>
#include <string.h>

struct anvl_view_t {
   const anvl_views_t *set;
   uint32_t base;       // the id of the base's view, ANVL_VIEW_NONE for none
   uint32_t first, own; // its own members: set->stmts[first .. first + own)
};

struct anvl_views_t {
   anvl_view *views;
   size_t n, cap;
   anvl_statement *stmts; // every view's own members, in the order added
   size_t stmt_n, stmt_cap;
   bool sealed;
};

// Makes room for `need` items of `size` bytes, ids staying below 2^31. false when it cannot.
static bool reserve(void **items, size_t *cap, size_t need, size_t size) {
   if (need <= *cap) {
      return true;
   }
   size_t grown = *cap ? *cap * 2 : 16;
   grown = grown < need ? need : grown;
   void *p = need < INT32_MAX ? realloc(*items, grown * size) : NULL;
   if (!p) {
      return false;
   }
   *items = p;
   *cap = grown;
   return true;
}

anvl_views anvl_views_new(void) { return calloc(1, sizeof(anvl_views_t)); }

void anvl_views_dispose(anvl_views views) {
   if (views) {
      free(views->views);
      free(views->stmts);
      free(views);
   }
}

uint32_t anvl_views_add(anvl_views views, const anvl_value_t *obj, uint32_t base) {
   if (!views || views->sealed || (base != ANVL_VIEW_NONE && base >= views->n)) {
      return ANVL_VIEW_NONE;
   }
   size_t own = obj ? anvl_members_count(obj) : 0;
   if (!reserve((void **)&views->views, &views->cap, views->n + 1, sizeof *views->views) ||
       !reserve((void **)&views->stmts, &views->stmt_cap, views->stmt_n + own, sizeof *views->stmts)) {
      return ANVL_VIEW_NONE;
   }
   for (size_t i = 0; i < own; i++) {
      views->stmts[views->stmt_n + i] = anvl_members_at(obj, i);
   }
   views->views[views->n] = (anvl_view){views, base, (uint32_t)views->stmt_n, (uint32_t)own};
   views->stmt_n += own;
   return (uint32_t)views->n++;
}

bool anvl_views_seal(anvl_views views) {
   if (!views || views->sealed) {
      return false;
   }
   views->sealed = true;
   return true;
}

const anvl_view *anvl_views_get(anvl_views views, uint32_t id) {
   return views && views->sealed && id < views->n ? &views->views[id] : NULL;
}

usize anvl_views_bytes(anvl_views views) {
   return views ? sizeof *views + views->n * sizeof *views->views + views->stmt_n * sizeof *views->stmts : 0;
}

usize anvl_view_count(const anvl_view *view) { return view ? view->own : 0; }

anvl_statement anvl_view_at(const anvl_view *view, usize index) {
   return view && index < view->own ? view->set->stmts[view->first + index] : NULL;
}

anvl_statement anvl_view_find(const anvl_view *view, const char *name, usize len) {
   for (usize i = 0; view && i < view->own; i++) {
      anvl_statement stmt = view->set->stmts[view->first + i];
      if (stmt && stmt->name.start && Source.slice_length(stmt->name) == len && (len == 0 || memcmp(stmt->name.start, name, len) == 0)) {
         return stmt;
      }
   }
   return NULL;
}

anvl_view_cursor anvl_view_walk(const anvl_view *view) { return (anvl_view_cursor){.view = view}; }

bool anvl_view_next(anvl_view_cursor *cursor, anvl_statement *out) {
   anvl_statement stmt = anvl_view_at(cursor->view, cursor->depth);
   if (!stmt) {
      return false;
   }
   cursor->depth++;
   *out = stmt;
   return true;
}
