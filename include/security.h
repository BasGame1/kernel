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

/* Partition security level */
#define PART_LEVEL_SECURE     1
#define PART_LEVEL_NORMAL     2
#define PART_LEVEL_PERMISSIVE 3
int get_partition_level(void);

/* Bootloop protection */
#ifndef __MAX_BOOTLOOPS__
#define __MAX_BOOTLOOPS__ 5
#endif
bool bootloop_check_and_increment(void);
void bootloop_reset(void);

/* Structured logging & secure_log_reader */
#define LOG_LEVEL_ERROR   0
#define LOG_LEVEL_INFO    1
#define LOG_LEVEL_WARNING 2
#define LOG_LEVEL_SUCCESS 3
#define LOG_LEVEL_DEBUG   4
#define LOG_LEVEL_OTHER   5

void structured_log(int level, uint32_t pid, const char *func, const char *msg, bool is_kernel);
void warning(const char *msg);
void log_other(const char *msg);
size_t secure_log_reader(uint32_t caller_pid, uint32_t target_pid, bool include_kernel, char *out, size_t max_out);

/* root.dirs parser for custom fs paths */
size_t parse_root_dirs(const char *content, char keys[][32], char vals[][64], size_t max_entries);

/* CHERI-style capability bounds & permissions (RISC-V / software fallback) */
#define CHERI_PERM_R (1U << 0)
#define CHERI_PERM_W (1U << 1)
#define CHERI_PERM_X (1U << 2)

struct cheri_cap {
   uintptr_t base;
   size_t len;
   size_t offset;
   uint32_t perms;
   bool sealed;
};

struct cheri_cap cheri_cap_make(uintptr_t base, size_t len, uint32_t perms);
bool cheri_cap_derive(const struct cheri_cap *parent, size_t offset, size_t len, uint32_t perms, struct cheri_cap *out);
bool cheri_cap_check(const struct cheri_cap *cap, size_t offset, size_t len, uint32_t req_perms);
void cheri_cap_seal(struct cheri_cap *cap);

/* External trust engine (e.g. ARM TrustZone / TPM) */
struct ext_trust_ops {
   const char *name;
   int (*init)(void);
   int (*get_random)(uint64_t *out);
   int (*verify_sig)(const uint8_t *data, size_t len, const uint8_t *sig, size_t sig_len);
};

bool ext_trust_register(const struct ext_trust_ops *ops);
bool ext_trust_is_active(void);
int ext_trust_get_random(uint64_t *out);
int ext_trust_verify_sig(const uint8_t *data, size_t len, const uint8_t *sig, size_t sig_len);

#endif
