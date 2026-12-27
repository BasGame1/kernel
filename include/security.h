#ifndef __SECURITY_H
#define __SECURITY_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define NOTFOUND_MAGIC 0x404404404ULL
#define MAX_PRIV_FUNCS 32

struct func_hash_token {
   uint64_t random_id;
   uint64_t hash;
};

/* KASLR */
void kaslr_init(void);
uintptr_t kaslr_get_slide(void);
uintptr_t kaslr_randomize_addr(uintptr_t addr);

/* Non-public function rolling-salt hashing */
void func_hash_init(void);
void func_hash_rotate(void);
bool func_hash_register(const char *name, uintptr_t addr, uint32_t allowed_gid_mask);
uint64_t func_hash_resolve(uint32_t caller_gid, const char *name);
uintptr_t func_hash_consume(uint32_t caller_gid, uint64_t hash);
size_t func_hash_get_hashes(uint32_t caller_gid, struct func_hash_token *out, size_t max_out);

#endif
