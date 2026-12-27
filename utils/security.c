#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "../include/security.h"
#include "../include/memory.h"

extern int strcmp(const char *s1, const char *s2);

#if defined(__USE_KASLR__) || defined(__USE_FUNC_HASH__)
static uint64_t sec_entropy_u64(void) {
   uint64_t v = 0;
#if defined(__RISCV__) || defined(__riscv)
#if defined(__64BIT__) || defined(__riscv64)
   asm volatile("rdtime %0" : "=r"(v));
#else
   uint32_t hi, lo, hi2;
   do {
      asm volatile("rdtimeh %0" : "=r"(hi));
      asm volatile("rdtime %0" : "=r"(lo));
      asm volatile("rdtimeh %0" : "=r"(hi2));
   } while (hi != hi2);
   v = ((uint64_t)hi << 32) | lo;
#endif
#elif defined(__x86_64__) || defined(__i386__) || defined(__X86__)
   uint32_t lo = 0, hi = 0;
   asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
   v = ((uint64_t)hi << 32) | lo;
#elif defined(__aarch64__)
   asm volatile("mrs %0, cntvct_el0" : "=r"(v));
#elif defined(__ARM__) || defined(__arm__)
   uint32_t c = 0;
   asm volatile("mrc p15, 0, %0, c9, c13, 0" : "=r"(c));
   v = (uint64_t)c;
#endif
   return v;
}// sec_entropy_u64

static uint64_t sec_splitmix64(uint64_t *state) {
   uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
   z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
   z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
   return z ^ (z >> 31);
}// sec_splitmix64
#endif

/* --- KASLR --- */

static uintptr_t kaslr_slide = 0;

void kaslr_init(void) {
#ifdef __USE_KASLR__
   uint64_t seed = sec_entropy_u64() ^ 0xA1B2C3D4E5F60718ULL;
   uint64_t r = sec_splitmix64(&seed);
   /* Page-aligned slide within 1 MiB window (256 pages) */
   uintptr_t pages = (uintptr_t)(r & 0xFFU);
   kaslr_slide = pages * (uintptr_t)PAGE;
#else
   kaslr_slide = 0;
#endif
}// kaslr_init

uintptr_t kaslr_get_slide(void) {
   return kaslr_slide;
}// kaslr_get_slide

uintptr_t kaslr_randomize_addr(uintptr_t addr) {
#ifdef __USE_KASLR__
   if (addr == 0 || addr > UINTPTR_MAX - kaslr_slide) {
      return addr;
   }// if
   return addr + kaslr_slide;
#else
   return addr;
#endif
}// kaslr_randomize_addr

/* --- Rolling-salt non-public function hashing --- */

#ifdef __USE_FUNC_HASH__
struct priv_func_entry {
   const char *name;
   uintptr_t addr;
   uint32_t allowed_gid_mask;
   uint64_t hash;
   uint64_t random_id;
   bool used;
   bool consumed;
};

static struct priv_func_entry priv_funcs[MAX_PRIV_FUNCS];
static uint64_t hash_rng_state = 0x5EEDCAFE12345678ULL;
static uint64_t boot_salt = 0;

static uint64_t hash_name_salted(const char *name, uint64_t salt, uint64_t nonce) {
   uint64_t h = 14695981039346656037ULL ^ salt;
   for (size_t i = 0; name && name[i] != '\0'; i++) {
      h = (h ^ (uint8_t)name[i]) * 1099511628211ULL;
   }// for
   h = (h ^ nonce) * 1099511628211ULL;
   h ^= (h >> 30);
   if (h == 0 || h == NOTFOUND_MAGIC) {
      h ^= 0x5A5A5A5A5A5A5A5AULL;
   }// if
   return h;
}// hash_name_salted

static bool gid_allowed(uint32_t gid, uint32_t mask) {
   if (gid >= 32) {
      return false;
   }// if
   return (mask & (1U << gid)) != 0;
}// gid_allowed

static void rotate_entry(struct priv_func_entry *e) {
   if (!e || !e->used) {
      return;
   }// if
   uint64_t nonce = sec_splitmix64(&hash_rng_state) ^ sec_entropy_u64();
   e->hash = hash_name_salted(e->name, boot_salt, nonce);
   e->random_id = sec_splitmix64(&hash_rng_state);
   e->consumed = false;
}// rotate_entry
#endif

void func_hash_init(void) {
#ifdef __USE_FUNC_HASH__
   hash_rng_state ^= sec_entropy_u64();
   boot_salt = sec_splitmix64(&hash_rng_state);
   for (size_t i = 0; i < MAX_PRIV_FUNCS; i++) {
      if (priv_funcs[i].used) {
         rotate_entry(&priv_funcs[i]);
      }// if
   }// for
#endif
}// func_hash_init

void func_hash_rotate(void) {
#ifdef __USE_FUNC_HASH__
   hash_rng_state ^= sec_entropy_u64();
   boot_salt = sec_splitmix64(&hash_rng_state);
   for (size_t i = 0; i < MAX_PRIV_FUNCS; i++) {
      if (priv_funcs[i].used) {
         rotate_entry(&priv_funcs[i]);
      }// if
   }// for
#endif
}// func_hash_rotate

bool func_hash_register(const char *name, uintptr_t addr, uint32_t allowed_gid_mask) {
#ifdef __USE_FUNC_HASH__
   if (!name || addr == 0) {
      return false;
   }// if
   for (size_t i = 0; i < MAX_PRIV_FUNCS; i++) {
      if (!priv_funcs[i].used) {
         priv_funcs[i].name = name;
         priv_funcs[i].addr = addr;
         priv_funcs[i].allowed_gid_mask = allowed_gid_mask;
         priv_funcs[i].used = true;
         rotate_entry(&priv_funcs[i]);
         return true;
      }// if
   }// for
   return false;
#else
   (void)name;
   (void)addr;
   (void)allowed_gid_mask;
   return false;
#endif
}// func_hash_register

uint64_t func_hash_resolve(uint32_t caller_gid, const char *name) {
#ifdef __USE_FUNC_HASH__
   if (!name) {
      return NOTFOUND_MAGIC;
   }// if
   for (size_t i = 0; i < MAX_PRIV_FUNCS; i++) {
      struct priv_func_entry *e = &priv_funcs[i];
      if (!e->used) {
         continue;
      }// if
      if (strcmp(e->name, name) == 0) {
         if (!gid_allowed(caller_gid, e->allowed_gid_mask)) {
            return NOTFOUND_MAGIC;
         }// if
         rotate_entry(e);
         return e->hash;
      }// if
   }// for
   return NOTFOUND_MAGIC;
#else
   (void)caller_gid;
   (void)name;
   return NOTFOUND_MAGIC;
#endif
}// func_hash_resolve

uintptr_t func_hash_consume(uint32_t caller_gid, uint64_t hash) {
#ifdef __USE_FUNC_HASH__
   if (hash == 0 || hash == NOTFOUND_MAGIC) {
      return 0;
   }// if
   for (size_t i = 0; i < MAX_PRIV_FUNCS; i++) {
      struct priv_func_entry *e = &priv_funcs[i];
      if (!e->used || e->consumed) {
         continue;
      }// if
      uint64_t diff = e->hash ^ hash;
      if (diff == 0) {
         if (!gid_allowed(caller_gid, e->allowed_gid_mask)) {
            return 0;
         }// if
         uintptr_t target = e->addr;
         /* Immediately wipe & rotate so hash cannot be replayed */
         e->hash = 0;
         e->random_id = 0;
         e->consumed = true;
         rotate_entry(e);
         return target;
      }// if
   }// for
   return 0;
#else
   (void)caller_gid;
   (void)hash;
   return 0;
#endif
}// func_hash_consume

size_t func_hash_get_hashes(uint32_t caller_gid, struct func_hash_token *out, size_t max_out) {
#ifdef __USE_FUNC_HASH__
   if (!out || max_out == 0) {
      return 0;
   }// if
   size_t written = 0;
   for (size_t i = 0; i < MAX_PRIV_FUNCS && written < max_out; i++) {
      struct priv_func_entry *e = &priv_funcs[i];
      if (!e->used || e->consumed) {
         continue;
      }// if
      if (gid_allowed(caller_gid, e->allowed_gid_mask)) {
         out[written].random_id = e->random_id;
         out[written].hash = e->hash;
         written++;
      }// if
   }// for
   return written;
#else
   (void)caller_gid;
   (void)out;
   (void)max_out;
   return 0;
#endif
}// func_hash_get_hashes
