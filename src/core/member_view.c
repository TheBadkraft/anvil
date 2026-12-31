/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * member_view.c - Views of inherited members                             *
 * (BR-2612-anvl-resolve-001 phase 2). See internal/member_view.h.        *
 * ********************************************************************** */

#include "internal/member_view.h"

anvl_views anvl_views_new(void) { return NULL; }

void anvl_views_dispose(anvl_views views) { (void)views; }

uint32_t anvl_views_add(anvl_views views, const anvl_value_t *obj, uint32_t base) {
   (void)views, (void)obj, (void)base;
   return ANVL_VIEW_NONE;
}

bool anvl_views_seal(anvl_views views) {
   (void)views;
   return false;
}

const anvl_view *anvl_views_get(anvl_views views, uint32_t id) {
   (void)views, (void)id;
   return NULL;
}

usize anvl_views_bytes(anvl_views views) {
   (void)views;
   return 0;
}

usize anvl_view_count(const anvl_view *view) {
   (void)view;
   return 0;
}

anvl_statement anvl_view_at(const anvl_view *view, usize index) {
   (void)view, (void)index;
   return NULL;
}

anvl_statement anvl_view_find(const anvl_view *view, const char *name, usize len) {
   (void)view, (void)name, (void)len;
   return NULL;
}

anvl_view_cursor anvl_view_walk(const anvl_view *view) { return (anvl_view_cursor){.view = view}; }

bool anvl_view_next(anvl_view_cursor *cursor, anvl_statement *out) {
   (void)cursor, (void)out;
   return false;
}
