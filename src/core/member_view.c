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

// The slots of a view's members are the keys of a compressed binary tree (a crit-bit tree) shared along a chain: every
// internal node has two children, so a walk of n members visits fewer than n nodes. A level's members take the slots
// above its base's, the first member highest: index order is descending slot. A reference is 0 (empty), a leaf
// (LEAF | statement number, from 1) or a node number (from 1).
#define LEAF 0x80000000u

typedef struct {
   uint32_t child[2]; // the slots with `bit` clear, and set
   uint32_t count;    // leaves below
   uint32_t prefix;   // the slot bits above `bit`, the same in every leaf below
   uint32_t bit;
} view_node;

struct anvl_view_t {
   const anvl_views_t *set;
   uint32_t base;       // the id of the base's view, ANVL_VIEW_NONE for none
   uint32_t first, own; // its own members: set->stmts[first .. first + own)
   uint32_t root;       // the tree of all its members, own and inherited
   uint32_t top;        // the first slot above its members
   uint32_t count;
};

struct anvl_views_t {
   anvl_view *views;
   size_t n, cap;
   anvl_statement *stmts; // every view's own members, in the order added
   size_t stmt_n, stmt_cap;
   uint32_t *slots; // by statement number - 1
   view_node *nodes; // nodes[0] is unused
   size_t node_n, node_cap;
   size_t mark; // nodes from this one on belong to the view being built, which may change them in place
   bool sealed, failed;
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

static uint32_t slot_of(const anvl_views_t *set, uint32_t leaf) { return set->slots[(leaf & ~LEAF) - 1]; }

static uint32_t count_of(const anvl_views_t *set, uint32_t ref) {
   return ref == 0 ? 0 : ref & LEAF ? 1 : set->nodes[ref].count;
}

static uint32_t above(uint32_t key, uint32_t bit) { return key & ~(bit | (bit - 1)); }

// Stores `node`: in place over `at` when this view made it, else as a new node (0 when out of memory).
static uint32_t put_node(anvl_views_t *set, uint32_t at, view_node node) {
   if (at == 0 || at < set->mark) {
      if (!reserve((void **)&set->nodes, &set->node_cap, set->node_n + 1, sizeof *set->nodes)) {
         set->failed = true;
         return 0;
      }
      at = (uint32_t)set->node_n++;
   }
   set->nodes[at] = node;
   return at;
}

// The tree `ref` with the leaf `leaf` at the slot `key`, which it does not hold. The depth is at most 32.
static uint32_t tree_insert(anvl_views_t *set, uint32_t ref, uint32_t key, uint32_t leaf) {
   if (ref == 0) {
      return leaf;
   }
   view_node node = ref & LEAF ? (view_node){0} : set->nodes[ref];
   uint32_t other = ref & LEAF ? slot_of(set, ref) : node.prefix;
   if (!(ref & LEAF) && above(key, node.bit) == node.prefix) {
      int side = (key & node.bit) != 0;
      node.child[side] = tree_insert(set, node.child[side], key, leaf);
      node.count++;
      return put_node(set, ref, node);
   }
   uint32_t bit = 0x80000000u >> __builtin_clz(key ^ other); // the highest bit they differ in
   int side = (key & bit) != 0;
   view_node join = {.count = count_of(set, ref) + 1, .prefix = above(key, bit), .bit = bit};
   join.child[side] = leaf;
   join.child[!side] = ref;
   return put_node(set, 0, join);
}

// Builds the view `id` over its base, which is built.
static void build(anvl_views_t *set, uint32_t id) {
   anvl_view *view = &set->views[id];
   uint32_t below = view->base == ANVL_VIEW_NONE ? 0 : set->views[view->base].top;
   view->root = view->base == ANVL_VIEW_NONE ? 0 : set->views[view->base].root;
   view->top = below + view->own;
   set->mark = set->node_n;
   for (uint32_t i = 0; i < view->own; i++) {
      uint32_t at = view->first + i;
      set->slots[at] = view->top - 1 - i;
      view->root = tree_insert(set, view->root, set->slots[at], LEAF | (at + 1));
   }
   view->count = count_of(set, view->root);
}

anvl_views anvl_views_new(void) { return calloc(1, sizeof(anvl_views_t)); }

void anvl_views_dispose(anvl_views views) {
   if (views) {
      free(views->views);
      free(views->stmts);
      free(views->slots);
      free(views->nodes);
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
   views->views[views->n] = (anvl_view){.set = views, .base = base, .first = (uint32_t)views->stmt_n, .own = (uint32_t)own};
   views->stmt_n += own;
   return (uint32_t)views->n++;
}

bool anvl_views_seal(anvl_views views) {
   if (!views || views->sealed) {
      return false;
   }
   views->sealed = true;
   views->slots = malloc((views->stmt_n + 1) * sizeof *views->slots);
   views->node_n = 1;
   views->failed = !views->slots || !reserve((void **)&views->nodes, &views->node_cap, 1, sizeof *views->nodes);
   for (size_t id = 0; !views->failed && id < views->n; id++) {
      build(views, (uint32_t)id); // a base has a lower id than what derives from it
   }
   views->sealed = !views->failed;
   return views->sealed;
}

const anvl_view *anvl_views_get(anvl_views views, uint32_t id) {
   return views && views->sealed && id < views->n ? &views->views[id] : NULL;
}

usize anvl_views_bytes(anvl_views views) {
   return views ? sizeof *views + views->n * sizeof *views->views + views->stmt_n * (sizeof *views->stmts + sizeof *views->slots) +
                     views->node_n * sizeof *views->nodes
                : 0;
}

usize anvl_view_count(const anvl_view *view) { return view ? view->count : 0; }

anvl_statement anvl_view_at(const anvl_view *view, usize index) {
   if (!view || index >= view->count) {
      return NULL;
   }
   const anvl_views_t *set = view->set;
   if (index < view->own) {
      return set->stmts[view->first + index];
   }
   uint32_t ref = view->root;
   while (!(ref & LEAF)) { // the highest slots first
      const view_node *node = &set->nodes[ref];
      uint32_t high = count_of(set, node->child[1]);
      ref = node->child[index < high];
      index -= index < high ? 0 : high;
   }
   return set->stmts[(ref & ~LEAF) - 1];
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

anvl_view_cursor anvl_view_walk(const anvl_view *view) {
   anvl_view_cursor cursor = {.view = view};
   if (view && view->root) {
      cursor.stack[cursor.depth++] = view->root;
   }
   return cursor;
}

bool anvl_view_next(anvl_view_cursor *cursor, anvl_statement *out) {
   if (cursor->depth == 0) {
      return false;
   }
   const anvl_views_t *set = cursor->view->set;
   uint32_t ref = cursor->stack[--cursor->depth];
   while (!(ref & LEAF)) {
      cursor->stack[cursor->depth++] = set->nodes[ref].child[0];
      ref = set->nodes[ref].child[1];
   }
   *out = set->stmts[(ref & ~LEAF) - 1];
   return true;
}
