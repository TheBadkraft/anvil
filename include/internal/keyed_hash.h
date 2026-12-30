/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * keyed_hash.h - Internal: keyed hashing against hash flooding           *
 * (BR-2612-anvl-core-001).                                               *
 * ********************************************************************** */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* A table hashed with an unkeyed hash keeps every entry within this many slots of its home. An insert that would
 * need more switches the whole table to anvl_keyed_hash; so a lookup in an unkeyed table can stop after it. */
#define ANVL_PROBE_LIMIT 64

/** SipHash-c-d of `len` bytes under a 16-byte key (64-bit result). */
uint64_t anvl_siphash(const uint8_t key[16], const void *data, size_t len, int c_rounds, int d_rounds);

/** SipHash-1-3 under a random key drawn from the OS once per process. Thread-safe. */
uint64_t anvl_keyed_hash(const void *data, size_t len);

struct sc_map_s;
/** For the tests: non-zero once the map has switched to the keyed hash. */
int anvl_map_is_keyed(const struct sc_map_s *m);
