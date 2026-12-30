/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * keyed_hash.c - SipHash and the per-process key (BR-2612-anvl-core-001) *
 * ********************************************************************** */
#include "internal/keyed_hash.h"

uint64_t anvl_siphash(const uint8_t key[16], const void *data, size_t len, int c_rounds, int d_rounds) {
   (void)key, (void)data, (void)len, (void)c_rounds, (void)d_rounds;
   return 0;
}

uint64_t anvl_keyed_hash(const void *data, size_t len) {
   (void)data, (void)len;
   return 0;
}
