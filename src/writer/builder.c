/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 *                                                                        *
 * This software is proprietary and confidential. Unauthorized copying,   *
 * distribution, modification, or use of this software, via any medium,   *
 * is strictly prohibited without express written permission from the     *
 * copyright holder.                                                      *
 *                                                                        *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * builder.c - Document builder                                           *
 * ---------------------------------------------------------------------- *
 * Description:                                                          *
 * Implements anvil_builder.h. A tree of nodes and members, validated at  *
 * each call with the same rules (grammar.c) the streaming writer uses,   *
 * and emitted by driving that writer - so the builder adds no emission   *
 * logic of its own. Every node and member is also recorded in a flat     *
 * registry, so disposal never recurses however deep the tree is.         *
 * ********************************************************************** */

#include "anvil_builder.h"
#include "anvil_writer.h"
#include "grammar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
   NODE_NULL,
   NODE_BOOL,
   NODE_NUMERIC,
   NODE_STRING,
   NODE_BARE,
   NODE_BLOB,
   NODE_VARREF,
   NODE_ARRAY,
   NODE_TUPLE,
   NODE_OBJECT,
} node_kind;

typedef struct {
   char *key;
   char *value; // NULL for a flag attribute
   size_t value_len;
   bool quoted;
} attr;

typedef struct {
   attr *items;
   size_t count;
   size_t cap;
   wg_nameset *index; // the keys, once there are more than ATTR_SCAN_MAX (attr_list_has)
} attr_list;

// A list of up to this many keys is searched by a scan: up to here it costs less than building the set.
#define ATTR_SCAN_MAX 64

struct anvil_node_t {
   anvil_builder builder;
   node_kind kind;
   bool attached;
   struct anvil_node_t *parent; // the array/tuple/object holding this node; NULL at document level
   bool flag;                   // NODE_BOOL
   char *text;                  // scalar text, blob content, or varref name
   size_t text_len;
   char *tag;                   // NODE_BLOB
   struct anvil_node_t **elements; // NODE_ARRAY / NODE_TUPLE
   struct anvil_member_t **members; // NODE_OBJECT
   size_t count;
   size_t cap;
   wg_nameset names;                // NODE_OBJECT: the field names so far (the reader rejects a repeat)
};

struct anvil_member_t {
   char *name;
   char *base;
   bool block; // emitted as the block form `name { ... };`, which cannot be a base
   attr_list attrs;
   struct anvil_node_t *value;
   size_t cache_gen, cache_node; // the reference check number cache_gen: this field's vertex in the graph (SIZE_MAX: it holds no reference)
};

// A module-header entry: an attribute, or (is_include) an include whose path is item.key.
typedef struct {
   attr item;
   bool is_include;
} header_item;

struct anvil_builder_t {
   anvil_writer_dialect dialect;
   anvil_writer_err_code err;
   header_item *header;
   size_t header_count;
   size_t header_cap;
   wg_nameset header_keys; // the module attribute keys, once the header has more than ATTR_SCAN_MAX entries
   size_t header_indexed;  // the header entries header_keys has seen
   struct anvil_member_t **members; // document-level statements, in order
   size_t member_count;
   size_t member_cap;
   wg_nameset names; // document-level statement names; each name's value is its member's position + 1 in members
   size_t base_count; // members that have a base
   size_t ref_checks; // reference checks run so far (numbers the caches in the members)
   size_t varref_count; // '$' reference nodes created; zero lets the reference check be skipped
   struct anvil_node_t **nodes; // every node, for disposal
   size_t node_count;
   size_t node_cap;
   struct anvil_member_t **all_members; // every member, for disposal
   size_t all_member_count;
   size_t all_member_cap;
   anvil_writer emitted;
};

/* ----------------------------------------------------------------------- *
 * Helpers
 * ----------------------------------------------------------------------- */
// Records the outcome of a call; returns whether it succeeded.
static bool outcome(anvil_builder b, anvil_writer_err_code code) {
   b->err = code;
   return code == ANVIL_WRITER_OK;
}

static char *copy_bytes(const char *s, size_t n) {
   char *out = malloc(n + 1);
   if (out) {
      if (n) {
         memcpy(out, s, n);
      }
      out[n] = '\0';
   }
   return out;
}

static char *copy_string(const char *s) { return copy_bytes(s, strlen(s)); }

// Grows a pointer array to hold one more element.
static bool reserve(void **array, size_t count, size_t *cap, size_t element_size) {
   if (count < *cap) {
      return true;
   }
   size_t grown = *cap ? *cap * 2 : 8;
   void *bigger = realloc(*array, grown * element_size);
   if (!bigger) {
      return false;
   }
   *array = bigger;
   *cap = grown;
   return true;
}

static void free_attr(attr *a) {
   free(a->key);
   free(a->value);
}

// Adds the items the set doesn't hold yet (keys are unique, so it holds the first `count`). False: out of memory.
static bool attr_index_update(attr_list *list) {
   if (!list->index && !(list->index = calloc(1, sizeof *list->index))) {
      return false;
   }
   for (size_t i = list->index->count; i < list->count; i++) {
      if (wg_nameset_put(list->index, list->items[i].key, 1) < 0) {
         return false;
      }
   }
   return true;
}

static bool attr_list_has(attr_list *list, const char *key) {
   if (list->count > ATTR_SCAN_MAX && attr_index_update(list)) {
      return wg_nameset_get(list->index, key) != 0;
   }
   for (size_t i = 0; i < list->count; i++) { // few keys, or no memory for the set

      if (strcmp(list->items[i].key, key) == 0) {
         return true;
      }
   }
   return false;
}

static bool add_attr(attr_list *list, const char *key, const char *value, size_t value_len,
                     bool quoted) {
   if (!reserve((void **)&list->items, list->count, &list->cap, sizeof *list->items)) {
      return false;
   }
   attr a = {.key = copy_string(key), .value_len = value_len, .quoted = quoted};
   if (value) {
      a.value = copy_bytes(value, value_len);
   }
   if (!a.key || (value && !a.value)) {
      free_attr(&a);
      return false;
   }
   list->items[list->count++] = a;
   return true;
}

/* ----------------------------------------------------------------------- *
 * Lifecycle
 * ----------------------------------------------------------------------- */
anvil_builder anvil_builder_new(anvil_writer_dialect dialect) {
   if (dialect != ANVIL_WRITER_AML && dialect != ANVIL_WRITER_AMP) {
      return NULL;
   }
   anvil_builder b = calloc(1, sizeof *b);
   if (b) {
      b->dialect = dialect;
   }
   return b;
}

void anvil_builder_dispose(anvil_builder b) {
   if (!b) {
      return;
   }
   for (size_t i = 0; i < b->node_count; i++) {
      struct anvil_node_t *n = b->nodes[i];
      free(n->text);
      free(n->tag);
      free(n->elements);
      free(n->members);
      wg_nameset_free(&n->names);
      free(n);
   }
   for (size_t i = 0; i < b->all_member_count; i++) {
      struct anvil_member_t *m = b->all_members[i];
      for (size_t a = 0; a < m->attrs.count; a++) {
         free_attr(&m->attrs.items[a]);
      }
      free(m->attrs.items);
      if (m->attrs.index) {
         wg_nameset_free(m->attrs.index);
         free(m->attrs.index);
      }
      free(m->name);
      free(m->base);
      free(m);
   }
   for (size_t i = 0; i < b->header_count; i++) {
      free_attr(&b->header[i].item);
   }
   free(b->header);
   wg_nameset_free(&b->header_keys);
   free(b->nodes);
   free(b->all_members);
   free(b->members);
   wg_nameset_free(&b->names);
   anvil_writer_dispose(b->emitted);
   free(b);
}

anvil_writer_err_code anvil_builder_get_error(anvil_builder b) {
   return b ? b->err : ANVIL_WRITER_ERR_INVALID_ARGUMENT;
}

/* ----------------------------------------------------------------------- *
 * Header
 * ----------------------------------------------------------------------- */
static bool header_has_attribute(anvil_builder b, const char *key) {
   if (b->header_count > ATTR_SCAN_MAX) {
      while (b->header_indexed < b->header_count) {
         const header_item *h = &b->header[b->header_indexed];
         if (!h->is_include && wg_nameset_put(&b->header_keys, h->item.key, 1) < 0) {
            break;
         }
         b->header_indexed++;
      }
      if (b->header_indexed == b->header_count) {
         return wg_nameset_get(&b->header_keys, key) != 0;
      }
   }
   for (size_t i = 0; i < b->header_count; i++) { // few entries, or no memory for the set
      if (!b->header[i].is_include && strcmp(b->header[i].item.key, key) == 0) {
         return true;
      }
   }
   return false;
}

static bool add_header(anvil_builder b, bool is_include, const char *key, const char *value,
                       size_t value_len, bool quoted) {
   if (!is_include && header_has_attribute(b, key)) { // a key given twice (the reader rejects it)
      return outcome(b, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY);
   }
   if (!reserve((void **)&b->header, b->header_count, &b->header_cap, sizeof *b->header)) {
      return outcome(b, ANVIL_WRITER_ERR_MEMORY);
   }
   attr a = {.key = copy_string(key), .value_len = value_len, .quoted = quoted};
   if (value) {
      a.value = copy_bytes(value, value_len);
   }
   if (!a.key || (value && !a.value)) {
      free_attr(&a);
      return outcome(b, ANVIL_WRITER_ERR_MEMORY);
   }
   b->header[b->header_count++] = (header_item){.item = a, .is_include = is_include};
   return outcome(b, ANVIL_WRITER_OK);
}

bool anvil_builder_attribute(anvil_builder b, const char *key, const char *value) {
   if (!b) {
      return false;
   }
   if (b->dialect == ANVIL_WRITER_AMP) {
      return outcome(b, ANVIL_WRITER_ERR_DIALECT);
   }
   anvil_writer_err_code code = wg_check_attribute_key(key);
   if (code == ANVIL_WRITER_OK && value) {
      code = wg_check_attribute_value(value);
   }
   if (code != ANVIL_WRITER_OK) {
      return outcome(b, code);
   }
   return add_header(b, false, key, value, value ? strlen(value) : 0, false);
}

bool anvil_builder_attribute_string(anvil_builder b, const char *key, const char *text, size_t length) {
   if (!b) {
      return false;
   }
   if (b->dialect == ANVIL_WRITER_AMP) {
      return outcome(b, ANVIL_WRITER_ERR_DIALECT);
   }
   anvil_writer_err_code code = wg_check_attribute_key(key);
   if (code == ANVIL_WRITER_OK) {
      code = wg_check_attribute_text(text, length);
   }
   if (code != ANVIL_WRITER_OK) {
      return outcome(b, code);
   }
   return add_header(b, false, key, text ? text : "", length, true);
}

bool anvil_builder_include(anvil_builder b, const char *path) {
   if (!b) {
      return false;
   }
   if (b->dialect == ANVIL_WRITER_AMP) {
      return outcome(b, ANVIL_WRITER_ERR_DIALECT);
   }
   anvil_writer_err_code code = wg_check_include_path(path);
   if (code != ANVIL_WRITER_OK) {
      return outcome(b, code);
   }
   return add_header(b, true, path, NULL, 0, false);
}

/* ----------------------------------------------------------------------- *
 * Values
 * ----------------------------------------------------------------------- */
// Allocates a detached node and records it for disposal. NULL (with the error set) on failure.
static anvil_node new_node(anvil_builder b, node_kind kind) {
   if (!reserve((void **)&b->nodes, b->node_count, &b->node_cap, sizeof *b->nodes)) {
      outcome(b, ANVIL_WRITER_ERR_MEMORY);
      return NULL;
   }
   anvil_node n = calloc(1, sizeof *n);
   if (!n) {
      outcome(b, ANVIL_WRITER_ERR_MEMORY);
      return NULL;
   }
   n->builder = b;
   n->kind = kind;
   b->nodes[b->node_count++] = n;
   outcome(b, ANVIL_WRITER_OK);
   return n;
}

// A scalar node whose text is `text` (copied). `code` is the already-computed validation result.
static anvil_node scalar_node(anvil_builder b, node_kind kind, anvil_writer_err_code code,
                              const char *text, size_t length) {
   if (!b) {
      return NULL;
   }
   if (code != ANVIL_WRITER_OK) {
      outcome(b, code);
      return NULL;
   }
   anvil_node n = new_node(b, kind);
   if (!n) {
      return NULL;
   }
   if (text) {
      n->text = copy_bytes(text, length);
      if (!n->text) {
         outcome(b, ANVIL_WRITER_ERR_MEMORY);
         return NULL; // the empty node stays in the registry and is freed with the builder
      }
      n->text_len = length;
   }
   return n;
}

anvil_node anvil_builder_null(anvil_builder b) {
   return scalar_node(b, NODE_NULL, ANVIL_WRITER_OK, NULL, 0);
}

anvil_node anvil_builder_bool(anvil_builder b, bool value) {
   anvil_node n = scalar_node(b, NODE_BOOL, ANVIL_WRITER_OK, NULL, 0);
   if (n) {
      n->flag = value;
   }
   return n;
}

anvil_node anvil_builder_numeric(anvil_builder b, const char *text) {
   return scalar_node(b, NODE_NUMERIC, wg_check_numeric(text), text, text ? strlen(text) : 0);
}

anvil_node anvil_builder_int(anvil_builder b, int64_t value) {
   char text[32];
   snprintf(text, sizeof text, "%lld", (long long)value);
   return anvil_builder_numeric(b, text);
}

anvil_node anvil_builder_double(anvil_builder b, double value) {
   char text[40];
   if (!b) {
      return NULL;
   }
   if (!wg_format_double(value, text)) {
      outcome(b, ANVIL_WRITER_ERR_INVALID_NUMERIC);
      return NULL;
   }
   return anvil_builder_numeric(b, text);
}

anvil_node anvil_builder_string(anvil_builder b, const char *text, size_t length) {
   return scalar_node(b, NODE_STRING, wg_check_string(text, length), text ? text : "", length);
}

anvil_node anvil_builder_bare(anvil_builder b, const char *text) {
   return scalar_node(b, NODE_BARE, wg_check_bare(text), text, text ? strlen(text) : 0);
}

anvil_node anvil_builder_blob(anvil_builder b, const char *tag, const char *data, size_t length) {
   anvil_node n = scalar_node(b, NODE_BLOB, wg_check_blob(tag, data, length), data ? data : "", length);
   if (n && tag && *tag) {
      n->tag = copy_string(tag);
      if (!n->tag) {
         outcome(b, ANVIL_WRITER_ERR_MEMORY);
         return NULL;
      }
   }
   return n;
}

anvil_node anvil_builder_varref(anvil_builder b, const char *name) {
   if (b && b->dialect == ANVIL_WRITER_AMP) {
      outcome(b, ANVIL_WRITER_ERR_DIALECT);
      return NULL;
   }
   anvil_node n = scalar_node(b, NODE_VARREF, wg_check_name(name), name, name ? strlen(name) : 0);
   if (n) {
      b->varref_count++;
   }
   return n;
}

anvil_node anvil_builder_array(anvil_builder b) { return b ? new_node(b, NODE_ARRAY) : NULL; }
anvil_node anvil_builder_tuple(anvil_builder b) { return b ? new_node(b, NODE_TUPLE) : NULL; }

anvil_node anvil_builder_object(anvil_builder b) {
   if (!b) {
      return NULL;
   }
   if (b->dialect == ANVIL_WRITER_AMP) {
      outcome(b, ANVIL_WRITER_ERR_DIALECT);
      return NULL;
   }
   return new_node(b, NODE_OBJECT);
}

/* ----------------------------------------------------------------------- *
 * Structure
 * ----------------------------------------------------------------------- */
static bool is_collection(const struct anvil_node_t *n) {
   return n->kind == NODE_ARRAY || n->kind == NODE_TUPLE;
}

// Whether `node` is `candidate` or sits inside it, walking up through the containers.
static bool contained_in(const struct anvil_node_t *node, const struct anvil_node_t *candidate) {
   for (; node; node = node->parent) {
      if (node == candidate) {
         return true;
      }
   }
   return false;
}

// Common argument checks for attaching `value` under `container` (NULL = the document).
static anvil_writer_err_code attach_check(anvil_builder b, const struct anvil_node_t *container,
                                          const struct anvil_node_t *value) {
   if (!value || value->builder != b || (container && container->builder != b)) {
      return ANVIL_WRITER_ERR_INVALID_ARGUMENT;
   }
   if (value->attached || contained_in(container, value)) {
      return ANVIL_WRITER_ERR_STATE;
   }
   return ANVIL_WRITER_OK;
}

bool anvil_builder_append(anvil_builder b, anvil_node collection, anvil_node element) {
   if (!b) {
      return false;
   }
   if (!collection || collection->builder != b) {
      return outcome(b, ANVIL_WRITER_ERR_INVALID_ARGUMENT);
   }
   if (!is_collection(collection)) {
      return outcome(b, ANVIL_WRITER_ERR_STATE);
   }
   anvil_writer_err_code code = attach_check(b, collection, element);
   if (code == ANVIL_WRITER_OK && b->dialect == ANVIL_WRITER_AMP &&
       (is_collection(element) || element->kind == NODE_OBJECT)) {
      code = ANVIL_WRITER_ERR_DIALECT;
   }
   if (code != ANVIL_WRITER_OK) {
      return outcome(b, code);
   }
   if (!reserve((void **)&collection->elements, collection->count, &collection->cap,
                sizeof *collection->elements)) {
      return outcome(b, ANVIL_WRITER_ERR_MEMORY);
   }
   collection->elements[collection->count++] = element;
   element->attached = true;
   element->parent = collection;
   return outcome(b, ANVIL_WRITER_OK);
}

anvil_member anvil_builder_add(anvil_builder b, anvil_node object, const char *name, anvil_node value) {
   if (!b) {
      return NULL;
   }
   if (object && (object->builder != b || object->kind != NODE_OBJECT)) {
      outcome(b, object->builder != b ? ANVIL_WRITER_ERR_INVALID_ARGUMENT : ANVIL_WRITER_ERR_STATE);
      return NULL;
   }
   anvil_writer_err_code code = wg_check_name(name);
   if (code == ANVIL_WRITER_OK) {
      code = attach_check(b, object, value);
   }
   if (code != ANVIL_WRITER_OK) {
      outcome(b, code);
      return NULL;
   }
   struct anvil_member_t ***list = object ? &object->members : &b->members;
   size_t *count = object ? &object->count : &b->member_count;
   size_t *cap = object ? &object->cap : &b->member_cap;
   if (!reserve((void **)list, *count, cap, sizeof **list) ||
       !reserve((void **)&b->all_members, b->all_member_count, &b->all_member_cap,
                sizeof *b->all_members)) {
      outcome(b, ANVIL_WRITER_ERR_MEMORY);
      return NULL;
   }
   struct anvil_member_t *m = calloc(1, sizeof *m);
   if (!m || !(m->name = copy_string(name))) {
      free(m);
      outcome(b, ANVIL_WRITER_ERR_MEMORY);
      return NULL;
   }
   // Names are unique per object (the reader rejects a repeat at any depth; at the top level its
   // resolver does): a repeat is DUPLICATE_NAME at the top level and DUPLICATE_FIELD inside an object.
   {
      int added = object ? wg_nameset_add(&object->names, name) : wg_nameset_put(&b->names, name, b->member_count + 1);
      // STUB: a deliberately quadratic field-name scan, so the B31 build growth test has something to fail on
      for (size_t k = 0; object && added > 0 && k < object->count; k++) {
         added = strcmp(object->members[k]->name, name) == 0 ? 0 : added;
      }
      if (added <= 0) {
         free(m->name);
         free(m);
         outcome(b, added < 0 ? ANVIL_WRITER_ERR_MEMORY
                              : object ? ANVIL_WRITER_ERR_DUPLICATE_FIELD
                                       : ANVIL_WRITER_ERR_DUPLICATE_NAME);
         return NULL;
      }
   }
   m->value = value;
   value->attached = true;
   value->parent = object;
   (*list)[(*count)++] = m;
   b->all_members[b->all_member_count++] = m;
   outcome(b, ANVIL_WRITER_OK);
   return m;
}

static bool member_ready(anvil_builder b, anvil_member m) {
   if (!b) {
      return false;
   }
   if (!m || m->value->builder != b) { // a member's owner is its value's
      return outcome(b, ANVIL_WRITER_ERR_INVALID_ARGUMENT);
   }
   if (b->dialect == ANVIL_WRITER_AMP) {
      return outcome(b, ANVIL_WRITER_ERR_DIALECT);
   }
   return true;
}

bool anvil_builder_set_base(anvil_builder b, anvil_member m, const char *base) {
   if (!member_ready(b, m)) {
      return false;
   }
   anvil_writer_err_code code = wg_check_name(base);
   if (code == ANVIL_WRITER_OK && m->value->parent != NULL) {
      code = ANVIL_WRITER_ERR_NESTED_BASE; // added to an object: nested, for good (a member is never moved)
   }
   if (code == ANVIL_WRITER_OK && m->value->kind != NODE_OBJECT) {
      code = ANVIL_WRITER_ERR_INHERITANCE_REQUIRES_OBJECT;
   }
   if (code != ANVIL_WRITER_OK) {
      return outcome(b, code);
   }
   char *copy = copy_string(base);
   if (!copy) {
      return outcome(b, ANVIL_WRITER_ERR_MEMORY);
   }
   if (!m->base) {
      b->base_count++;
   }
   free(m->base);
   m->base = copy;
   return outcome(b, ANVIL_WRITER_OK);
}

bool anvil_builder_set_block(anvil_builder b, anvil_member m, bool block) {
   if (!member_ready(b, m)) {
      return false;
   }
   if (block && m->value->kind != NODE_OBJECT) {
      return outcome(b, ANVIL_WRITER_ERR_BLOCK_REQUIRES_OBJECT);
   }
   m->block = block;
   return outcome(b, ANVIL_WRITER_OK);
}

bool anvil_builder_member_attribute(anvil_builder b, anvil_member m, const char *key, const char *value) {
   if (!member_ready(b, m)) {
      return false;
   }
   anvil_writer_err_code code = wg_check_attribute_key(key);
   if (code == ANVIL_WRITER_OK && value) {
      code = wg_check_attribute_value(value);
   }
   if (code != ANVIL_WRITER_OK) {
      return outcome(b, code);
   }
   if (attr_list_has(&m->attrs, key)) {
      return outcome(b, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY);
   }
   return outcome(b, add_attr(&m->attrs, key, value, value ? strlen(value) : 0, false)
                         ? ANVIL_WRITER_OK
                         : ANVIL_WRITER_ERR_MEMORY);
}

bool anvil_builder_member_attribute_string(anvil_builder b, anvil_member m, const char *key,
                                           const char *text, size_t length) {
   if (!member_ready(b, m)) {
      return false;
   }
   anvil_writer_err_code code = wg_check_attribute_key(key);
   if (code == ANVIL_WRITER_OK) {
      code = wg_check_attribute_text(text, length);
   }
   if (code != ANVIL_WRITER_OK) {
      return outcome(b, code);
   }
   if (attr_list_has(&m->attrs, key)) {
      return outcome(b, ANVIL_WRITER_ERR_DUPLICATE_ATTRIBUTE_KEY);
   }
   return outcome(b, add_attr(&m->attrs, key, text ? text : "", length, true) ? ANVIL_WRITER_OK
                                                                              : ANVIL_WRITER_ERR_MEMORY);
}

anvil_member anvil_builder_find(anvil_builder b, anvil_node object, const char *name) {
   if (!b || !name || (object && (object->builder != b || object->kind != NODE_OBJECT))) {
      return NULL;
   }
   struct anvil_member_t **members = object ? object->members : b->members;
   size_t count = object ? object->count : b->member_count;
   for (size_t i = 0; i < count; i++) {
      if (strcmp(members[i]->name, name) == 0) {
         return members[i];
      }
   }
   return NULL;
}

/* ----------------------------------------------------------------------- *
 * Output
 * ----------------------------------------------------------------------- */
static bool emit_node(anvil_writer w, const struct anvil_node_t *n);

static bool emit_member(anvil_writer w, const struct anvil_member_t *m) {
   if (!(m->block ? anvil_writer_statement_block(w, m->name, m->base) : anvil_writer_statement(w, m->name, m->base))) {
      return false;
   }
   for (size_t i = 0; i < m->attrs.count; i++) {
      const attr *a = &m->attrs.items[i];
      bool ok = a->quoted ? anvil_writer_attribute_string(w, a->key, a->value, a->value_len)
                          : anvil_writer_attribute(w, a->key, a->value);
      if (!ok) {
         return false;
      }
   }
   return emit_node(w, m->value);
}

static bool emit_node(anvil_writer w, const struct anvil_node_t *n) {
   switch (n->kind) {
   case NODE_NULL:
      return anvil_writer_null(w);
   case NODE_BOOL:
      return anvil_writer_bool(w, n->flag);
   case NODE_NUMERIC:
      return anvil_writer_numeric(w, n->text);
   case NODE_STRING:
      return anvil_writer_string(w, n->text, n->text_len);
   case NODE_BARE:
      return anvil_writer_bare(w, n->text);
   case NODE_BLOB:
      return anvil_writer_blob(w, n->tag, n->text, n->text_len);
   case NODE_VARREF:
      return anvil_writer_varref(w, n->text);
   case NODE_ARRAY:
   case NODE_TUPLE:
   case NODE_OBJECT:
      break;
   }
   bool is_object = n->kind == NODE_OBJECT;
   bool ok = is_object ? anvil_writer_begin_object(w)
                       : n->kind == NODE_ARRAY ? anvil_writer_begin_array(w) : anvil_writer_begin_tuple(w);
   for (size_t i = 0; ok && i < n->count; i++) {
      ok = is_object ? emit_member(w, n->members[i]) : emit_node(w, n->elements[i]);
   }
   if (!ok) {
      return false;
   }
   return is_object ? anvil_writer_end_object(w)
                    : n->kind == NODE_ARRAY ? anvil_writer_end_array(w) : anvil_writer_end_tuple(w);
}

typedef struct {
   const struct anvil_node_t *node;
   size_t depth; // containers above this node
} walk_item;

// Whether any array/tuple/object reachable from the document nests deeper than the emit limit.
// Walks with an explicit stack: a tree this deep must not be walked by recursion. The result
// is an error code: OK, DEPTH_EXCEEDED, or MEMORY.
static anvil_writer_err_code check_depth(anvil_builder b) {
   walk_item *stack = NULL;
   size_t count = 0, cap = 0;
   anvil_writer_err_code result = ANVIL_WRITER_OK;
   for (size_t i = 0; result == ANVIL_WRITER_OK && i < b->member_count; i++) {
      if (!reserve((void **)&stack, count, &cap, sizeof *stack)) {
         result = ANVIL_WRITER_ERR_MEMORY;
         break;
      }
      stack[count++] = (walk_item){b->members[i]->value, 0};
   }
   while (result == ANVIL_WRITER_OK && count > 0) {
      walk_item item = stack[--count];
      const struct anvil_node_t *n = item.node;
      if (n->kind != NODE_ARRAY && n->kind != NODE_TUPLE && n->kind != NODE_OBJECT) {
         continue;
      }
      if (item.depth + 1 > ANVIL_BUILDER_MAX_DEPTH) {
         result = ANVIL_WRITER_ERR_DEPTH_EXCEEDED;
         break;
      }
      for (size_t i = 0; i < n->count; i++) {
         if (!reserve((void **)&stack, count, &cap, sizeof *stack)) {
            result = ANVIL_WRITER_ERR_MEMORY;
            break;
         }
         const struct anvil_node_t *child = n->kind == NODE_OBJECT ? n->members[i]->value : n->elements[i];
         stack[count++] = (walk_item){child, item.depth + 1};
      }
   }
   free(stack);
   return result;
}

// A member's base that names a top-level member of this builder must name an object, as the
// reader requires (4020), and not a block-form one: the anonymous form `name { ... }` is read-only
// and cannot be a base (4052; BR-2611-anvl-writer-001). A base the builder does not hold (one from
// an include) is left to the reader.
static bool has_include(const struct anvil_builder_t *b) {
   for (size_t i = 0; i < b->header_count; i++) {
      if (b->header[i].is_include) {
         return true;
      }
   }
   return false;
}

// BR-2610-anvl-writer-002 and -004: what the reader would refuse about the bases, across every member the builder
// created. A base names a top-level member of this document. In this order:
//  - the member it names must be an object (INHERITANCE_REQUIRES_OBJECT), and not block form (BASE_IS_BLOCK_FORM);
//  - it must exist, unless the builder holds an include, which may supply it (MISSING_BASE);
//  - the chain of top-level members' bases must not loop (INHERITANCE_CYCLE).
static anvil_writer_err_code check_bases(anvil_builder b) {
   if (b->base_count == 0) {
      return ANVIL_WRITER_OK;
   }
   // Every base is resolved through the builder's own top-level name table (hashed when the statement was added; the
   // value is the member's position + 1 in b->members), so the whole check is linear in the members however long a
   // chain is. A run of members on the same base costs one lookup.
   size_t n = b->member_count;
   bool includes = has_include(b);
   bool missing = false;
   bool chain = false; // some member's base names a member that has a base itself: only then can there be a cycle
   anvil_writer_err_code result = ANVIL_WRITER_OK;
   const char *last_base = NULL;
   size_t last_at = 0;
   // Only top-level members have a base (set_base refuses it on a nested member), so these are all of them.
   for (size_t i = 0; result == ANVIL_WRITER_OK && i < n; i++) {
      const struct anvil_member_t *m = b->members[i];
      if (!m->base) {
         continue;
      }
      if (last_base && strcmp(last_base, m->base) == 0) {
         continue; // the same base as the previous based member: already checked
      }
      last_base = m->base;
      last_at = wg_nameset_get(&b->names, m->base);
      if (!last_at) {
         missing = missing || !includes;
      } else if (b->members[last_at - 1]->value->kind != NODE_OBJECT) {
         result = ANVIL_WRITER_ERR_INHERITANCE_REQUIRES_OBJECT;
      } else if (b->members[last_at - 1]->block) {
         result = ANVIL_WRITER_ERR_BASE_IS_BLOCK_FORM; // the reader rejects a block form as a base (4052)
      } else if (b->members[last_at - 1]->base) {
         chain = true;
      }
   }
   if (result != ANVIL_WRITER_OK) {
      return result;
   }
   if (missing) {
      return ANVIL_WRITER_ERR_MISSING_BASE;
   }
   if (!chain) {
      return ANVIL_WRITER_OK;
   }
   // Cycles among the top-level members: an iterative walk along each base (position + 1 in `next`, 0 for none) with
   // three colours (1 on the current path, 2 done), so each member is visited once and nothing recurses.
   size_t *next = malloc(n * sizeof *next);
   unsigned char *colour = calloc(n, 1);
   if (!next || !colour) {
      free(next);
      free(colour);
      return ANVIL_WRITER_ERR_MEMORY;
   }
   for (size_t i = 0; i < n; i++) {
      next[i] = b->members[i]->base ? wg_nameset_get(&b->names, b->members[i]->base) : 0;
   }
   for (size_t i = 0; result == ANVIL_WRITER_OK && i < n; i++) {
      size_t cur = i + 1;
      while (cur && colour[cur - 1] == 0) {
         colour[cur - 1] = 1;
         cur = next[cur - 1];
      }
      if (cur && colour[cur - 1] == 1) {
         result = ANVIL_WRITER_ERR_INHERITANCE_CYCLE;
         break;
      }
      for (cur = i + 1; cur && colour[cur - 1] == 1; cur = next[cur - 1]) {
         colour[cur - 1] = 2;
      }
   }
   free(next);
   free(colour);
   return result;
}

/* ----------------------------------------------------------------------- *
 * Reference cycles (BR-2611-anvl-resolver-002). The reader refuses a document where a '$' reference leads back
 * to a container holding it (4054); the builder refuses it at emit or write, as it does a base cycle. The
 * streaming writer cannot, for the same reason it cannot see a base cycle: it holds no document.
 *
 * The rule is the reader's (src/core/resolver.c, "Reference cycles"), on the top-level members: member S has an
 * edge to member T for every reference in S's walkable subtree - its fields and elements at any depth, and the
 * fields it inherits from its bases that it does not override by name, but not through another reference - that
 * resolves, through any chain of references, to the value of T. A cycle in that graph is the error. A plain chain
 * cycle (a := $b; b := $a;) resolves to nothing, so it has no edge. A reference to a name the builder does not
 * hold (an include may supply it) has no edge either, and neither does a base it does not hold.
 *
 * Cost: time and memory O(the document + the merged member count). An inherited field is a vertex of its own, holding
 * the references of its subtree once; a member that inherits it has one edge to it, never a copy of its references.
 * ----------------------------------------------------------------------- */
static size_t member_by_name(const struct anvil_builder_t *b, const char *name) {
   size_t at = wg_nameset_get(&b->names, name);
   return at ? at - 1 : SIZE_MAX;
}

// Test hook: how many edges the reference check of this thread's last emit or write built.
_Thread_local size_t anvil_builder_last_ref_edges;

typedef struct {
   size_t *final;         // member -> the member whose value its reference chain ends in, SIZE_MAX if none
   unsigned char *state;  // 0 not computed, 1 on the current chase, 2 done
   size_t *path;          // scratch of n entries
   size_t gen;    // the number of this check
   size_t total;  // vertices: the members, then the inherited fields that hold a reference
   size_t cur;    // the vertex the edges being added leave
   size_t *start; // total + 1 offsets into sorted
   size_t *from;  // edge sources, in the order the edges were added
   size_t *to;    // edge targets (vertex indices), in the order the edges were added
   size_t *sorted; // the targets grouped by source
   size_t count, cap;
   const struct anvil_node_t **stack; // scratch for the subtree scan
   size_t stack_cap;
} ref_graph;

static size_t ref_final(const struct anvil_builder_t *b, ref_graph *g, size_t j) {
   size_t depth = 0, result = SIZE_MAX;
   for (;;) {
      if (g->state[j] == 2) {
         result = g->final[j];
         break;
      }
      if (g->state[j] == 1) {
         break; // a chain cycle: unresolved
      }
      g->state[j] = 1;
      g->path[depth++] = j;
      const struct anvil_node_t *v = b->members[j]->value;
      if (v->kind != NODE_VARREF) {
         result = j;
         break;
      }
      size_t next = member_by_name(b, v->text);
      if (next == SIZE_MAX) {
         break;
      }
      j = next;
   }
   while (depth > 0) {
      size_t k = g->path[--depth];
      g->final[k] = result;
      g->state[k] = 2;
   }
   return result;
}

static bool ref_edge(ref_graph *g, size_t target) {
   if (g->count == g->cap) {
      size_t cap = g->cap ? g->cap * 2 : 64;
      size_t *bigger_to = realloc(g->to, cap * sizeof *bigger_to);
      if (!bigger_to) {
         return false;
      }
      g->to = bigger_to;
      size_t *bigger_from = realloc(g->from, cap * sizeof *bigger_from);
      if (!bigger_from) {
         return false;
      }
      g->from = bigger_from;
      g->cap = cap;
   }
   g->from[g->count] = g->cur;
   g->to[g->count++] = target;
   return true;
}

// Adds the edges of every reference in the subtree of `root`. Explicit stack, so any depth is fine.
static bool ref_scan(const struct anvil_builder_t *b, ref_graph *g, const struct anvil_node_t *root) {
   size_t top = 0;
   g->stack[top++] = root;
   while (top > 0) {
      const struct anvil_node_t *n = g->stack[--top];
      if (n->kind == NODE_VARREF) {
         size_t t = member_by_name(b, n->text);
         size_t fin = t == SIZE_MAX ? SIZE_MAX : ref_final(b, g, t);
         if (fin != SIZE_MAX && !ref_edge(g, fin)) {
            return false;
         }
         continue;
      }
      if (n->kind != NODE_ARRAY && n->kind != NODE_TUPLE && n->kind != NODE_OBJECT) {
         continue;
      }
      if (top + n->count > g->stack_cap) {
         size_t grown = (top + n->count) * 2;
         const struct anvil_node_t **bigger = realloc((void *)g->stack, grown * sizeof *bigger);
         if (!bigger) {
            return false;
         }
         g->stack = bigger;
         g->stack_cap = grown;
      }
      for (size_t i = 0; i < n->count; i++) {
         g->stack[top++] = n->kind == NODE_OBJECT ? n->members[i]->value : n->elements[i];
      }
   }
   return true;
}

// The edges of member i: its own subtree, then the inherited fields it does not override, nearest base first.
static bool ref_member_edges(const struct anvil_builder_t *b, ref_graph *g, size_t i) {
   const struct anvil_member_t *m = b->members[i];
   g->cur = i;
   if (!ref_scan(b, g, m->value)) {
      return false;
   }
   size_t cur = m->base ? member_by_name(b, m->base) : SIZE_MAX;
   if (cur == SIZE_MAX) {
      return true;
   }
   wg_nameset seen = {0};
   bool ok = true;
   for (size_t k = 0; ok && k < m->value->count; k++) {
      ok = wg_nameset_add(&seen, m->value->members[k]->name) >= 0;
   }
   // The chain is acyclic: check_bases has run.
   while (ok && cur != SIZE_MAX) {
      const struct anvil_member_t *ancestor = b->members[cur];
      for (size_t k = 0; ok && k < ancestor->value->count; k++) {
         const struct anvil_member_t *field = ancestor->value->members[k];
         int added = wg_nameset_add(&seen, field->name);
         struct anvil_member_t *cached = (struct anvil_member_t *)field;
         if (added <= 0) {
            ok = added == 0;
            continue;
         }
         // an inherited field is a vertex of its own, holding the references of its subtree (walked once); a member
         // that inherits it has one edge to it, not a copy of its references. A field with no reference has no vertex.
         if (cached->cache_gen != g->gen) {
            size_t before = g->count;
            cached->cache_node = g->total++;
            g->cur = cached->cache_node;
            ok = ref_scan(b, g, field->value);
            if (g->count == before) {
               g->total--;
               cached->cache_node = SIZE_MAX;
            }
            cached->cache_gen = g->gen;
            g->cur = i;
         }
         ok = ok && (cached->cache_node == SIZE_MAX || ref_edge(g, cached->cache_node));
      }
      cur = ancestor->base ? member_by_name(b, ancestor->base) : SIZE_MAX;
   }
   wg_nameset_free(&seen);
   return ok;
}

// Whether the graph g has a cycle: iterative depth-first search with three colours (1 on the current path,
// 2 done), each member visited once. `pos` is the cursor of a member on the path.
static bool ref_graph_has_cycle(ref_graph *g, bool *memory) {
   size_t n = g->total;
   unsigned char *colour = calloc(n ? n : 1, 1);
   size_t *pos = malloc((n ? n : 1) * sizeof *pos);
   size_t *calls = malloc((n ? n : 1) * sizeof *calls);
   if (!colour || !pos || !calls) {
      free(colour);
      free(pos);
      free(calls);
      *memory = true;
      return false;
   }
   bool cycle = false;
   for (size_t root = 0; !cycle && root < n; root++) {
      if (colour[root]) {
         continue;
      }
      size_t depth = 0;
      calls[depth++] = root;
      colour[root] = 1;
      pos[root] = g->start[root];
      while (!cycle && depth > 0) {
         size_t v = calls[depth - 1];
         if (pos[v] < g->start[v + 1]) {
            size_t w = g->sorted[pos[v]++];
            if (colour[w] == 1) {
               cycle = true;
            } else if (colour[w] == 0) {
               colour[w] = 1;
               pos[w] = g->start[w];
               calls[depth++] = w;
            }
         } else {
            colour[v] = 2;
            depth--;
         }
      }
   }
   free(colour);
   free(pos);
   free(calls);
   return cycle;
}

static anvil_writer_err_code check_references(anvil_builder b) {
   if (b->varref_count == 0 || b->member_count == 0) {
      return ANVIL_WRITER_OK;
   }
   size_t n = b->member_count;
   ref_graph g = {0};
   g.gen = ++b->ref_checks;
   g.final = malloc(n * sizeof *g.final);
   g.state = calloc(n, 1);
   g.path = malloc(n * sizeof *g.path);
   g.total = n;
   g.stack_cap = 64;
   g.stack = malloc(g.stack_cap * sizeof *g.stack);
   anvil_writer_err_code result = g.final && g.state && g.path && g.stack ? ANVIL_WRITER_OK : ANVIL_WRITER_ERR_MEMORY;
   for (size_t i = 0; result == ANVIL_WRITER_OK && i < n; i++) {
      if (!ref_member_edges(b, &g, i)) {
         result = ANVIL_WRITER_ERR_MEMORY;
      }
   }
   if (result == ANVIL_WRITER_OK) { // group the targets by source (counting sort)
      g.start = calloc(g.total + 1, sizeof *g.start);
      g.sorted = malloc((g.count ? g.count : 1) * sizeof *g.sorted);
      result = g.start && g.sorted ? ANVIL_WRITER_OK : ANVIL_WRITER_ERR_MEMORY;
   }
   if (result == ANVIL_WRITER_OK) {
      for (size_t e = 0; e < g.count; e++) {
         g.start[g.from[e] + 1]++;
      }
      for (size_t v = 0; v < g.total; v++) {
         g.start[v + 1] += g.start[v];
      }
      for (size_t e = 0; e < g.count; e++) {
         g.sorted[g.start[g.from[e]]++] = g.to[e];
      }
      for (size_t v = g.total; v > 0; v--) {
         g.start[v] = g.start[v - 1];
      }
      g.start[0] = 0;
      bool memory = false;
      result = ref_graph_has_cycle(&g, &memory) ? ANVIL_WRITER_ERR_REFERENCE_CYCLE
               : memory                           ? ANVIL_WRITER_ERR_MEMORY
                                                  : ANVIL_WRITER_OK;
   }
   anvil_builder_last_ref_edges = g.count;
   free(g.final);
   free(g.state);
   free(g.path);
   free(g.start);
   free(g.sorted);
   free(g.from);
   free(g.to);
   free((void *)g.stack);
   return result;
}

bool anvil_builder_write(anvil_builder b, anvil_writer w) {
   if (!b) {
      return false;
   }
   if (!w) {
      return outcome(b, ANVIL_WRITER_ERR_INVALID_ARGUMENT);
   }
   anvil_writer_err_code bases = check_bases(b);
   if (bases != ANVIL_WRITER_OK) {
      return outcome(b, bases);
   }
   anvil_writer_err_code depth = check_depth(b);
   if (depth != ANVIL_WRITER_OK) {
      return outcome(b, depth);
   }
   anvil_writer_err_code refs = check_references(b);
   if (refs != ANVIL_WRITER_OK) {
      return outcome(b, refs);
   }
   bool ok = true;
   // The reader requires every include before the module attributes (BR-2610-anvl-writer-003), so the
   // includes go first whatever order they were added in; each kind keeps its own order.
   for (size_t i = 0; ok && i < b->header_count; i++) {
      if (b->header[i].is_include) {
         ok = anvil_writer_include(w, b->header[i].item.key);
      }
   }
   for (size_t i = 0; ok && i < b->header_count; i++) {
      const header_item *h = &b->header[i];
      if (h->is_include) {
         continue;
      } else if (h->item.quoted) {
         ok = anvil_writer_attribute_string(w, h->item.key, h->item.value, h->item.value_len);
      } else {
         ok = anvil_writer_attribute(w, h->item.key, h->item.value);
      }
   }
   for (size_t i = 0; ok && i < b->member_count; i++) {
      ok = emit_member(w, b->members[i]);
   }
   return outcome(b, ok ? ANVIL_WRITER_OK : anvil_writer_get_error(w));
}

const char *anvil_builder_emit(anvil_builder b, size_t *length) {
   if (!b) {
      return NULL;
   }
   anvil_writer_dispose(b->emitted);
   b->emitted = anvil_writer_new(b->dialect);
   if (!b->emitted) {
      outcome(b, ANVIL_WRITER_ERR_MEMORY);
      return NULL;
   }
   if (!anvil_builder_write(b, b->emitted) || !anvil_writer_finish(b->emitted)) {
      if (b->err == ANVIL_WRITER_OK) {
         outcome(b, anvil_writer_get_error(b->emitted));
      }
      return NULL;
   }
   return anvil_writer_data(b->emitted, length);
}
