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
 * internal/numeric_bound.h - exact numeric constraint reading/comparison *
 * ---------------------------------------------------------------------- *
 * Shared by anvil_types.c (which defines these) and schema.c. Not public  *
 * API: schema.c reaches a type's fractional bounds here until the public  *
 * *_numeric getters land (FR-2610-anvl-types-005).                        *
 * ********************************************************************** */

#pragma once

#include "anvil_flat.h"
#include "anvil_type_registry.h"
#include "anvil_types.h"
#include <sigma/list.h>
#include <stdbool.h>

/// Reads a constraint declaration (`min`/`max`) exactly. False when val isn't a NUMERIC or
/// overflows - the caller treats that as "constraint not declared", never as 0.
bool anvil_numeric_read_bound(anvil_value val, anvil_numeric_t *out);

/// Reads an integral, non-overflowing, non-negative `size` declaration; false otherwise.
bool anvil_numeric_read_size(anvil_value val, long long *out);

/// Exact three-way comparison of data against bound: <0, 0, >0. int64 pairs compare as int64,
/// mixed pairs without rounding, and an overflowed data value compares by its sign alone
/// (its magnitude exceeds every finite bound).
int anvil_numeric_compare(anvil_value data, anvil_numeric_t bound);

/// Exact three-way comparison of two non-overflowed numbers (used to detect min > max).
int anvil_numeric_compare_bounds(anvil_numeric_t a, anvil_numeric_t b);


/// The source text of an Object type's `fields := { ... }` (the OBJECT value's span, copied at
/// load so it outlives the document), or NULL if the type declares none. schema.c re-parses it
/// with anvil_parse_value_fragment to build the nested rules a field referencing the type
/// inherits - the registry stays ignorant of the rule vocabulary.
const char *anvil_type_def_fields_text(anvil_type_def def);
/// Its exact byte length: the text may contain NUL bytes (a string inside a nested rule can).
size_t anvil_type_def_fields_length(anvil_type_def def);

/// An Array or Tuple type's `items := { ... }` rule, as source text (copied at load, like `fields`),
/// or NULL if the type declares none. schema.c re-parses it for a field that inherits it
/// (BR-2612-anvl-schema-003). Its exact byte length is anvil_type_def_items_length.
const char *anvil_type_def_items_text(anvil_type_def def);
size_t anvil_type_def_items_length(anvil_type_def def);
/// The type's well-formed `min_items` / `max_items`; false when it declares none (or NULL).
/// Whether the type declares any of items, min_items or max_items: one cheap test, so a rule of a
/// native type (which declares none) skips the three lookups.
bool anvil_type_def_has_item_rules(anvil_type_def def);
bool anvil_type_def_get_min_items(anvil_type_def def, long long *out);
bool anvil_type_def_get_max_items(anvil_type_def def, long long *out);

/// The labels of a `values` array in one allocation (*block): NULL if val is not an array.
/// Dispose the list and the block; never a label. Labels are length-carried and may hold NULs.
list anvil_values_read(anvil_value val, void **block);
/// A copy of a type's first `count` value labels, one allocation as above (NULL for none).
list anvil_values_copy(anvil_type_def def, size_t count, void **block);

/// A Numeric type's `values` as exact numbers, one per label, or NULL (any other kind, or no
/// values). BR-2612-anvl-schema-004: members are compared by value, not by text.
const anvil_numeric_t *anvil_type_def_values_numeric(anvil_type_def def);

/// Reads the `values` array `val` as `expected` exact numbers in one allocation (*out; the caller
/// disposes it). False with *out NULL when the count differs or a member is not a number, which
/// sets *not_numeric. Only for a Numeric rule or type: other kinds never call it.
bool anvil_numeric_read_list(anvil_value val, size_t expected, anvil_numeric_t **out, bool *not_numeric);

/// An enum label, length-carried (it may contain NUL bytes), or NULL. See internal/text_alloc.h.
const struct anvil_label *anvil_type_def_value_label(anvil_type_def def, size_t index);

/// Whether a type definition declares `nullable := true`, and whether it declared the key at all
/// (a field inherits it only when it didn't declare its own).
bool anvil_type_def_nullable(anvil_type_def def, bool *out_declared);

/// Whether a type definition declares `integer := true`, and whether it declared the key at all
/// (a field inherits it only when it didn't declare its own).
bool anvil_type_def_integer(anvil_type_def def, bool *out_declared);

/// The `integer := true` rule: a number satisfies it when its exact decimal value (read from the literal's text,
/// BR-2610-anvl-schema-006) is whole, so `2`, `2.0` and `1e+3` pass and `2.5` and `1e-999` fail. A digits-only literal past int64 (`99999999999999999999`)
/// is whole and passes; a decimal or exponent literal beyond double range (`1e400`) has no finite
/// value, is not an integer, and fails (BR-2610-anvl-schema-004). (For a finite literal
/// anvil_numeric_t.is_integral follows the spelling and is not used.)
bool anvil_numeric_is_whole(anvil_value data);

/// Whole-ness of a plain decimal literal from its text (exact decimal value, bounded scan, no allocation); false
/// when the literal is not a plain decimal. Used by anvil_numeric_is_whole (BR-2610-anvl-schema-006).
bool anvil_internal_numeric_text_is_whole(anvil_value val, bool *whole);

/// A Blob type's declared `tag := ...` (copied at load), or NULL if it declares none.
const char *anvil_type_def_tag(anvil_type_def def);

/// A type's declared (known) `format`, or NULL.
const char *anvil_type_def_format(anvil_type_def def);
