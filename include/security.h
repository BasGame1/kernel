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

/* Stack canary (SSP) */
void stack_canary_init(void);

/* FreeBSD-style monotonic securelevel */
int securelevel_get(void);
bool securelevel_raise(int new_level);

/* OpenBSD pledge / Linux seccomp monotonic privilege drop */
#define PLEDGE_STDIO  (1U << 0)
#define PLEDGE_IPC    (1U << 1)
#define PLEDGE_FS     (1U << 2)
#define PLEDGE_NET    (1U << 3)
#define PLEDGE_HW     (1U << 4)
#define PLEDGE_UPDATE (1U << 5)
#define PLEDGE_ALL    0x3FU

bool pledge_restrict(uint32_t *current_mask, uint32_t new_mask);
bool pledge_allows(uint32_t current_mask, uint32_t required);

/* Kernel security audit ring buffer */
#define AUDIT_RING_SIZE 32
#define AUDIT_KCALL_DENIED   1
#define AUDIT_PKCALL_DENIED  2
#define AUDIT_IPC_DENIED     3
#define AUDIT_BOOT_DENIED    4
#define AUDIT_FUNC_DENIED    5
#define AUDIT_SECURELEVEL    6
#define AUDIT_CANARY_FAIL    7

struct sec_audit_entry {
   uint32_t event;
   uint32_t gid;
   uint64_t arg;
   uint64_t timestamp;
};

void sec_audit_record(uint32_t event, uint32_t gid, uint64_t arg);
size_t sec_audit_read(struct sec_audit_entry *out, size_t max_out);

#endif
