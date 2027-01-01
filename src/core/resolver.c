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
 * resolver.c - Resolution phase (phase 4): $identifier VarRef and        *
 * base/inheritance target validation                                    *
 * ---------------------------------------------------------------------- *
 * Author: BadKraft                                                       *
 * File: src/core/resolver.c                                              *
 * ---------------------------------------------------------------------- *
 * Description:                                                          *
 * Runs once, after every document in the include graph has been through  *
 * a successful doc_parse_body — not per-document, order-independent.     *
 * See notes/resolution-phase.md for the full design.                     *
 * ********************************************************************** */

#include "internal/constants.h"
#include "internal/members.h"
#include "internal/module.h"
#include "internal/source.h"
// ----------------
#include <sigma/farray.h>
#include <sigma/list.h>
#include <sigma/map.h>
#include <sigma/types.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Builds ctx->identifiers: top-level statement name -> anvl_statement, across every document
// in ctx->docs. Only doc->body (a document's own top-level list) is walked, never the flat
// ctx->statements index — that index also carries nested statements, which are never valid
// resolution targets. A duplicate top-level name anywhere in the context — same document or
// across a merged include — is a hard error (see notes/resolution-phase.md "Duplicate names are
// a hard error, full stop").
// Line and column (both 1-based, counted from the start of the file, the way the parser reports
// them) of a pointer into one of the context's source buffers. False if it points into none.
static bool locate_in_sources(module_context ctx, const char *p, usize *line, usize *col,
                              const char **file) {
   for (usize d = 0, n = List.size(ctx->docs); d < n; d++) {
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      if (!doc || !doc->source) {
         continue;
      }
      const char *base = (const char *)Source.data(doc->source);
      usize len = Source.length(doc->source);
      if (!base || p < base || p > base + len) {
         continue;
      }
      usize l = 1, c = 1;
      for (const char *q = base; q < p; q++) {
         if (*q == '\n') {
            l++;
            c = 1;
         } else {
            c++;
         }
      }
      *line = l;
      *col = c;
      if (file) {
         *file = doc->filepath;
      }
      return true;
   }
   return false;
}

static anvl_result build_identifiers(module_context ctx, anvl_err_code *out_err_code) {
   if (!ctx->identifiers) {
      ctx->identifiers = Map.new(ANVL_CTX_DEFAULT_MAP_CAP);
      if (!ctx->identifiers) {
         anvl_error_set(ctx->errors, ANVL_ERR_MEMORY_ALLOC_FAILED, 0, 0, NULL, NULL);
         *out_err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
         return ANVL_RES_ERR;
      }
   }

   usize doc_count = List.size(ctx->docs);
   for (usize d = 0; d < doc_count; d++) {
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      if (!doc || !doc->body) {
         continue;
      }

      int stmt_count = FArray.capacity(doc->body, sizeof(anvl_statement));
      for (int i = 0; i < stmt_count; i++) {
         anvl_statement stmt = NULL;
         FArray.get(doc->body, i, sizeof(anvl_statement), (object *)&stmt);
         if (!stmt) {
            continue;
         }
         usize name_len = Source.slice_length(stmt->name);
         if (name_len == 0) {
            continue; // VARS/IMPORT - no declared name, never a resolvable target
         }
         if (Map.has(ctx->identifiers, stmt->name.start, name_len)) {
            // Report the SECOND occurrence (this statement), and name the first one's line.
            usize line = 0, col = 0, first_line = 0, first_col = 0;
            const char *file = NULL;
            (void)locate_in_sources(ctx, stmt->name.start, &line, &col, &file);
            addr first = 0;
            Map.get(ctx->identifiers, stmt->name.start, name_len, &first);
            bool have_first = first &&
               locate_in_sources(ctx, ((anvl_statement)first)->name.start, &first_line, &first_col, NULL);
            char msg[256];
            if (have_first) {
               snprintf(msg, sizeof(msg),
                        "Duplicate top-level identifier '%.*s' (first declared at line %zu)",
                        (int)(name_len > 100 ? 100 : name_len), stmt->name.start, first_line);
            } else {
               snprintf(msg, sizeof(msg), "Duplicate top-level identifier '%.*s'",
                        (int)(name_len > 100 ? 100 : name_len), stmt->name.start);
            }
            anvl_error_set_message(ctx->errors, ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER, line, col,
                                   file, msg, NULL);
            *out_err_code = ANVL_ERR_RESOLVER_DUPLICATE_IDENTIFIER;
            return ANVL_RES_ERR;
         }
         if (Map.set(ctx->identifiers, stmt->name.start, name_len, (addr)stmt) != 0) { // the map could not grow
            anvl_error_set(ctx->errors, ANVL_ERR_MEMORY_ALLOC_FAILED, 0, 0, NULL, NULL);
            *out_err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
            return ANVL_RES_ERR;
         }
      }
   }
   return ANVL_RES_OK;
}

// Validates every `base` in the context (via the flat ctx->statements index) against
// ctx->identifiers. Only a top-level statement can have a base — the parser rejects one on a nested
// statement (ANVL_ERR_PARSER_NESTED_BASE) — so a base here is always a top-level one, and a base can
// never name a statement that contains the one using it. A base naming nothing in the map is ANVL_ERR_RESOLVER_MISSING_BASE; a
// base naming an anonymous (ANVL_STMT_OBJECT_BLOCK) statement is
// ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS — anonymous objects are immutable and inline, with no
// life of their own independent of the one statement that declares them, so nothing can
// inherit from one (see notes/resolution-phase.md, open question #1).
static anvl_result validate_bases(module_context ctx, anvl_err_code *out_err_code) {
   usize stmt_count = List.size(ctx->statements);
   for (usize i = 0; i < stmt_count; i++) {
      anvl_statement stmt = NULL;
      List.get(ctx->statements, i, (object *)&stmt);
      if (!stmt) {
         continue;
      }
      usize base_len = Source.slice_length(stmt->base);
      if (base_len == 0) {
         continue;
      }

      addr val = 0;
      if (!Map.get(ctx->identifiers, stmt->base.start, base_len, &val)) {
         anvl_error_set(ctx->errors, ANVL_ERR_RESOLVER_MISSING_BASE, 0, 0, NULL, NULL);
         *out_err_code = ANVL_ERR_RESOLVER_MISSING_BASE;
         return ANVL_RES_ERR;
      }
      anvl_statement base_stmt = (anvl_statement)val;
      if (base_stmt->kind == ANVL_STMT_OBJECT_BLOCK) {
         anvl_error_set(ctx->errors, ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS, 0, 0, NULL,
                        NULL);
         *out_err_code = ANVL_ERR_CANNOT_INHERIT_FROM_ANONYMOUS;
         return ANVL_RES_ERR;
      }
      // A base must itself be an object: a scalar, string, array, tuple, blob, VarRef or function
      // has no fields to merge, so inheriting from one is the inheritance error (4020), reported
      // at the base name in the deriving statement.
      if (!base_stmt->value || base_stmt->value->type != ANVL_VALUE_OBJECT) {
         usize line = 0, col = 0;
         const char *file = NULL;
         (void)locate_in_sources(ctx, stmt->base.start, &line, &col, &file);
         anvl_error_set(ctx->errors, ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT, line, col, file,
                        NULL);
         *out_err_code = ANVL_ERR_PARSER_INHERITANCE_REQUIRES_OBJECT;
         return ANVL_RES_ERR;
      }
   }
   return ANVL_RES_OK;
}

/* ---------------------------------------------------------------------- *
 * Inheritance (BR-2612-anvl-resolve-001)
 *
 * A statement with a base is linked to it, never given copies of its members: its own list stays as parsed, and its
 * object value gets a view (internal/member_view.h) that answers for its own members, then its ancestors', nearest
 * ancestor first, a name already seen skipped. The views are added base first and sealed once, so load time and memory
 * are linear in the document for every inheritance shape (O(own members * log) to build them). A chain of bases that
 * leads back to itself is ANVL_ERR_RESOLVER_CYCLE_DETECTED (4050), found while walking up to the first linked ancestor;
 * the walk and its order are what decide which statements a failed document shows linked.
 * ---------------------------------------------------------------------- */
typedef struct {
   anvl_statement stmt, base;
} mg_step;

typedef struct {
   mg_step *walk; // the statements on the walk up a chain, derived first (stack_walk until it is outgrown)
   usize walk_cap;
   uint32_t *attr_of; // by member view id: the id of the statement's attribute view (ATTR_OWN_ONLY), ANVL_VIEW_NONE for none
   usize attr_cap;
} mg_state;

// anvl_statement_t.link: untouched (the arena hands out zeroed memory), on the walk up a chain, done without a view, or
// LINK_VIEW + the id of its view.
enum { LINK_NONE, LINK_WALKING, LINK_DONE, LINK_VIEW };

// In mg_state.attr_of: the view holds only what its statement writes, made for those that inherit from it. The
// statement itself reads its own list.
#define ATTR_OWN_ONLY 0x80000000u

// Makes the view of the attributes `stmt` writes over the view `below`, and remembers it under the member view `id`.
// false on running out of memory.
static bool mg_put_attributes(module_context ctx, mg_state *m, anvl_statement stmt, uint32_t id, uint32_t below) {
   if (id >= m->attr_cap) {
      usize cap = (usize)id * 2 + 16;
      uint32_t *grown = realloc(m->attr_of, cap * sizeof *grown);
      if (!grown) {
         return false;
      }
      memset(grown + m->attr_cap, 0xFF, (cap - m->attr_cap) * sizeof *grown); // ANVL_VIEW_NONE
      m->attr_of = grown;
      m->attr_cap = cap;
   }
   m->attr_of[id] = anvl_views_add_attributes(anvl_views_attributes(ctx->views), stmt->attributes, stmt, below);
   return m->attr_of[id] != ANVL_VIEW_NONE;
}

// The attribute view of `stmt`, whose member view is `id` over `base`'s, made only when it inherits some attribute
// (FR-2612-anvl-spec-007): otherwise its own list is all it resolves to, and it costs nothing. A base without a view
// resolves to its own list too, so it gets one here, the first time something inherits from it (still before the
// views are sealed). false on running out of memory.
static bool mg_add_attributes(module_context ctx, mg_state *m, anvl_statement stmt, uint32_t id, anvl_statement base_stmt) {
   if (!base_stmt) {
      return true; // a root inherits nothing
   }
   uint32_t base = base_stmt->link - LINK_VIEW;
   uint32_t below = base < m->attr_cap ? m->attr_of[base] : ANVL_VIEW_NONE;
   if (below == ANVL_VIEW_NONE) {
      if (!base_stmt->attributes) {
         return true;
      }
      if (!mg_put_attributes(ctx, m, base_stmt, base, ANVL_VIEW_NONE)) {
         return false;
      }
      below = m->attr_of[base];
      m->attr_of[base] |= ATTR_OWN_ONLY;
   } else {
      below &= ~ATTR_OWN_ONLY;
   }
   return mg_put_attributes(ctx, m, stmt, id, below);
}

static bool mg_add_view(module_context ctx, mg_state *m, anvl_statement stmt, anvl_statement base_stmt) {
   uint32_t base = base_stmt ? base_stmt->link - LINK_VIEW : ANVL_VIEW_NONE;
   uint32_t id = anvl_views_add(ctx->views, anvl_statement_object(stmt), base);
   if (id == ANVL_VIEW_NONE) {
      return false; // out of memory: the base given here was added
   }
   stmt->link = LINK_VIEW + id;
   return mg_add_attributes(ctx, m, stmt, id, base_stmt);
}

// Adds the view of `stmt` over its base's, adding the base's first when it has none yet (the root of a chain).
// false on running out of memory.
static bool mg_link_one(module_context ctx, mg_state *m, anvl_statement stmt, anvl_statement base) {
   if (!anvl_statement_object(stmt)) {
      stmt->link = LINK_DONE;
      return true;
   }
   if (!ctx->views && !(ctx->views = anvl_views_new())) {
      return false;
   }
   if (base->link < LINK_VIEW && !mg_add_view(ctx, m, base, NULL)) {
      return false;
   }
   return mg_add_view(ctx, m, stmt, base);
}

// Seals the views and gives each derived object its own. false when that fails: no object then reads a view.
static bool mg_attach(module_context ctx, const mg_state *m) {
   if (!ctx->views) {
      return true;
   }
   if (!anvl_views_seal(ctx->views)) {
      return false;
   }
   usize stmt_count = List.size(ctx->statements);
   for (usize i = 0; i < stmt_count; i++) {
      anvl_statement stmt = NULL;
      List.get(ctx->statements, i, (object *)&stmt);
      if (stmt && stmt->link >= LINK_VIEW && Source.slice_length(stmt->base) != 0) {
         uint32_t id = stmt->link - LINK_VIEW;
         anvl_members_attach(stmt->value, anvl_views_get(ctx->views, id));
         if (id < m->attr_cap && m->attr_of[id] < ATTR_OWN_ONLY) { // neither none nor own only
            anvl_members_attach_attributes(stmt->value, anvl_views_get(anvl_views_attributes(ctx->views), m->attr_of[id]));
         }
      }
   }
   return true;
}

// Makes the memory error the load's error, replacing a 4050 already recorded: the failed document of a 4050 shows the
// inherited members, which this load cannot. The record is rewritten in place, so this needs no memory.
static void mg_report_memory(module_context ctx) {
   anvl_error recorded = anvl_error_get(ctx->errors, 0);
   if (!recorded) {
      anvl_error_set(ctx->errors, ANVL_ERR_MEMORY_ALLOC_FAILED, 0, 0, NULL, NULL);
      return;
   }
   recorded->code = ANVL_ERR_MEMORY_ALLOC_FAILED;
   recorded->message = anvl_error_code_message(ANVL_ERR_MEMORY_ALLOC_FAILED);
}

// Links `stmt` and, first, every ancestor that is not linked yet. Iterative: a chain of 100000 is as safe as one of three.
// ANVL_ERR_RESOLVER_CYCLE_DETECTED when the chain leads back to a statement on the walk.
static anvl_result mg_link_chain(module_context ctx, mg_state *m, mg_step *stack_walk, anvl_statement stmt,
                                  anvl_err_code *out_err_code) {
   usize depth = 0;
   anvl_statement cur = stmt;
   for (;;) {
      if (cur->link >= LINK_DONE) {
         break;
      }
      if (cur->link == LINK_WALKING) {
         anvl_error_set(ctx->errors, ANVL_ERR_RESOLVER_CYCLE_DETECTED, 0, 0, NULL, NULL);
         *out_err_code = ANVL_ERR_RESOLVER_CYCLE_DETECTED;
         return ANVL_RES_ERR;
      }
      addr val = 0;
      if (!Map.get(ctx->identifiers, cur->base.start, Source.slice_length(cur->base), &val)) {
         cur->link = LINK_DONE; // unreachable - validate_bases already confirmed this exists
         break;
      }
      anvl_statement base_stmt = (anvl_statement)val;
      if (depth == m->walk_cap) {
         usize cap = m->walk_cap * 2;
         mg_step *grown = malloc(cap * sizeof *grown);
         if (!grown) {
            anvl_error_set(ctx->errors, ANVL_ERR_MEMORY_ALLOC_FAILED, 0, 0, NULL, NULL);
            *out_err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
            return ANVL_RES_ERR;
         }
         memcpy(grown, m->walk, depth * sizeof *grown);
         if (m->walk != stack_walk) {
            free(m->walk);
         }
         m->walk = grown;
         m->walk_cap = cap;
      }
      cur->link = LINK_WALKING;
      m->walk[depth++] = (mg_step){cur, base_stmt};
      if (Source.slice_length(base_stmt->base) == 0) {
         break; // the root of the chain
      }
      cur = base_stmt;
   }
   while (depth > 0) { // base first
      mg_step step = m->walk[--depth];
      if (!mg_link_one(ctx, m, step.stmt, step.base)) {
         anvl_error_set(ctx->errors, ANVL_ERR_MEMORY_ALLOC_FAILED, 0, 0, NULL, NULL);
         *out_err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
         return ANVL_RES_ERR;
      }
   }
   return ANVL_RES_OK;
}

// Links every statement of the context that has a non-empty base (only top-level statements do; the parser rejects a
// base on a nested one), bases first, and attaches the views. See the comment above.
static anvl_result link_all_inheritance(module_context ctx, anvl_err_code *out_err_code) {
   mg_step stack_walk[32];
   mg_state m = {.walk = stack_walk, .walk_cap = 32};
   anvl_result res = ANVL_RES_OK;
   usize stmt_count = List.size(ctx->statements);
   for (usize i = 0; res == ANVL_RES_OK && i < stmt_count; i++) {
      anvl_statement stmt = NULL;
      List.get(ctx->statements, i, (object *)&stmt);
      if (stmt && Source.slice_length(stmt->base) != 0) {
         res = mg_link_chain(ctx, &m, stack_walk, stmt, out_err_code);
      }
   }
   if (m.walk != stack_walk) {
      free(m.walk);
   }
   // also after an error: what was linked before it shows on the failed document
   bool attached = mg_attach(ctx, &m);
   free(m.attr_of);
   if (!attached || (res != ANVL_RES_OK && !anvl_error_is_set(ctx->errors))) { // or the error itself found no memory
      mg_report_memory(ctx);
      *out_err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      return ANVL_RES_ERR;
   }
   return res;
}

// Chases a VarRef target to its final concrete value, following a chain of VarRefs
// (`a := $b; b := $c;` resolves all the way to c's value, not just one hop to b's).
// Cycle-safe without a visited set: with N distinct top-level names in ctx->identifiers, any
// non-cyclic chase terminates (hits a concrete value or a miss) within N hops, since each hop
// consumes one distinct name — so a chase still going after N+1 hops must have revisited a
// name, i.e. a cycle. Returns NULL for a missing target or a cycle — neither is an error for a
// VarRef, only an unset `.varref.resolved`. A block-form (OBJECT_BLOCK) target resolves like any
// other: the parser gives it an OBJECT value of its own, and a reference is a read (a block cannot
// be a base, but it can be read — BR-2610-anvl-resolver-001).
static anvl_value resolve_varref_chain(module_context ctx, anvl_slice target) {
   usize max_hops = Map.count(ctx->identifiers) + 1;
   anvl_slice current = target;

   for (usize hop = 0; hop < max_hops; hop++) {
      usize len = Source.slice_length(current);
      addr val = 0;
      if (!Map.get(ctx->identifiers, current.start, len, &val)) {
         return NULL; // missing target
      }
      anvl_statement stmt = (anvl_statement)val;
      if (!stmt->value) {
         return NULL; // nothing to alias
      }
      if (stmt->value->type != ANVL_VALUE_VARREF) {
         return stmt->value; // final concrete value
      }
      current = stmt->value->varref.target; // keep chasing
   }
   return NULL; // exceeded max_hops without terminating - a cycle
}

// The end of the reference chain through a top-level statement whose value is a reference, remembered
// (FR-2611-anvl-resolver-001, part 2). The end of a chain is the same for every reference on it, so a plain chain of N
// statements is chased once, not N times; a chain that leads into a cycle ends in NULL for every statement on or before it.
typedef struct {
   anvl_statement stmt; // a statement whose value is a VarRef
   anvl_value end;      // the concrete value at the end of its chain, NULL for a cycle, a miss or nothing to alias
   uint8_t state;       // 1 on the walk being made, 2 known
} vc_entry;

typedef struct {
   vc_entry *entries; // open addressing by statement pointer
   usize cap, count;  // cap is a power of two, or 0 before the first reference to a reference
   anvl_statement *walk;
   usize walk_cap;
   bool failed; // out of memory: the caller falls back to resolve_varref_chain
} vc_memo;

static vc_entry *vc_find(vc_memo *m, anvl_statement stmt, bool insert) {
   if (insert && (m->count + 1) * 2 > m->cap) {
      usize cap = m->cap ? m->cap * 2 : 64;
      vc_entry *grown = calloc(cap, sizeof *grown);
      if (!grown) {
         m->failed = true;
         return NULL;
      }
      for (usize i = 0; i < m->cap; i++) {
         if (m->entries[i].stmt) {
            usize at = (usize)((((unsigned long long)(usize)m->entries[i].stmt >> 4) * 0x9E3779B97F4A7C15ull) >> 24) & (cap - 1);
            while (grown[at].stmt) {
               at = (at + 1) & (cap - 1);
            }
            grown[at] = m->entries[i];
         }
      }
      free(m->entries);
      m->entries = grown;
      m->cap = cap;
   }
   if (!m->cap) {
      return NULL;
   }
   usize at = (usize)((((unsigned long long)(usize)stmt >> 4) * 0x9E3779B97F4A7C15ull) >> 24) & (m->cap - 1);
   while (m->entries[at].stmt && m->entries[at].stmt != stmt) {
      at = (at + 1) & (m->cap - 1);
   }
   if (m->entries[at].stmt == stmt) {
      return &m->entries[at];
   }
   if (!insert) {
      return NULL;
   }
   m->entries[at].stmt = stmt;
   m->count++;
   return &m->entries[at];
}

// resolve_varref_chain with the ends of the chains remembered. Same result for every reference.
static anvl_value resolve_varref_chain_memo(module_context ctx, vc_memo *m, anvl_slice target) {
   usize depth = 0;
   anvl_value end = NULL;
   anvl_slice current = target;
   for (;;) {
      addr val = 0;
      if (!Map.get(ctx->identifiers, current.start, Source.slice_length(current), &val)) {
         break; // missing target
      }
      anvl_statement stmt = (anvl_statement)val;
      if (!stmt->value) {
         break; // nothing to alias
      }
      if (stmt->value->type != ANVL_VALUE_VARREF) {
         end = stmt->value; // final concrete value
         break;
      }
      vc_entry *known = vc_find(m, stmt, false);
      if (known) {
         if (known->state == 2) {
            end = known->end;
         }
         break; // known end, or a statement already on this walk: a cycle
      }
      if (depth == m->walk_cap) {
         usize cap = m->walk_cap ? m->walk_cap * 2 : 64;
         anvl_statement *grown = realloc(m->walk, cap * sizeof *grown);
         if (!grown) {
            m->failed = true;
            return NULL;
         }
         m->walk = grown;
         m->walk_cap = cap;
      }
      vc_entry *e = vc_find(m, stmt, true);
      if (!e) {
         return NULL;
      }
      e->state = 1;
      m->walk[depth++] = stmt;
      current = stmt->value->varref.target; // keep chasing
   }
   while (depth > 0) {
      vc_entry *e = vc_find(m, m->walk[--depth], false);
      e->end = end;
      e->state = 2;
   }
   return end;
}

// Finds every ANVL_VALUE_VARREF in one flat pass over ctx->values (already indexes every
// anvl_value at any nesting depth - see mod_ctx_dispose's own use of the same index) and sets
// .varref.resolved on each. Never fails - see resolve_varref_chain.
static usize resolve_varrefs(module_context ctx) {
   usize resolved = 0;
   usize value_count = List.size(ctx->values);
   vc_memo memo = {0};
   for (usize i = 0; i < value_count; i++) {
      anvl_value v = NULL;
      List.get(ctx->values, i, (object *)&v);
      if (!v || v->type != ANVL_VALUE_VARREF) {
         continue;
      }
      v->varref.resolved = memo.failed ? resolve_varref_chain(ctx, v->varref.target)
                                       : resolve_varref_chain_memo(ctx, &memo, v->varref.target);
      if (memo.failed && !v->varref.resolved) { // the memo gave up part-way: redo this one without it
         v->varref.resolved = resolve_varref_chain(ctx, v->varref.target);
      }
      resolved += v->varref.resolved != NULL;
   }
   free(memo.entries);
   free(memo.walk);
   return resolved;
}

/* ---------------------------------------------------------------------- *
 * Reference cycles (BR-2611-anvl-resolver-002)
 *
 * A `$` reference that leads back to a container holding it is an error. Treat the resolved document as a
 * graph. A walker standing on a value reaches (1) a container's own members (object fields, array and tuple
 * elements), (2) the fields it inherits from a base, the base's own statements, which are members of its object too, and (3) through a resolved `$` reference, the target statement's value. A cycle in
 * that graph is the error. A plain reference chain cycle (`a := $b; b := $a;`) is not part of it: it stays
 * unresolved (`.resolved` NULL), so a walker has no edge to follow.
 *
 * The graph collapses to the top-level statements. A reference always resolves to the value of one top-level
 * statement (the end of its chain), so a cycle must run through such values: statement S has an edge to
 * statement T for every resolved reference in S's walkable subtree (members and inherited fields, but not
 * through another reference) whose final target is T's value. A cycle exists exactly when some edge S -> T has
 * T able to reach S again (T == S included): both ends then lie in one strongly connected component.
 *
 * WHICH REFERENCE IS REPORTED. The error is at the `$` of one reference, chosen by this rule: among all the
 * references that lie on a cycle (a reference counts when some statement S whose walkable subtree holds it,
 * its own or through an inherited field, has the edge S -> T on a cycle), the first in source order, the
 * documents taken in load order (ctx->docs: the root is document 0, then the includes in the pre-order of the
 * dump's `doc` records) and, inside a document, by byte offset. The rule does not depend on how the search
 * visits the statements.
 *
 * Cost: time and memory O(size of the document and of the views), never of what the document resolves to. The members of
 * derived statements are reached through what their views share (internal/member_view.h): a member is a vertex, holding
 * the references of its subtree once, and an inner node of a view's tree is a vertex with an edge to each half that
 * holds a reference (member_view: O(own log n) nodes per object). A deriving statement has one edge to its view's tree,
 * or, for a small view, at most 16 to its members. So every reference is visited at most twice, and reachability, hence
 * which references lie on a cycle, is that of the walker's graph. The components are found iteratively (Tarjan);
 * nothing recurses, so a chain of 100000 statements is as safe as one of three. The counts are 32 bits and checked: a
 * graph of 4 billion vertices or edges is refused as out of memory, never wrapped. Documents with no resolved
 * reference skip the pass.
 * ---------------------------------------------------------------------- */
_Thread_local usize anvl_resolver_last_edges;

#define RC_NONE UINT32_MAX

typedef struct {
   anvl_value value; // a top-level statement's value
   uint32_t doc;     // index in ctx->docs
   bool derived;     // the statement has a base: its members include statements of its bases
} rc_node;

typedef struct {
   anvl_value ref;  // the VarRef value (its text.start is the `$`), or NULL for an edge from a statement to a field it inherits
   uint32_t from;   // graph index of the statement, or of the inherited field, that holds the reference
   uint32_t target; // graph index of the statement whose value the reference resolves to, or of the inherited field
} rc_edge;

typedef struct {
   anvl_value key; // the value of a field of a statement that has a base
   uint32_t node;  // its graph index (a vertex of its own, holding the references of its subtree), RC_NONE if it holds none
} rc_cached;

typedef struct {
   module_context ctx;
   rc_node *nodes;
   uint32_t n;      // statements; the vertices after them are inherited fields
   uint32_t total;  // statements + field vertices
   uint32_t *adj;   // edge indices grouped by `from`; start[v] .. start[v + 1] are the edges out of vertex v
   uint32_t *table;  // open addressing: a concrete (non-reference) value -> its node index + 1, 0 for a free slot
   usize table_cap;  // a power of two
   uint32_t *start;  // total + 1 offsets into adj
   rc_edge *edges;
   usize edge_count, edge_cap;
   uint32_t *comp;   // node -> strongly connected component
   anvl_value best;  // the reference to report so far
   usize best_doc;
   rc_cached *cache; // open addressing: a field's value -> its vertex, so an aliased field is walked once
   usize cache_cap, cache_count;
   uint32_t *branch; // by inner ref of a view's tree: 0 not visited, 1 no reference below, else its vertex + 2
} rc_graph;

static usize rc_hash(const void *p, usize cap) {
   return (usize)((((unsigned long long)(usize)p >> 4) * 0x9E3779B97F4A7C15ull) >> 24) & (cap - 1);
}

// The node whose value is `value`, RC_NONE if none. A resolved reference points at the concrete value that the end
// of its chain of references holds (resolve_varref_chain), which is the value of one top-level statement.
static uint32_t rc_node_of(const rc_graph *g, const void *value) {
   for (usize at = rc_hash(value, g->table_cap); g->table[at]; at = (at + 1) & (g->table_cap - 1)) {
      if (g->nodes[g->table[at] - 1].value == value) {
         return g->table[at] - 1;
      }
   }
   return RC_NONE;
}

// Index in ctx->docs of the document whose source buffer holds p. `hint` is tried first.
static usize rc_doc_of(module_context ctx, const char *p, usize hint) {
   usize count = List.size(ctx->docs);
   for (usize k = 0; k < count; k++) {
      usize d = k == 0 ? hint : (k - 1 < hint ? k - 1 : k);
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      const char *base = doc && doc->source ? (const char *)Source.data(doc->source) : NULL;
      if (base && p >= base && p <= base + Source.length(doc->source)) {
         return d;
      }
   }
   return RC_NONE;
}

static bool rc_add_edge(rc_graph *g, uint32_t from, anvl_value ref, uint32_t target) {
   if (g->edge_count >= UINT32_MAX - 1) {
      return false; // the counts are 32 bits: a graph this size is refused as out of memory, never wrapped
   }
   if (g->edge_count == g->edge_cap) {
      usize cap = g->edge_cap ? g->edge_cap * 2 : 64;
      rc_edge *bigger = realloc(g->edges, cap * sizeof *bigger);
      if (!bigger) {
         return false;
      }
      g->edges = bigger;
      g->edge_cap = cap;
   }
   g->edges[g->edge_count++] = (rc_edge){ref, from, target};
   return true;
}

// Adds an edge for each resolved reference in the walkable subtree of node i (members and elements at any depth,
// inherited fields; not through another reference). `stack` is a reusable scratch; false means out of memory.
static bool rc_scan_value(rc_graph *g, uint32_t from, anvl_value root, anvl_value **stack, usize *cap) {
   usize top = 0;
   (*stack)[top++] = root;
   while (top > 0) {
      anvl_value v = (*stack)[--top];
      list items = NULL;
      bool is_object = false;
      switch (v->type) {
      case ANVL_VALUE_VARREF: {
         uint32_t t = v->varref.resolved ? rc_node_of(g, v->varref.resolved) : RC_NONE;
         if (t != RC_NONE && !rc_add_edge(g, from, v, t)) {
            return false;
         }
         continue;
      }
      case ANVL_VALUE_ARRAY:
      case ANVL_VALUE_TUPLE:
         items = anvl_elements(v);
         break;
      case ANVL_VALUE_OBJECT:
         is_object = true;
         break;
      default:
         continue;
      }
      usize count = is_object ? anvl_members_count(v) : items ? List.size(items) : 0;
      if (top + count > *cap) {
         usize grown = (top + count) * 2;
         anvl_value *bigger = realloc(*stack, grown * sizeof **stack);
         if (!bigger) {
            return false;
         }
         *stack = bigger;
         *cap = grown;
      }
      for (usize k = 0; k < count; k++) {
         anvl_value child = NULL;
         if (is_object) {
            anvl_statement member = anvl_members_at(v, k);
            child = member ? member->value : NULL;
         } else {
            List.get(items, k, (object *)&child);
         }
         if (child) {
            (*stack)[top++] = child;
         }
      }
   }
   return true;
}

// The slot for field value v: the one holding it, or the empty one where it belongs. NULL when the table is empty.
static rc_cached *rc_cache_slot(const rc_graph *g, anvl_value v) {
   if (!g->cache_cap) {
      return NULL;
   }
   usize at = rc_hash(v, g->cache_cap);
   while (g->cache[at].key && g->cache[at].key != v) {
      at = (at + 1) & (g->cache_cap - 1);
   }
   return &g->cache[at];
}

static bool rc_cache_put(rc_graph *g, anvl_value v, uint32_t node) {
   if (g->cache_count * 2 >= g->cache_cap) {
      rc_cached *old = g->cache;
      usize old_cap = g->cache_cap;
      g->cache_cap = old_cap ? old_cap * 2 : 64;
      g->cache = calloc(g->cache_cap, sizeof *g->cache);
      if (!g->cache) {
         g->cache = old;
         g->cache_cap = old_cap;
         return false;
      }
      for (usize k = 0; k < old_cap; k++) {
         if (old[k].key) {
            *rc_cache_slot(g, old[k].key) = old[k];
         }
      }
      free(old);
   }
   *rc_cache_slot(g, v) = (rc_cached){v, node};
   g->cache_count++;
   return true;
}

// The vertex holding the references of the subtree of member f of a derived statement, RC_NONE when it holds none. A
// member is the same statement in every object that has it, so its subtree is walked once.
static bool rc_field(rc_graph *g, anvl_statement f, anvl_value **stack, usize *cap, uint32_t *node) {
   *node = RC_NONE;
   if (!f || !f->value) {
      return true;
   }
   rc_cached *c = rc_cache_slot(g, f->value);
   if (c && c->key == f->value) {
      *node = c->node;
      return true;
   }
   usize before = g->edge_count;
   if (g->total >= UINT32_MAX - 2) {
      return false;
   }
   *node = g->total++;
   if (!rc_scan_value(g, *node, f->value, stack, cap)) {
      return false;
   }
   if (g->edge_count == before) { // no reference in it: no vertex
      g->total--;
      *node = RC_NONE;
   }
   return rc_cache_put(g, f->value, *node);
}

// The vertex for the members below `ref` of a view's tree, RC_NONE when no reference is below. Views share their trees,
// so each inner node is one vertex however many objects have its members, and a node with one such child is that child:
// a walker reaches the same references either way. The depth is at most 32.
static bool rc_tree(rc_graph *g, const anvl_view *view, uint32_t ref, anvl_value **stack, usize *cap, uint32_t *node) {
   anvl_statement f = anvl_view_leaf(view, ref);
   if (f) {
      return rc_field(g, f, stack, cap, node);
   }
   if (g->branch[ref]) {
      *node = g->branch[ref] == 1 ? RC_NONE : g->branch[ref] - 2;
      return true;
   }
   uint32_t child[2], low = RC_NONE, high = RC_NONE;
   anvl_view_children(view, ref, child);
   if (!rc_tree(g, view, child[0], stack, cap, &low) || !rc_tree(g, view, child[1], stack, cap, &high)) {
      return false;
   }
   *node = low == RC_NONE ? high : low;
   if (low != RC_NONE && high != RC_NONE) {
      if (g->total >= UINT32_MAX - 2) {
         return false;
      }
      *node = g->total++;
      if (!rc_add_edge(g, *node, NULL, low) || !rc_add_edge(g, *node, NULL, high)) {
         return false;
      }
   }
   g->branch[ref] = *node == RC_NONE ? 1 : *node + 2;
   return true;
}

// Adds the edges of statement i. A statement with a base has members of its own and of its bases: one edge to the vertex
// of its view's tree, or, for a small view (which has none), one to each member that holds a reference.
static bool rc_scan(rc_graph *g, uint32_t i, anvl_value **stack, usize *cap) {
   anvl_value root = g->nodes[i].value;
   if (!g->nodes[i].derived || root->type != ANVL_VALUE_OBJECT) {
      return rc_scan_value(g, i, root, stack, cap);
   }
   const anvl_view *view = anvl_members_view(root);
   uint32_t tree = anvl_view_root(view), node = RC_NONE;
   if (tree) {
      return rc_tree(g, view, tree, stack, cap, &node) && (node == RC_NONE || rc_add_edge(g, i, NULL, node));
   }
   anvl_member_cursor fields = anvl_members_cursor(root);
   for (anvl_statement f = NULL; anvl_members_next(&fields, &f);) {
      if (!rc_field(g, f, stack, cap, &node) || (node != RC_NONE && !rc_add_edge(g, i, NULL, node))) {
         return false;
      }
   }
   return true;
}

// Fills g->comp with the strongly connected components: Tarjan's algorithm, iterative (an explicit call stack), so a
// chain of 100000 statements does not recurse. Two nodes are in one component exactly when each can reach the other.
static bool rc_components(rc_graph *g) {
   usize n = g->total;
   uint32_t *mem = calloc(n ? 5 * n : 1, sizeof *mem);
   if (!mem) {
      return false;
   }
   uint32_t *order = mem, *low = mem + n, *cursor = mem + 2 * n, *stack = mem + 3 * n, *calls = mem + 4 * n;
   uint32_t next_order = 1, next_comp = 0;
   usize sp = 0;
   for (usize i = 0; i < n; i++) {
      g->comp[i] = RC_NONE;
   }
   for (uint32_t root = 0; root < n; root++) {
      usize depth = 0;
      if (order[root]) {
         continue;
      }
      order[root] = low[root] = next_order++;
      cursor[root] = g->start[root];
      calls[depth++] = stack[sp++] = root;
      while (depth > 0) {
         uint32_t v = calls[depth - 1];
         if (cursor[v] < g->start[v + 1]) {
            uint32_t w = g->edges[g->adj[cursor[v]++]].target;
            if (!order[w]) {
               order[w] = low[w] = next_order++;
               cursor[w] = g->start[w];
               calls[depth++] = stack[sp++] = w;
            } else if (g->comp[w] == RC_NONE && order[w] < low[v]) { // w is on Tarjan's stack
               low[v] = order[w];
            }
            continue;
         }
         if (low[v] == order[v]) {
            for (uint32_t w = RC_NONE; w != v;) {
               g->comp[w = stack[--sp]] = next_comp;
            }
            next_comp++;
         }
         depth--;
         if (depth > 0 && low[v] < low[calls[depth - 1]]) {
            low[calls[depth - 1]] = low[v];
         }
      }
   }
   free(mem);
   return true;
}

// ANVL_RES_ERR with *out_err_code set when a reference leads back to a container holding it, or on running out of
// memory. The error is at the `$` of the first reference that lies on a cycle: the documents in load order, then the
// byte offset in a document.
static anvl_result check_reference_cycles(module_context ctx, anvl_err_code *out_err_code) {
   rc_graph g = {.ctx = ctx};
   anvl_value *stack = NULL;
   usize stack_cap = 64;
   usize capacity = 0, doc_count = List.size(ctx->docs);
   for (usize d = 0; d < doc_count; d++) {
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      capacity += doc && doc->body ? (usize)FArray.capacity(doc->body, sizeof(anvl_statement)) : 0;
   }
   for (g.table_cap = 16; g.table_cap < capacity * 2;) {
      g.table_cap *= 2;
   }
   g.nodes = malloc((capacity ? capacity : 1) * sizeof *g.nodes);
   g.table = calloc(g.table_cap, sizeof *g.table);
   stack = malloc(stack_cap * sizeof *stack);
   usize branches = anvl_views_node_count(ctx->views);
   g.branch = branches ? calloc(branches, sizeof *g.branch) : NULL;
   bool ok = g.nodes && g.table && stack && (g.branch || !branches);
   for (usize d = 0; ok && d < doc_count; d++) {
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      for (usize i = 0; doc && doc->body && i < (usize)FArray.capacity(doc->body, sizeof(anvl_statement)); i++) {
         anvl_statement stmt = NULL;
         FArray.get(doc->body, (int)i, sizeof(anvl_statement), (object *)&stmt);
         if (!stmt || !stmt->value || Source.slice_length(stmt->name) == 0) {
            continue;
         }
         g.nodes[g.n] = (rc_node){stmt->value, (uint32_t)d, Source.slice_length(stmt->base) != 0};
         if (stmt->value->type != ANVL_VALUE_VARREF) { // a reference resolves to a concrete value, never to a reference
            usize at = rc_hash(stmt->value, g.table_cap);
            while (g.table[at]) {
               at = (at + 1) & (g.table_cap - 1);
            }
            g.table[at] = g.n + 1;
         }
         g.n++;
      }
   }
   g.total = g.n;
   for (uint32_t i = 0; ok && i < g.n; i++) {
      ok = rc_scan(&g, i, &stack, &stack_cap);
   }
   // group the edges by the vertex they leave (counting sort), then find the components of statements and inherited fields
   g.start = ok ? calloc((usize)g.total + 1, sizeof *g.start) : NULL;
   g.adj = ok ? malloc((g.edge_count ? g.edge_count : 1) * sizeof *g.adj) : NULL;
   g.comp = ok ? malloc((g.total ? g.total : 1) * sizeof *g.comp) : NULL;
   ok = ok && g.start && g.adj && g.comp;
   for (usize e = 0; ok && e < g.edge_count; e++) {
      g.start[g.edges[e].from + 1]++;
   }
   for (usize v = 0; ok && v < g.total; v++) {
      g.start[v + 1] += g.start[v];
   }
   for (usize e = 0; ok && e < g.edge_count; e++) {
      g.adj[g.start[g.edges[e].from]++] = (uint32_t)e;
   }
   for (usize v = g.total; ok && v > 0; v--) { // the fill moved every start[v] to the end of its group: shift back
      g.start[v] = g.start[v - 1];
   }
   if (ok) {
      g.start[0] = 0;
      ok = rc_components(&g);
   }
   // a reference whose holder (its statement, or the inherited field that holds it) is in the component of its target
   // closes a cycle (a self edge included)
   for (usize e = 0; ok && e < g.edge_count; e++) {
      anvl_value ref = g.edges[e].ref;
      if (!ref || g.comp[g.edges[e].from] != g.comp[g.edges[e].target]) {
         continue;
      }
      usize d = rc_doc_of(ctx, ref->text.start, g.edges[e].from < g.n ? g.nodes[g.edges[e].from].doc : 0);
      if (!g.best || d < g.best_doc || (d == g.best_doc && ref->text.start < g.best->text.start)) {
         g.best = ref;
         g.best_doc = d;
      }
   }
   free(stack);
   free(g.nodes);
   free(g.table);
   free(g.start);
   free(g.adj);
   free(g.comp);
   free(g.edges);
   free(g.cache);
   free(g.branch);
   anvl_resolver_last_edges = g.edge_count;
   if (!ok) {
      anvl_error_set(ctx->errors, ANVL_ERR_MEMORY_ALLOC_FAILED, 0, 0, NULL, NULL);
      *out_err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      return ANVL_RES_ERR;
   }
   if (!g.best) {
      return ANVL_RES_OK;
   }
   usize line = 0, col = 0;
   const char *file = NULL;
   (void)locate_in_sources(ctx, g.best->text.start, &line, &col, &file);
   anvl_error_set(ctx->errors, ANVL_ERR_RESOLVER_REFERENCE_CYCLE, line, col, file, NULL);
   *out_err_code = ANVL_ERR_RESOLVER_REFERENCE_CYCLE;
   return ANVL_RES_ERR;
}

/* ---------------------------------------------------------------------- *
 * The expansion budget (FR-2611-anvl-js-v014-002 part c)
 *
 * Only a load with anvil_load_options.max_expanded_nodes set gets here; without it none of this runs. The expanded
 * size is the number of value nodes a walker visits when every `$` reference is replaced by a copy of the value it
 * refers to (a reference counts as its target, not as itself; an unresolved one is a leaf of 1) and every derived
 * statement holds a copy of the fields it inherits. It is counted, never walked: the vertices are the top-level
 * statements, the inherited members' values and the inner nodes that the views' trees share (a node's total is the
 * sum over its members; a small view has no tree, and at most 16 members). A vertex's own count is the nodes of its
 * subtree up to its references, and its edges are those references and halves, so its total is its own count plus the
 * totals of its targets, each computed once: the cost is that of what the document writes and of the views, never of
 * what it resolves to. The graph is acyclic (check_reference_cycles ran first), so a depth-first postorder, with an explicit stack
 * and saturating 64-bit sums, fills the totals.
 * ---------------------------------------------------------------------- */
_Thread_local usize anvl_expansion_last_work;

typedef struct {
   anvl_value value;
   union {
      const char *at;        // a statement: where it starts, for the error
      const anvl_view *view; // an inner node of a view's tree (`branch` set, no value): the view it was reached from
   };
   uint64_t own, total;
   uint32_t first, end, cursor; // this vertex's edges: ex_graph.edges[first .. end)
   uint8_t state;               // 0 not scanned, 1 on the stack, 2 total known
   bool derived;                // a statement with a base: its members are vertices, counted once for all who inherit them
   uint32_t branch;             // the inner ref of a vertex that is a node of a view's tree, else 0
} ex_vertex;

typedef struct {
   ex_vertex *v;
   uint32_t n;
   uint32_t *edges; // target vertex of each reference
   usize edge_count, edge_cap;
   uint32_t *table; // open addressing: a statement's concrete value -> its vertex + 1, 0 for a free slot
   usize table_cap;
   anvl_value *scan; // scratch stack of the subtree walk
   usize scan_cap;
   usize work;
   uint32_t *branch; // by inner ref of a view's tree: its vertex + 1, 0 when not made yet
} ex_graph;

static uint64_t ex_add(uint64_t a, uint64_t b) {
   return b > UINT64_MAX - a ? UINT64_MAX : a + b;
}

static void ex_insert(ex_graph *g, uint32_t id) {
   usize at = rc_hash(g->v[id].value, g->table_cap);
   while (g->table[at]) {
      at = (at + 1) & (g->table_cap - 1);
   }
   g->table[at] = id + 1;
}

static uint32_t ex_lookup(const ex_graph *g, const void *value) {
   for (usize at = rc_hash(value, g->table_cap); g->table[at]; at = (at + 1) & (g->table_cap - 1)) {
      if (g->v[g->table[at] - 1].value == value) {
         return g->table[at] - 1;
      }
   }
   return RC_NONE;
}

static bool ex_edge(ex_graph *g, uint32_t t);

// A reference counts as its target: an edge when it resolves, a leaf of 1 when it does not. False means out of memory.
static bool ex_ref(ex_graph *g, ex_vertex *x, anvl_value ref) {
   uint32_t t = ref->varref.resolved ? ex_lookup(g, ref->varref.resolved) : RC_NONE;
   if (t == RC_NONE) {
      x->own++;
      return true;
   }
   return ex_edge(g, t);
}

static bool ex_edge(ex_graph *g, uint32_t t) {
   if (g->edge_count >= UINT32_MAX - 1) {
      return false;
   }
   if (g->edge_count == g->edge_cap) {
      usize cap = g->edge_cap ? g->edge_cap * 2 : 64;
      uint32_t *bigger = realloc(g->edges, cap * sizeof *bigger);
      if (!bigger) {
         return false;
      }
      g->edges = bigger;
      g->edge_cap = cap;
   }
   g->edges[g->edge_count++] = t;
   return true;
}

// The vertex of a member's value of a derived statement, made once however many statements inherit it. The room
// for all of them was reserved up front: each is a member some top-level object declares itself.
static uint32_t ex_field(ex_graph *g, anvl_value value) {
   uint32_t id = ex_lookup(g, value);
   if (id == RC_NONE) {
      g->v[g->n].value = value;
      ex_insert(g, g->n);
      id = g->n++;
   }
   return id;
}

// A member of a derived statement counts as its value.
static bool ex_member(ex_graph *g, ex_vertex *x, anvl_statement f) {
   if (!f || !f->value) {
      return true;
   }
   return f->value->type == ANVL_VALUE_VARREF ? ex_ref(g, x, f->value) : ex_edge(g, ex_field(g, f->value));
}

// The members below `ref` of a view's tree: one member, or a vertex for the inner node, made once however many objects
// share it. Its total is the sum over its members.
static bool ex_below(ex_graph *g, ex_vertex *x, const anvl_view *view, uint32_t ref) {
   anvl_statement f = anvl_view_leaf(view, ref);
   if (f) {
      return ex_member(g, x, f);
   }
   if (!g->branch[ref]) {
      g->v[g->n].view = view;
      g->v[g->n].branch = ref;
      g->branch[ref] = ++g->n;
   }
   return ex_edge(g, g->branch[ref] - 1);
}

// Walks the subtree of vertex u (members and elements at any depth; not through a reference) and fills its own count
// and its edges. A derived statement is itself and an edge to the vertex of each member. False means out of memory.
static bool ex_scan(ex_graph *g, uint32_t u) {
   ex_vertex *x = &g->v[u];
   usize top = 0;
   x->first = (uint32_t)g->edge_count;
   if (x->branch) { // an inner node: its two halves
      uint32_t child[2];
      anvl_view_children(x->view, x->branch, child);
      if (!ex_below(g, x, x->view, child[0]) || !ex_below(g, x, x->view, child[1])) {
         return false;
      }
   } else if (x->derived) {
      x->own = 1;
      const anvl_view *view = anvl_members_view(x->value);
      uint32_t tree = anvl_view_root(view);
      if (tree) {
         if (!ex_below(g, x, view, tree)) {
            return false;
         }
      } else { // a small view: at most 16 members
         anvl_member_cursor fields = anvl_members_cursor(x->value);
         for (anvl_statement f = NULL; anvl_members_next(&fields, &f);) {
            if (!ex_member(g, x, f)) {
               return false;
            }
         }
      }
   } else {
      g->scan[top++] = x->value;
   }
   while (top > 0) {
      anvl_value val = g->scan[--top];
      list items = NULL;
      bool is_object = false;
      g->work++;
      if (val->type == ANVL_VALUE_VARREF) {
         if (!ex_ref(g, x, val)) {
            return false;
         }
         continue;
      }
      x->own++;
      if (val->type == ANVL_VALUE_ARRAY || val->type == ANVL_VALUE_TUPLE) {
         items = anvl_elements(val);
      } else if (val->type == ANVL_VALUE_OBJECT) {
         is_object = true;
      }
      usize count = is_object ? anvl_members_count(val) : items ? List.size(items) : 0;
      if (top + count > g->scan_cap) {
         usize grown = (top + count) * 2;
         anvl_value *bigger = realloc(g->scan, grown * sizeof *bigger);
         if (!bigger) {
            return false;
         }
         g->scan = bigger;
         g->scan_cap = grown;
      }
      for (usize k = 0; k < count; k++) {
         anvl_value child = NULL;
         if (is_object) {
            anvl_statement member = anvl_members_at(val, k);
            child = member ? member->value : NULL;
         } else {
            List.get(items, k, (object *)&child);
         }
         if (child) {
            g->scan[top++] = child;
         }
      }
   }
   x->end = (uint32_t)g->edge_count;
   return true;
}

// The expanded size of vertex root, the vertices below it computed on the way (postorder, an explicit stack).
// False means out of memory. A vertex reached while it is still on the stack would be a cycle: the cycle check
// refuses those first, so it counts as a saturated size here rather than looping.
static bool ex_eval(ex_graph *g, uint32_t root, uint32_t *stack) {
   usize sp = 0;
   stack[sp++] = root;
   while (sp > 0) {
      ex_vertex *x = &g->v[stack[sp - 1]];
      if (x->state == 0) {
         if (!ex_scan(g, stack[sp - 1])) {
            return false;
         }
         x->state = 1;
         x->cursor = x->first;
         g->work += x->end - x->first;
      }
      if (x->cursor < x->end) {
         uint32_t t = g->edges[x->cursor++];
         if (g->v[t].state == 0) {
            stack[sp++] = t;
         }
         continue;
      }
      x->total = x->own;
      for (uint32_t e = x->first; e < x->end; e++) {
         x->total = ex_add(x->total, g->v[g->edges[e]].state == 2 ? g->v[g->edges[e]].total : UINT64_MAX);
      }
      x->state = 2;
      sp--;
   }
   return true;
}

static bool ex_derived(anvl_statement stmt) {
   return anvl_statement_object(stmt) && Source.slice_length(stmt->base) != 0;
}

// ANVL_RES_ERR with ANVL_ERR_RESOLVER_EXPANSION_LIMIT recorded when the document's expanded size is over
// ctx->max_expanded, or with out of memory.
static anvl_result check_expansion_limit(module_context ctx, anvl_err_code *out_err_code) {
   ex_graph g = {0};
   usize capacity = 0, doc_count = List.size(ctx->docs);
   for (usize d = 0; d < doc_count; d++) {
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      capacity += doc && doc->body ? (usize)FArray.capacity(doc->body, sizeof(anvl_statement)) : 0;
   }
   // Room for the vertices of inherited members too: every member a derived statement has is one that a top-level
   // object declares itself, so the own counts bound them (never the resolved counts, which are quadratic).
   usize declared = 0;
   bool any_derived = false;
   for (usize d = 0; d < doc_count; d++) {
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      for (usize i = 0; doc && doc->body && i < (usize)FArray.capacity(doc->body, sizeof(anvl_statement)); i++) {
         anvl_statement stmt = NULL;
         FArray.get(doc->body, (int)i, sizeof(anvl_statement), (object *)&stmt);
         anvl_value obj = stmt ? anvl_statement_object(stmt) : NULL;
         declared += obj ? anvl_member_set_count(anvl_members_own(obj)) : 0;
         any_derived = any_derived || (stmt && ex_derived(stmt));
      }
   }
   usize branches = any_derived ? anvl_views_node_count(ctx->views) : 0; // and for the inner nodes their views share
   capacity += any_derived ? declared + branches : 0;
   for (g.table_cap = 16; g.table_cap < capacity * 2;) {
      g.table_cap *= 2;
   }
   g.v = calloc(capacity ? capacity : 1, sizeof *g.v);
   g.table = calloc(g.table_cap, sizeof *g.table);
   g.scan_cap = 64;
   g.scan = malloc(g.scan_cap * sizeof *g.scan);
   uint32_t *stack = malloc((capacity ? capacity : 1) * sizeof *stack);
   g.branch = branches ? calloc(branches, sizeof *g.branch) : NULL;
   bool ok = g.v && g.table && g.scan && stack && (g.branch || !branches);
   for (usize d = 0; ok && d < doc_count; d++) {
      module_document doc = NULL;
      List.get(ctx->docs, d, (object *)&doc);
      for (usize i = 0; doc && doc->body && i < (usize)FArray.capacity(doc->body, sizeof(anvl_statement)); i++) {
         anvl_statement stmt = NULL;
         FArray.get(doc->body, (int)i, sizeof(anvl_statement), (object *)&stmt);
         if (!stmt || !stmt->value) {
            continue;
         }
         g.v[g.n].value = stmt->value;
         g.v[g.n].at = stmt->name.start;
         g.v[g.n].derived = ex_derived(stmt);
         if (stmt->value->type != ANVL_VALUE_VARREF) { // a reference resolves to a concrete value, never to a reference
            usize at = rc_hash(stmt->value, g.table_cap);
            while (g.table[at]) {
               at = (at + 1) & (g.table_cap - 1);
            }
            g.table[at] = g.n + 1;
         }
         g.n++;
      }
   }
   uint32_t statements = g.n; // the vertices after them are inherited fields, made while counting
   uint64_t running = 0;
   uint32_t over = RC_NONE;
   for (uint32_t i = 0; ok && over == RC_NONE && i < statements; i++) {
      ok = ex_eval(&g, i, stack);
      running = ex_add(running, g.v[i].total);
      over = ok && (running == UINT64_MAX || running > ctx->max_expanded) ? i : RC_NONE; // saturated is over every limit
   }
   anvl_expansion_last_work = g.work + g.n;
   usize line = 0, col = 0;
   const char *file = NULL;
   if (ok && over != RC_NONE) { // at the statement that takes the running total over the limit
      (void)locate_in_sources(ctx, g.v[over].at, &line, &col, &file);
   }
   free(g.v);
   free(g.table);
   free(g.scan);
   free(g.edges);
   free(g.branch);
   free(stack);
   if (!ok || over != RC_NONE) {
      *out_err_code = ok ? ANVL_ERR_RESOLVER_EXPANSION_LIMIT : ANVL_ERR_MEMORY_ALLOC_FAILED;
      anvl_error_set(ctx->errors, *out_err_code, line, col, file, NULL);
      return ANVL_RES_ERR;
   }
   return ANVL_RES_OK;
}

// The result of a phase that failed with `err_code`. A phase records its error; when that record found no memory, the
// load reports that instead of failing with no reason.
static anvl_result resolve_failed(module_context ctx, anvl_err_code err_code, anvl_err_code *out_err_code) {
   if (!anvl_error_is_set(ctx->errors)) {
      err_code = ANVL_ERR_MEMORY_ALLOC_FAILED;
      anvl_error_set(ctx->errors, err_code, 0, 0, NULL, NULL);
   }
   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_ERR;
}

anvl_result mod_resolve_context(module_context ctx, anvl_err_code *out_err_code) {
   anvl_err_code err_code = ANVL_ERR_NONE;
   if (out_err_code) {
      *out_err_code = err_code;
   }
   if (!ctx) {
      err_code = ANVL_ERR_INVALID_ARGUMENT;
      if (out_err_code) {
         *out_err_code = err_code;
      }
      return ANVL_RES_ERR;
   }

   if (ANVL_RES_OK != build_identifiers(ctx, &err_code)) {
      return resolve_failed(ctx, err_code, out_err_code);
   }

   if (ANVL_RES_OK != validate_bases(ctx, &err_code)) {
      return resolve_failed(ctx, err_code, out_err_code);
   }

   if (ANVL_RES_OK != link_all_inheritance(ctx, &err_code)) {
      return resolve_failed(ctx, err_code, out_err_code);
   }

   // A reference that leads back to a container holding it is an error. With no resolved reference there is
   // nothing to follow, so the check is skipped.
   if (resolve_varrefs(ctx) > 0 && ANVL_RES_OK != check_reference_cycles(ctx, &err_code)) {
      return resolve_failed(ctx, err_code, out_err_code);
   }

   // The opt-in expansion budget. After the cycle check: an expansion with a cycle has no size, and 4054 names the cause.
   if (ctx->max_expanded && ANVL_RES_OK != check_expansion_limit(ctx, &err_code)) {
      return resolve_failed(ctx, err_code, out_err_code);
   }

   if (out_err_code) {
      *out_err_code = err_code;
   }
   return ANVL_RES_OK;
}
