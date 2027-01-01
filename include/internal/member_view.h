/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * member_view.h - Internal: views of inherited members                   *
 * (BR-2612-anvl-resolve-001 phase 2). See notes/resolution-phase.md.     *
 * ---------------------------------------------------------------------- *
 * A view answers count/at/find/cursor for a based object without copying *
 * a base's members: the object's own members, then the base's members    *
 * that they do not override, nearest level first.                                                           *
 *                                                                        *
 * Use: anvl_views_new, anvl_views_add for every object, each base before *
 * what derives from it, anvl_views_seal once, then anvl_views_get.       *
 * Building is single-threaded. A sealed set is read-only: any number of  *
 * threads may read it.                                                   *
 * ********************************************************************** */
#pragma once

#include "internal/module.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct anvl_views_t anvl_views_t;
typedef anvl_views_t *anvl_views;
typedef struct anvl_view_t anvl_view;

#define ANVL_VIEW_NONE UINT32_MAX

/** A forward walk of a view, in index order. */
typedef struct {
   const anvl_view *view;
   uint32_t depth;
   uint32_t stack[33]; // the subtrees still to walk: one per bit of a slot, and the next one (a small set uses none, and
                       // `depth` is the next index)
} anvl_view_cursor;

/** An empty set of views; NULL when out of memory. */
anvl_views anvl_views_new(void);

/** Releases the set and every view of it. Not the statements. NULL is allowed. */
void anvl_views_dispose(anvl_views views);

/**
 * Adds the view of the object value `obj`, whose list holds its own members only (they are copied out: the list may
 * change afterwards). `obj` NULL: no members of its own. `base` is the id of its base's view, ANVL_VIEW_NONE for none.
 * Names are unique within one object's own list (the parser's ANVL_ERR_PARSER_DUPLICATE_FIELD_IN_OBJECT).
 * Returns the new id (0, 1, 2, ...); ANVL_VIEW_NONE for a base not added yet, a sealed set or out of memory.
 */
uint32_t anvl_views_add(anvl_views views, const anvl_value_t *obj, uint32_t base);

/* A set of views also keeps attributes (FR-2612-anvl-spec-007): a companion set whose items are anvl_attribute
 * pointers, named by their keys, over the same rules. It is sealed and disposed with the set. */

/** The companion set for attributes, made on first use; NULL when out of memory. */
anvl_views anvl_views_attributes(anvl_views views);

/** anvl_views_add for an attribute set: the items of `attributes` (anvl_attribute pointers; NULL: none). */
uint32_t anvl_views_add_attributes(anvl_views views, list attributes, const void *owner, uint32_t base);

/** For an attribute set: the `owner` given with the attributes that hold `item`, when `item` is the one the view shows
 * under the `len` bytes at `name`; NULL when it is not. O(1) in a small set, O(log N) in a large one. */
const void *anvl_view_owner(const anvl_view *view, const void *item, const char *name, usize len);

/** The item at `index`, whatever the set holds; NULL when out of range. */
const void *anvl_view_item(const anvl_view *view, usize index);

/** The item named by the `len` bytes at `name`, whatever the set holds; NULL when there is none. */
const void *anvl_view_lookup(const anvl_view *view, const char *name, usize len);

/** Builds every view added. false when out of memory or already sealed. */
bool anvl_views_seal(anvl_views views);

/** The view with `id`; NULL before the set is sealed or for an unknown id. Stable until the set is disposed. */
const anvl_view *anvl_views_get(anvl_views views, uint32_t id);

/** The bytes the sealed set holds. */
usize anvl_views_bytes(anvl_views views);

/** The number of members: O(1). */
usize anvl_view_count(const anvl_view *view);

/** The member at `index`; NULL when out of range. O(1) for an own member, O(log n) for an inherited one; in a small
 * set (no view can have more than 16 members) an inherited one follows the chain, at most 16 views long. */
anvl_statement anvl_view_at(const anvl_view *view, usize index);

/** The member named by the `len` bytes at `name`; NULL when there is none. O(own), then O(log N); in a small set the
 * views of the chain are scanned nearest first, at most 16 members in all. */
anvl_statement anvl_view_find(const anvl_view *view, const char *name, usize len);

/** A walk of the view from its first member: a whole walk is O(count). */
anvl_view_cursor anvl_view_walk(const anvl_view *view);

/** The next member into *out; false at the end. */
bool anvl_view_next(anvl_view_cursor *cursor, anvl_statement *out);

/* Node-level traversal, for the checks that walk what views share (resolver.c). A view of a large set is a binary tree
 * over its members: a ref is a leaf holding one member, or an inner node holding two refs. The same ref in two views of
 * one set is the same members. Inner refs are below anvl_views_node_count and index an array of that size. */

/** The root of the view's tree; 0 for an empty view, and for a view of a small set, which has no tree. */
uint32_t anvl_view_root(const anvl_view *view);

/** The member of the leaf `ref`; NULL for an inner node. */
anvl_statement anvl_view_leaf(const anvl_view *view, uint32_t ref);

/** The two refs of the inner node `ref`. */
void anvl_view_children(const anvl_view *view, uint32_t ref, uint32_t child[2]);

/** One more than the largest inner ref of the set; 0 when it has no trees. */
usize anvl_views_node_count(anvl_views views);
