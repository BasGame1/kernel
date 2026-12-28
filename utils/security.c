#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "../include/security.h"
#include "../include/memory.h"

extern int strcmp(const char *s1, const char *s2);

#if defined(__USE_KASLR__) || defined(__USE_FUNC_HASH__) || defined(__USE_SSP__) || defined(__USE_AUDIT__)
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

/* --- Stack Smashing Protector (SSP / canary) --- */

#ifdef __USE_SSP__
extern void fataln(char *reason);
uintptr_t __stack_chk_guard = 0x000AFF0D;

void stack_canary_init(void) {
   uint64_t seed = sec_entropy_u64() ^ 0xD1B54A32D192ED03ULL;
   uint64_t val = sec_splitmix64(&seed);
   /* Keep lowest byte zero to block string-based leaks */
   val &= ~0xFFULL;
   if (val == 0) {
      val = 0x595E9FBD94FDA500ULL;
   }// if
   __stack_chk_guard = (uintptr_t)val;
}// stack_canary_init

void __stack_chk_fail(void) {
   sec_audit_record(AUDIT_CANARY_FAIL, 0, 0);
   fataln("stack smashing detected");
   __builtin_unreachable();
}// __stack_chk_fail
#else
void stack_canary_init(void) {
}// stack_canary_init
#endif

/* --- FreeBSD-style monotonic securelevel --- */

static int kernel_securelevel = 0;

int securelevel_get(void) {
   return kernel_securelevel;
}// securelevel_get

bool securelevel_raise(int new_level) {
   if (new_level < kernel_securelevel || new_level > 3) {
      return false;
   }// if
   kernel_securelevel = new_level;
   sec_audit_record(AUDIT_SECURELEVEL, 0, (uint64_t)new_level);
   return true;
}// securelevel_raise

/* --- OpenBSD pledge / Linux seccomp monotonic privilege drop --- */

bool pledge_restrict(uint32_t *current_mask, uint32_t new_mask) {
   if (!current_mask) {
      return false;
   }// if
   /* Strictly monotonic: may only clear bits, never add new rights */
   *current_mask &= (new_mask & PLEDGE_ALL);
   return true;
}// pledge_restrict

bool pledge_allows(uint32_t current_mask, uint32_t required) {
   return (current_mask & required) == required;
}// pledge_allows

/* --- Kernel security audit ring buffer --- */

#ifdef __USE_AUDIT__
static struct sec_audit_entry audit_ring[AUDIT_RING_SIZE];
static size_t audit_head = 0;
static size_t audit_count = 0;
#endif

void sec_audit_record(uint32_t event, uint32_t gid, uint64_t arg) {
#ifdef __USE_AUDIT__
   struct sec_audit_entry *e = &audit_ring[audit_head];
   e->event = event;
   e->gid = gid;
   e->arg = arg;
   e->timestamp = sec_entropy_u64();
   audit_head = (audit_head + 1) % AUDIT_RING_SIZE;
   if (audit_count < AUDIT_RING_SIZE) {
      audit_count++;
   }// if
#else
   (void)event;
   (void)gid;
   (void)arg;
#endif
}// sec_audit_record

size_t sec_audit_read(struct sec_audit_entry *out, size_t max_out) {
#ifdef __USE_AUDIT__
   if (!out || max_out == 0 || audit_count == 0) {
      return 0;
   }// if
   size_t to_copy = (audit_count < max_out) ? audit_count : max_out;
   size_t start = (audit_head + AUDIT_RING_SIZE - audit_count) % AUDIT_RING_SIZE;
   for (size_t i = 0; i < to_copy; i++) {
      out[i] = audit_ring[(start + i) % AUDIT_RING_SIZE];
   }// for
   return to_copy;
#else
   (void)out;
   (void)max_out;
   return 0;
#endif
}// sec_audit_read

/* --- Partition security level --- */

int get_partition_level(void) {
#if defined(__PARTITION_PERMISSIVE__)
   return PART_LEVEL_PERMISSIVE;
#elif defined(__PARTITION_NORMAL__)
   return PART_LEVEL_NORMAL;
#else
   return PART_LEVEL_SECURE;
#endif
}// get_partition_level

/* --- Bootloop protection --- */

static int bootloop_count = 0;

bool bootloop_check_and_increment(void) {
   bootloop_count++;
   if (bootloop_count >= __MAX_BOOTLOOPS__) {
      sec_audit_record(AUDIT_SECURELEVEL, 0, (uint64_t)bootloop_count);
      return false;
   }// if
   return true;
}// bootloop_check_and_increment

void bootloop_reset(void) {
   bootloop_count = 0;
}// bootloop_reset

/* --- Structured logging & secure_log_reader --- */

#define SEC_LOG_MAX_ENTRIES 32
#define SEC_LOG_MSG_LEN 96

struct sec_log_entry {
   uint64_t time;
   uint32_t pid;
   int level;
   bool is_kernel;
   char func[24];
   char msg[SEC_LOG_MSG_LEN];
};

static struct sec_log_entry sec_logs[SEC_LOG_MAX_ENTRIES];
static size_t sec_log_head = 0;
static size_t sec_log_count = 0;

static void copy_str_bounded(char *dst, const char *src, size_t max_len) {
   size_t i = 0;
   if (src) {
      while (src[i] != '\0' && i + 1 < max_len) {
         dst[i] = src[i];
         i++;
      }// while
   }// if
   dst[i] = '\0';
}// copy_str_bounded

void structured_log(int level, uint32_t pid, const char *func, const char *msg, bool is_kernel) {
   struct sec_log_entry *e = &sec_logs[sec_log_head];
#if defined(__USE_KASLR__) || defined(__USE_FUNC_HASH__) || defined(__USE_SSP__) || defined(__USE_AUDIT__)
   e->time = sec_entropy_u64();
#else
   e->time = 0;
#endif
   e->pid = pid;
   e->level = level;
   e->is_kernel = is_kernel;
   copy_str_bounded(e->func, func ? func : "unknown", sizeof(e->func));
   copy_str_bounded(e->msg, msg ? msg : "", sizeof(e->msg));
   sec_log_head = (sec_log_head + 1) % SEC_LOG_MAX_ENTRIES;
   if (sec_log_count < SEC_LOG_MAX_ENTRIES) {
      sec_log_count++;
   }// if
}// structured_log

void warning(const char *msg) {
   structured_log(LOG_LEVEL_WARNING, 0, __func__, msg, true);
}// warning

void log_other(const char *msg) {
   structured_log(LOG_LEVEL_OTHER, 0, __func__, msg, true);
}// log_other

static const char *log_level_str(int level) {
   switch (level) {
      case LOG_LEVEL_ERROR:   return "ERROR";
      case LOG_LEVEL_INFO:    return "INFO";
      case LOG_LEVEL_WARNING: return "WARNING";
      case LOG_LEVEL_SUCCESS: return "SUCCESS";
      case LOG_LEVEL_DEBUG:   return "DEBUG";
      default:                return "OTHER";
   }// switch
}// log_level_str

size_t secure_log_reader(uint32_t caller_pid, uint32_t target_pid, bool include_kernel, char *out, size_t max_out) {
#ifdef __DISABLE_LOG_READER__
   (void)caller_pid;
   (void)target_pid;
   (void)include_kernel;
   (void)out;
   (void)max_out;
   return 0;
#else
   if (!out || max_out == 0) {
      return 0;
   }// if
   size_t pos = 0;
   size_t start = (sec_log_head + SEC_LOG_MAX_ENTRIES - sec_log_count) % SEC_LOG_MAX_ENTRIES;
   bool can_read_all = (caller_pid == 0 || caller_pid == 1000);
   for (size_t i = 0; i < sec_log_count && pos + 1 < max_out; i++) {
      const struct sec_log_entry *e = &sec_logs[(start + i) % SEC_LOG_MAX_ENTRIES];
      if (!can_read_all && e->pid != caller_pid) {
         continue;
      }// if
      if (target_pid != 0 && e->pid != target_pid) {
         continue;
      }// if
      if (!include_kernel && e->is_kernel) {
         continue;
      }// if
      const char *lvl = log_level_str(e->level);
      const char *parts[7] = { "[", lvl, "]-[", e->func, "] ", e->msg, "\n" };
      for (int p = 0; p < 7 && pos + 1 < max_out; p++) {
         for (size_t k = 0; parts[p][k] != '\0' && pos + 1 < max_out; k++) {
            out[pos++] = parts[p][k];
         }// for
      }// for
   }// for
   out[pos] = '\0';
   return pos;
#endif
}// secure_log_reader

/* --- root.dirs parser (#, //, and block comments) --- */

size_t parse_root_dirs(const char *content, char keys[][32], char vals[][64], size_t max_entries) {
   if (!content || !keys || !vals || max_entries == 0) {
      return 0;
   }// if
   size_t count = 0;
   size_t i = 0;
   bool in_block = false;
   while (content[i] != '\0' && count < max_entries) {
      if (in_block) {
         if (content[i] == '*' && content[i + 1] == '/') {
            in_block = false;
            i += 2;
         } else {
            i++;
         }// if
         continue;
      }// if
      if (content[i] == ' ' || content[i] == '\t' || content[i] == '\r' || content[i] == '\n') {
         i++;
         continue;
      }// if
      if (content[i] == '/' && content[i + 1] == '*') {
         in_block = true;
         i += 2;
         continue;
      }// if
      if (content[i] == '#' || (content[i] == '/' && content[i + 1] == '/')) {
         while (content[i] != '\0' && content[i] != '\n') {
            i++;
         }// while
         continue;
      }// if
      /* Parse key=value */
      size_t klen = 0;
      while (content[i] != '\0' && content[i] != '=' && content[i] != '\n' && klen + 1 < 32) {
         keys[count][klen++] = content[i++];
      }// while
      keys[count][klen] = '\0';
      if (content[i] != '=') {
         while (content[i] != '\0' && content[i] != '\n') {
            i++;
         }// while
         continue;
      }// if
      i++;
      size_t vlen = 0;
      while (content[i] != '\0' && content[i] != '\n' && content[i] != '\r' && vlen + 1 < 64) {
         vals[count][vlen++] = content[i++];
      }// while
      vals[count][vlen] = '\0';
      if (klen > 0 && vlen > 0 && vals[count][0] == '/') {
         count++;
      }// if
   }// while
   return count;
}// parse_root_dirs

/* --- CHERI-style capability bounds & permissions --- */

struct cheri_cap cheri_cap_make(uintptr_t base, size_t len, uint32_t perms) {
   struct cheri_cap c;
   if (base > UINTPTR_MAX - len) {
      c.base = 0;
      c.len = 0;
      c.offset = 0;
      c.perms = 0;
      c.sealed = true;
      return c;
   }// if
   c.base = base;
   c.len = len;
   c.offset = 0;
   c.perms = perms & (CHERI_PERM_R | CHERI_PERM_W | CHERI_PERM_X);
   c.sealed = false;
   return c;
}// cheri_cap_make

bool cheri_cap_derive(const struct cheri_cap *parent, size_t offset, size_t len, uint32_t perms, struct cheri_cap *out) {
   if (!parent || !out || parent->sealed) {
      return false;
   }// if
   if (offset > parent->len || len > parent->len - offset) {
      return false;
   }// if
   if (parent->base > UINTPTR_MAX - offset) {
      return false;
   }// if
   out->base = parent->base + offset;
   out->len = len;
   out->offset = 0;
   /* Strictly monotonic: may only narrow permissions */
   out->perms = parent->perms & perms;
   out->sealed = false;
   return true;
}// cheri_cap_derive

bool cheri_cap_check(const struct cheri_cap *cap, size_t offset, size_t len, uint32_t req_perms) {
   if (!cap || cap->sealed) {
      return false;
   }// if
   if ((cap->perms & req_perms) != req_perms) {
      return false;
   }// if
   if (offset > cap->len || len > cap->len - offset) {
      return false;
   }// if
   return true;
}// cheri_cap_check

void cheri_cap_seal(struct cheri_cap *cap) {
   if (cap) {
      cap->sealed = true;
   }// if
}// cheri_cap_seal

/* --- External trust engine dispatch (e.g. ARM TrustZone / TPM) --- */

static struct ext_trust_ops active_ext_trust_storage;
static bool active_ext_trust_set = false;

bool ext_trust_register(const struct ext_trust_ops *ops) {
   if (active_ext_trust_set) {
      return false;
   }// if
   if (!ops || !ops->init || !ops->get_random || !ops->verify_sig) {
      return false;
   }// if
   if (ops->init() != 0) {
      return false;
   }// if
   active_ext_trust_storage = *ops;
   active_ext_trust_set = true;
   return true;
}// ext_trust_register

bool ext_trust_is_active(void) {
   return active_ext_trust_set;
}// ext_trust_is_active

int ext_trust_get_random(uint64_t *out) {
   if (!active_ext_trust_set || !out) {
      return -1;
   }// if
   return active_ext_trust_storage.get_random(out);
}// ext_trust_get_random

int ext_trust_verify_sig(const uint8_t *data, size_t len, const uint8_t *sig, size_t sig_len) {
   if (!active_ext_trust_set || !data || !sig || len == 0 || sig_len == 0) {
      return -1;
   }// if
   return active_ext_trust_storage.verify_sig(data, len, sig, sig_len);
}// ext_trust_verify_sig
