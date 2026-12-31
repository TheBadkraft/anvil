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

typedef struct {
   const anvl_value_t *object;
   usize next, count;
} anvl_member_cursor;

static inline usize anvl_members_count(const anvl_value_t *object) {
   (void)object;
   return 0;
}

static inline anvl_statement anvl_members_at(const anvl_value_t *object, usize index) {
   (void)object;
   (void)index;
   return NULL;
}

static inline anvl_statement anvl_members_find(const anvl_value_t *object, const char *name, usize len) {
   (void)object;
   (void)name;
   (void)len;
   return NULL;
}

static inline anvl_member_cursor anvl_members_cursor(const anvl_value_t *object) {
   return (anvl_member_cursor){object, 0, 0};
}

static inline bool anvl_members_next(anvl_member_cursor *cursor, anvl_statement *out) {
   (void)cursor;
   (void)out;
   return false;
}

static inline anvl_value anvl_statement_object(const anvl_statement_t *stmt) {
   (void)stmt;
   return NULL;
}
