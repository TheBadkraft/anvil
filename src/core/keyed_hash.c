/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 * SPDX-License-Identifier: Apache-2.0                                    *
 * ---------------------------------------------------------------------- *
 * keyed_hash.c - SipHash and the per-process key (BR-2612-anvl-core-001) *
 * ********************************************************************** */
#include "internal/keyed_hash.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/random.h>
#endif

static inline uint64_t rotl(uint64_t x, int b) { return (x << b) | (x >> (64 - b)); }

// Bytes are read little-endian on every target, so a given key hashes a name the same way everywhere.
static inline uint64_t load_le(const unsigned char *p, size_t n) {
   uint64_t w = 0;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
   if (n == 8) {
      memcpy(&w, p, 8);
      return w;
   }
#endif
   for (size_t i = 0; i < n; i++) {
      w |= (uint64_t)p[i] << (8 * i);
   }
   return w;
}

#define SIP_ROUND                                                                                                     \
   do {                                                                                                               \
      v0 += v1;                                                                                                       \
      v1 = rotl(v1, 13) ^ v0;                                                                                         \
      v0 = rotl(v0, 32);                                                                                              \
      v2 += v3;                                                                                                       \
      v3 = rotl(v3, 16) ^ v2;                                                                                         \
      v0 += v3;                                                                                                       \
      v3 = rotl(v3, 21) ^ v0;                                                                                         \
      v2 += v1;                                                                                                       \
      v1 = rotl(v1, 17) ^ v2;                                                                                         \
      v2 = rotl(v2, 32);                                                                                              \
   } while (0)

static inline uint64_t siphash(uint64_t k0, uint64_t k1, const void *data, size_t len, int c_rounds, int d_rounds) {
   uint64_t v0 = UINT64_C(0x736f6d6570736575) ^ k0, v1 = UINT64_C(0x646f72616e646f6d) ^ k1;
   uint64_t v2 = UINT64_C(0x6c7967656e657261) ^ k0, v3 = UINT64_C(0x7465646279746573) ^ k1;
   const unsigned char *p = data;
   size_t left = len;
   for (;;) {
      bool last = left < 8;
      uint64_t block = load_le(p, last ? left : 8);
      if (last) {
         block |= (uint64_t)len << 56;
      }
      v3 ^= block;
      for (int i = 0; i < c_rounds; i++) {
         SIP_ROUND;
      }
      v0 ^= block;
      if (last) {
         break;
      }
      p += 8;
      left -= 8;
   }
   v2 ^= 0xff;
   for (int i = 0; i < d_rounds; i++) {
      SIP_ROUND;
   }
   return v0 ^ v1 ^ v2 ^ v3;
}

uint64_t anvl_siphash(const uint8_t key[16], const void *data, size_t len, int c_rounds, int d_rounds) {
   return siphash(load_le(key, 8), load_le(key + 8, 8), data, len, c_rounds, d_rounds);
}

/* ---------------------------------------------------------------------- *
 * The process key
 * ---------------------------------------------------------------------- */
static pthread_once_t key_once = PTHREAD_ONCE_INIT;
static uint64_t key0, key1;

static bool from_urandom(unsigned char *out, size_t n) {
   FILE *f = fopen("/dev/urandom", "rb");
   if (!f) {
      return false;
   }
   setvbuf(f, NULL, _IONBF, 0); // read n bytes, not a buffer full
   bool ok = fread(out, 1, n, f) == n;
   fclose(f);
   return ok;
}

static void draw_key(void) {
   unsigned char key[16];
   bool drawn = false;
#ifdef __linux__
   drawn = getrandom(key, sizeof key, GRND_NONBLOCK) == (ssize_t)sizeof key;
#endif
   if (!drawn) {
      drawn = from_urandom(key, sizeof key);
   }
   if (!drawn) { // no entropy source at all (a bare sandbox): still differ between processes
      struct timespec now = {0};
      (void)timespec_get(&now, TIME_UTC);
      uint64_t a = (uint64_t)now.tv_sec ^ ((uint64_t)now.tv_nsec << 32) ^ (uint64_t)(uintptr_t)&key_once;
      uint64_t b = (uint64_t)getpid() ^ (uint64_t)(uintptr_t)key ^ ((uint64_t)clock() << 32);
      memcpy(key, &a, 8);
      memcpy(key + 8, &b, 8);
   }
   key0 = load_le(key, 8);
   key1 = load_le(key + 8, 8);
}

uint64_t anvl_keyed_hash(const void *data, size_t len) {
   (void)pthread_once(&key_once, draw_key);
   return siphash(key0, key1, data, len, 1, 3);
}
