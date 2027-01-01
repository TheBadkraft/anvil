/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * member_view.c - Views of inherited members                             *
 * (BR-2612-anvl-resolve-001 phase 2). See internal/member_view.h.        *
 * ********************************************************************** */

#include "internal/member_view.h"
#include "internal/keyed_hash.h"
#include "internal/members.h"
// ----------------
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

// The slots of a view's members are the keys of a compressed binary tree (a crit-bit tree) shared along a chain: every
// internal node has two children, so a walk of n members visits fewer than n nodes. A level's members take the slots
// above its base's, the first member highest: index order is descending slot. A reference is 0 (empty), a leaf
// (LEAF | statement number, from 1) or a node number (from 1).
#define LEAF 0x80000000u

// A set in which no view can have more members than SMALL (its own and its base's, added up along the chain) has
// neither trees nor a name index. A view is then its own members, its base, and a mask of the base's members it
// overrides; count, at and find follow the chain, which is at most SMALL views long. Many small derived objects are
// the common shape, and the trees and the index cost them more than the chain does. At most 32: the mask's bits.
#define SMALL 16

typedef struct {
   uint32_t child[2]; // the slots with `bit` clear, and set
   uint32_t count;    // leaves below
   uint32_t prefix;   // the slot bits above `bit`, the same in every leaf below
   uint32_t bit;
} view_node;

// A member name, hashed once: the key is that of statement `named`; `live` is its statement on the path being built.
typedef struct {
   uint32_t named, live; // statement numbers, 0 for none
} view_name;

// The name index. A name's entries, in preorder position, say which statement it means from there on: the nearest
// definition on the way up from a view is the last entry at or before the view's position.
typedef struct {
   uint32_t pos, stmt; // stmt: a statement number, 0 for none
} view_entry;

typedef struct {
   uint32_t name;
   view_entry entry;
} view_event; // while sealing: the entries in the order made, before they are grouped by name

struct anvl_view_t {
   const anvl_views_t *set;
   uint32_t base;       // the id of the base's view, ANVL_VIEW_NONE for none
   uint32_t first, own; // its own members: set->stmts[first .. first + own)
   uint32_t root;       // the tree of all its members, own and inherited; in a small set, the mask over the base's
   uint32_t top;        // the first slot above its members
   uint32_t count;
   uint32_t pos; // its position in the preorder of the inheritance forest
};

struct anvl_views_t {
   anvl_view *views;
   size_t n, cap;
   const void **stmts;    // every view's own members (statements, or a set of attributes' attributes), in the order added
   size_t stmt_n, stmt_cap;
   size_t key_at; // where an item's name slice lies in it
   const void **owners; // an attribute set: by item number - 1, the statement that writes the attribute
   size_t owner_cap;
   anvl_views_t *attributes; // the companion set of attributes, NULL until asked for
   uint32_t *slots; // while sealing, by statement number - 1
   view_node *nodes; // nodes[0] is unused
   size_t node_n, node_cap;
   size_t mark; // nodes from this one on belong to the view being built, which may change them in place
   view_name *names; // open addressing, a power of two of them, at most half full
   size_t name_cap;
   uint32_t *name_of, *shadowed; // while sealing, by statement number - 1: its name, and the live one it hid
   view_entry *entries; // a name's are entries[from[name] .. from[name + 1])
   uint32_t *from;
   size_t entry_n;
   view_event *events; // while sealing
   size_t event_n;
   uint32_t visited; // views placed in preorder
   bool large;       // some view can have more than SMALL members: the set keeps trees and a name index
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

// Gives back the room `reserve` took ahead: the set does not grow once sealed.
static void trim(void **items, size_t *cap, size_t need, size_t size) {
   void *p = need && need < *cap ? realloc(*items, need * size) : NULL;
   if (p) {
      *items = p;
      *cap = need;
   }
}

static anvl_slice key_of(const anvl_views_t *set, uint32_t item) {
   return *(const anvl_slice *)(const void *)((const char *)set->stmts[item] + set->key_at);
}

static bool named(const anvl_views_t *set, uint32_t item, const char *name, size_t len) {
   anvl_slice key = key_of(set, item);
   return Source.slice_length(key) == len && (len == 0 || memcmp(key.start, name, len) == 0);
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

// The tree `ref` without the slot `key`, which it holds.
static uint32_t tree_erase(anvl_views_t *set, uint32_t ref, uint32_t key) {
   if (ref == 0 || ref & LEAF) {
      return 0;
   }
   view_node node = set->nodes[ref];
   int side = (key & node.bit) != 0;
   node.child[side] = tree_erase(set, node.child[side], key);
   if (node.child[side] == 0) {
      return node.child[!side]; // a node has two children or does not exist
   }
   node.count--;
   return put_node(set, ref, node);
}

// The member at `index`, below the view's count, of a view of a small set: its item number.
static uint32_t small_at(const anvl_views_t *set, const anvl_view *view, uint32_t index) {
   while (index >= view->own) {
      uint32_t kept = ~view->root; // the base's members this view does not override
      for (index -= view->own; index > 0; index--) {
         kept &= kept - 1;
      }
      index = (uint32_t)__builtin_ctz(kept);
      view = &set->views[view->base];
   }
   return view->first + index;
}

// Where the `len` bytes at `name` are in the table: their entry, or the empty one they would take.
static uint32_t name_at(const anvl_views_t *set, const char *name, size_t len) {
   size_t mask = set->name_cap - 1;
   size_t at = (size_t)anvl_keyed_hash(name, len) & mask; // keyed: no input can choose the collisions
   while (set->names[at].named && !named(set, set->names[at].named - 1, name, len)) {
      at = (at + 1) & mask;
   }
   return (uint32_t)at;
}

static void note(anvl_views_t *set, uint32_t name, uint32_t stmt) {
   set->events[set->event_n++] = (view_event){name, {set->visited, stmt}}; // two per member at most
}

// Groups the events by name, keeping the order they were made in: by position.
static bool index_names(anvl_views_t *set) {
   set->from = calloc(set->name_cap + 1, sizeof *set->from);
   set->entries = malloc((set->event_n + 1) * sizeof *set->entries);
   if (!set->from || !set->entries) {
      return false;
   }
   for (size_t i = 0; i < set->event_n; i++) {
      set->from[set->events[i].name]++;
   }
   for (size_t name = 1; name <= set->name_cap; name++) {
      set->from[name] += set->from[name - 1];
   }
   for (size_t i = set->event_n; i > 0; i--) {
      set->entries[--set->from[set->events[i - 1].name]] = set->events[i - 1].entry;
   }
   set->entry_n = set->event_n;
   return true;
}

// Builds the view `id` over its base, which is built: the names live are those of the base's view.
static void build(anvl_views_t *set, uint32_t id) {
   anvl_view *view = &set->views[id];
   uint32_t below = view->base == ANVL_VIEW_NONE ? 0 : set->views[view->base].top;
   view->root = view->base == ANVL_VIEW_NONE ? 0 : set->views[view->base].root;
   view->top = below + view->own;
   set->mark = set->node_n;
   view->pos = set->visited++;
   for (uint32_t i = 0; i < view->own; i++) {
      uint32_t at = view->first + i;
      anvl_slice name = key_of(set, at);
      view_name *entry = &set->names[set->name_of[at] = name_at(set, name.start, Source.slice_length(name))];
      entry->named = entry->named ? entry->named : at + 1;
      if (entry->live) { // overridden: the base's member leaves this view
         view->root = tree_erase(set, view->root, set->slots[entry->live - 1]);
      }
      set->shadowed[at] = entry->live;
      entry->live = at + 1;
      note(set, set->name_of[at], at + 1);
      set->slots[at] = view->top - 1 - i;
      view->root = tree_insert(set, view->root, set->slots[at], LEAF | (at + 1));
   }
   view->count = count_of(set, view->root);
}

// The path leaves the view `id`: its base's names are live again.
static void leave(anvl_views_t *set, uint32_t id) {
   const anvl_view *view = &set->views[id];
   for (uint32_t i = view->own; i > 0; i--) {
      uint32_t at = view->first + i - 1;
      set->names[set->name_of[at]].live = set->shadowed[at];
      note(set, set->name_of[at], set->shadowed[at]); // from the next position on
   }
}

// Builds every view in preorder of the inheritance forest, so the live names follow the path.
static bool build_forest(anvl_views_t *set) {
   uint32_t n = (uint32_t)set->n;
   uint32_t *child = malloc((n + 1) * sizeof *child), *sibling = malloc((n + 1) * sizeof *sibling);
   bool ok = child && sibling;
   for (uint32_t id = 0; ok && id < n; id++) {
      child[id] = sibling[id] = ANVL_VIEW_NONE;
   }
   for (uint32_t id = n; ok && id > 0; id--) {
      uint32_t base = set->views[id - 1].base;
      if (base != ANVL_VIEW_NONE) {
         sibling[id - 1] = child[base];
         child[base] = id - 1;
      }
   }
   for (uint32_t root = 0; ok && !set->failed && root < n; root++) {
      if (set->views[root].base != ANVL_VIEW_NONE) {
         continue;
      }
      for (uint32_t id = root; id != ANVL_VIEW_NONE;) {
         build(set, id);
         if (child[id] != ANVL_VIEW_NONE) {
            id = child[id];
            continue;
         }
         for (leave(set, id); id != root && sibling[id] == ANVL_VIEW_NONE; leave(set, id)) {
            id = set->views[id].base;
         }
         id = id == root ? ANVL_VIEW_NONE : sibling[id];
      }
   }
   free(child);
   free(sibling);
   return ok && !set->failed;
}

anvl_views anvl_views_new(void) {
   anvl_views_t *set = calloc(1, sizeof *set);
   if (set) {
      set->key_at = offsetof(anvl_statement_t, name);
   }
   return set;
}

anvl_views anvl_views_attributes(anvl_views views) {
   if (!views || views->attributes) {
      return views ? views->attributes : NULL;
   }
   views->attributes = calloc(1, sizeof *views->attributes); // key_at 0: an attribute's key is its first member
   return views->attributes;
}

void anvl_views_dispose(anvl_views views) {
   if (views) {
      anvl_views_dispose(views->attributes);
      free(views->views);
      free(views->stmts);
      free(views->owners);
      free(views->slots);
      free(views->nodes);
      free(views->names);
      free(views->entries);
      free(views->from);
      free(views);
   }
}

// Adds a view of `own` items, which the caller then stores at set->stmts[first .. first + own).
static uint32_t add_view(anvl_views views, size_t own, uint32_t base) {
   if (!views || views->sealed || (base != ANVL_VIEW_NONE && base >= views->n)) {
      return ANVL_VIEW_NONE;
   }
   if (!reserve((void **)&views->views, &views->cap, views->n + 1, sizeof *views->views) ||
       !reserve((void **)&views->stmts, &views->stmt_cap, views->stmt_n + own, sizeof *views->stmts)) {
      return ANVL_VIEW_NONE;
   }
   size_t top = own + (base == ANVL_VIEW_NONE ? 0 : views->views[base].top); // the most members it can have
   views->large = views->large || top > SMALL;
   views->views[views->n] = (anvl_view){
       .set = views, .base = base, .first = (uint32_t)views->stmt_n, .own = (uint32_t)own, .top = (uint32_t)top};
   views->stmt_n += own;
   return (uint32_t)views->n++;
}

uint32_t anvl_views_add(anvl_views views, const anvl_value_t *obj, uint32_t base) {
   anvl_member_set set = obj ? anvl_members_own(obj) : (anvl_member_set){0};
   size_t own = obj ? anvl_member_set_count(set) : 0;
   uint32_t id = add_view(views, own, base);
   for (size_t i = 0; id != ANVL_VIEW_NONE && i < own; i++) {
      views->stmts[views->views[id].first + i] = anvl_member_set_at(set, i);
   }
   return id;
}

uint32_t anvl_views_add_attributes(anvl_views views, list attributes, const void *owner, uint32_t base) {
   size_t own = attributes ? List.size(attributes) : 0;
   if (!views || !reserve((void **)&views->owners, &views->owner_cap, views->stmt_n + own, sizeof *views->owners)) {
      return ANVL_VIEW_NONE;
   }
   uint32_t id = add_view(views, own, base);
   for (size_t i = 0; id != ANVL_VIEW_NONE && i < own; i++) {
      object item = NULL;
      List.get(attributes, i, &item);
      views->stmts[views->views[id].first + i] = item;
      views->owners[views->views[id].first + i] = owner;
   }
   return id;
}

// The name index's room, all at once.
static bool name_room(anvl_views_t *set, size_t members) {
   for (set->name_cap = 16; set->name_cap < members * 2;) {
      set->name_cap *= 2;
   }
   set->names = calloc(set->name_cap, sizeof *set->names);
   set->name_of = malloc(members * sizeof *set->name_of);
   set->shadowed = malloc(members * sizeof *set->shadowed);
   set->events = malloc(members * 2 * sizeof *set->events);
   return set->names && set->name_of && set->shadowed && set->events;
}

// Builds every view of a small set, in the order added: a base is built before what derives from it.
static void build_small(anvl_views_t *set) {
   for (uint32_t id = 0; id < set->n; id++) {
      anvl_view *view = &set->views[id];
      if (view->base == ANVL_VIEW_NONE) {
         view->count = view->own;
         continue;
      }
      const anvl_view *base = &set->views[view->base];
      if (view->own == 0) { // nothing of its own: the base's view, so that no chain is longer than its members
         *view = *base;
         continue;
      }
      uint32_t mask = 0;
      for (uint32_t i = 0; i < view->own; i++) {
         anvl_slice name = key_of(set, view->first + i);
         for (uint32_t k = 0; k < base->count; k++) {
            if (named(set, small_at(set, base, k), name.start, Source.slice_length(name))) {
               mask |= 1u << k;
               break;
            }
         }
      }
      view->root = mask;
      view->count = view->own + base->count - (uint32_t)__builtin_popcount(mask);
   }
}

bool anvl_views_seal(anvl_views views) {
   if (!views || views->sealed) {
      return false;
   }
   views->sealed = true;
   if (views->attributes && !anvl_views_seal(views->attributes)) {
      views->failed = true;
      return false;
   }
   size_t members = views->stmt_n + 1;
   if (!views->large) {
      build_small(views); // needs no memory
   } else {
      views->slots = malloc(members * sizeof *views->slots);
      views->node_n = 1;
      views->failed = !views->slots || !reserve((void **)&views->nodes, &views->node_cap, 1, sizeof *views->nodes) ||
                      !name_room(views, members) || !build_forest(views) || !index_names(views);
   }
   free(views->events);
   views->events = NULL;
   free(views->slots);
   views->slots = NULL;
   trim((void **)&views->views, &views->cap, views->n, sizeof *views->views);
   trim((void **)&views->stmts, &views->stmt_cap, views->stmt_n, sizeof *views->stmts);
   trim((void **)&views->nodes, &views->node_cap, views->node_n, sizeof *views->nodes);
   free(views->name_of);
   free(views->shadowed);
   views->name_of = views->shadowed = NULL;
   return !views->failed;
}

const anvl_view *anvl_views_get(anvl_views views, uint32_t id) {
   return views && views->sealed && !views->failed && id < views->n ? &views->views[id] : NULL;
}

usize anvl_views_bytes(anvl_views views) {
   return views ? sizeof *views + views->n * sizeof *views->views + views->stmt_n * sizeof *views->stmts +
                     views->node_n * sizeof *views->nodes + views->name_cap * sizeof *views->names +
                     (views->name_cap + 1) * sizeof *views->from + views->entry_n * sizeof *views->entries
                : 0;
}

usize anvl_view_count(const anvl_view *view) { return view ? view->count : 0; }

const void *anvl_view_item(const anvl_view *view, usize index) {
   if (!view || index >= view->count) {
      return NULL;
   }
   const anvl_views_t *set = view->set;
   if (index < view->own) {
      return set->stmts[view->first + index];
   }
   if (!set->large) {
      return set->stmts[small_at(set, view, (uint32_t)index)];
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

anvl_statement anvl_view_at(const anvl_view *view, usize index) { return (anvl_statement)anvl_view_item(view, index); }

// In a large set, the item number (from 1) the view shows under the name; 0 when none.
static uint32_t indexed(const anvl_views_t *set, const anvl_view *view, const char *name, usize len) {
   uint32_t at = name_at(set, name, len);
   size_t low = set->from[at], high = set->from[at + 1];
   while (low < high) { // the first entry after the view's position
      size_t mid = low + (high - low) / 2;
      if (set->entries[mid].pos <= view->pos) {
         low = mid + 1;
      } else {
         high = mid;
      }
   }
   return low > set->from[at] ? set->entries[low - 1].stmt : 0;
}

const void *anvl_view_lookup(const anvl_view *view, const char *name, usize len) {
   for (usize i = 0; view && i < view->own; i++) {
      if (named(view->set, view->first + (uint32_t)i, name, len)) {
         return view->set->stmts[view->first + i];
      }
   }
   if (!view) {
      return NULL;
   }
   const anvl_views_t *set = view->set;
   if (!set->large) { // the nearest definition down the chain
      while (view->base != ANVL_VIEW_NONE) {
         view = &set->views[view->base];
         for (usize i = 0; i < view->own; i++) {
            if (named(set, view->first + (uint32_t)i, name, len)) {
               return set->stmts[view->first + i];
            }
         }
      }
      return NULL;
   }
   uint32_t stmt = indexed(set, view, name, len);
   return stmt ? set->stmts[stmt - 1] : NULL;
}

const void *anvl_view_owner(const anvl_view *view, const void *item, const char *name, usize len) {
   const anvl_views_t *set = view ? view->set : NULL;
   if (!set || !set->owners) {
      return NULL;
   }
   uint32_t number = 0; // of the item shown under the name
   if (set->large) {
      number = indexed(set, view, name, len);
   } else {
      for (; !number; view = &set->views[view->base]) {
         for (usize i = 0; !number && i < view->own; i++) {
            number = named(set, view->first + (uint32_t)i, name, len) ? view->first + (uint32_t)i + 1 : 0;
         }
         if (view->base == ANVL_VIEW_NONE) {
            break;
         }
      }
   }
   return number && set->stmts[number - 1] == item ? set->owners[number - 1] : NULL;
}

anvl_statement anvl_view_find(const anvl_view *view, const char *name, usize len) {
   return (anvl_statement)anvl_view_lookup(view, name, len);
}

anvl_view_cursor anvl_view_walk(const anvl_view *view) {
   anvl_view_cursor cursor = {.view = view};
   if (view && view->set->large && view->root) {
      cursor.stack[cursor.depth++] = view->root;
   }
   return cursor;
}

bool anvl_view_next(anvl_view_cursor *cursor, anvl_statement *out) {
   if (cursor->view && !cursor->view->set->large) { // a small set: `depth` is the next index
      if (cursor->depth >= cursor->view->count) {
         return false;
      }
      *out = (anvl_statement)cursor->view->set->stmts[small_at(cursor->view->set, cursor->view, cursor->depth++)];
      return true;
   }
   if (cursor->depth == 0) {
      return false;
   }
   const anvl_views_t *set = cursor->view->set;
   uint32_t ref = cursor->stack[--cursor->depth];
   while (!(ref & LEAF)) {
      cursor->stack[cursor->depth++] = set->nodes[ref].child[0];
      ref = set->nodes[ref].child[1];
   }
   *out = (anvl_statement)set->stmts[(ref & ~LEAF) - 1];
   return true;
}

uint32_t anvl_view_root(const anvl_view *view) { return view && view->set->large ? view->root : 0; }

anvl_statement anvl_view_leaf(const anvl_view *view, uint32_t ref) {
   return ref & LEAF ? (anvl_statement)view->set->stmts[(ref & ~LEAF) - 1] : NULL;
}

void anvl_view_children(const anvl_view *view, uint32_t ref, uint32_t child[2]) {
   const view_node *node = &view->set->nodes[ref];
   child[0] = node->child[0];
   child[1] = node->child[1];
}

usize anvl_views_node_count(anvl_views views) { return views && views->large ? views->node_n : 0; }
