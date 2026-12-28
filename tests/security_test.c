#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "security.h"

int main(void) {
   /* 1. KASLR slide alignment and safety */
   kaslr_init();
   uintptr_t slide = kaslr_get_slide();
   assert((slide & 0xFFFU) == 0);
   assert(kaslr_randomize_addr(0) == 0);
   assert(kaslr_randomize_addr(0x10000) == 0x10000 + slide);
   assert(kaslr_randomize_addr(UINTPTR_MAX) == UINTPTR_MAX);

   /* 2. Rolling-salt private function hashing */
   func_hash_init();
   uintptr_t dummy_fn = (uintptr_t)0xDEADBEEF;
   assert(func_hash_register("priv_secret_op", dummy_fn, (1U << 4)) == true);

   /* Unauthorized GID gets NOTFOUND_MAGIC */
   assert(func_hash_resolve(1, "priv_secret_op") == NOTFOUND_MAGIC);
   assert(func_hash_resolve(4, "does_not_exist") == NOTFOUND_MAGIC);

   /* Authorized GID receives fresh non-zero, non-magic hash */
   uint64_t h1 = func_hash_resolve(4, "priv_secret_op");
   assert(h1 != 0 && h1 != NOTFOUND_MAGIC);

   /* Resolve rotates hash so previous hash is immediately invalid */
   uint64_t h2 = func_hash_resolve(4, "priv_secret_op");
   assert(h2 != 0 && h2 != NOTFOUND_MAGIC && h2 != h1);
   assert(func_hash_consume(4, h1) == 0);

   /* Dictionary returns authorized token only */
   struct func_hash_token toks[4];
   assert(func_hash_get_hashes(1, toks, 4) == 0);
   assert(func_hash_get_hashes(4, toks, 4) == 1);
   assert(toks[0].hash == h2);

   /* Consume with wrong GID fails */
   assert(func_hash_consume(2, h2) == 0);

   /* Consume with right GID succeeds once, then replay fails */
   assert(func_hash_consume(4, h2) == dummy_fn);
   assert(func_hash_consume(4, h2) == 0);

   /* 3. Monotonic securelevel */
   assert(securelevel_get() == 0);
   assert(securelevel_raise(1) == true);
   assert(securelevel_get() == 1);
   assert(securelevel_raise(0) == false);
   assert(securelevel_raise(4) == false);
   assert(securelevel_get() == 1);
   assert(securelevel_raise(3) == true);
   assert(securelevel_get() == 3);

   /* 4. Monotonic pledge restriction */
   uint32_t mask = PLEDGE_ALL;
   assert(pledge_allows(mask, PLEDGE_HW) == true);
   assert(pledge_restrict(&mask, PLEDGE_STDIO | PLEDGE_IPC) == true);
   assert(pledge_allows(mask, PLEDGE_STDIO | PLEDGE_IPC) == true);
   assert(pledge_allows(mask, PLEDGE_HW) == false);
   /* Attempt to regain dropped privilege must fail */
   assert(pledge_restrict(&mask, PLEDGE_ALL) == true);
   assert(pledge_allows(mask, PLEDGE_HW) == false);

   /* 5. Security audit ring buffer wraparound */
   for (uint32_t i = 0; i < AUDIT_RING_SIZE + 5; i++) {
      sec_audit_record(AUDIT_KCALL_DENIED, i, (uint64_t)i * 10);
   }
   struct sec_audit_entry entries[AUDIT_RING_SIZE];
   size_t got = sec_audit_read(entries, AUDIT_RING_SIZE);
   assert(got == AUDIT_RING_SIZE);
   assert(entries[0].gid == 5);
   assert(entries[AUDIT_RING_SIZE - 1].gid == AUDIT_RING_SIZE + 4);

   /* 6. CHERI capability monotonic narrowing & sealing */
   struct cheri_cap root = cheri_cap_make(0x10000, 4096, CHERI_PERM_R | CHERI_PERM_W);
   assert(cheri_cap_check(&root, 0, 4096, CHERI_PERM_R | CHERI_PERM_W) == true);
   assert(cheri_cap_check(&root, 0, 4097, CHERI_PERM_R) == false);
   assert(cheri_cap_check(&root, 0, 16, CHERI_PERM_X) == false);
   struct cheri_cap sub;
   assert(cheri_cap_derive(&root, 1024, 512, CHERI_PERM_R | CHERI_PERM_X, &sub) == true);
   assert(sub.base == 0x10400 && sub.len == 512 && sub.perms == CHERI_PERM_R);
   assert(cheri_cap_derive(&root, 4000, 200, CHERI_PERM_R, &sub) == false);
   cheri_cap_seal(&sub);
   assert(cheri_cap_check(&sub, 0, 1, CHERI_PERM_R) == false);

   /* 7. External trust engine fail-closed when unregistered */
   uint64_t r = 0;
   assert(ext_trust_is_active() == false);
   assert(ext_trust_get_random(&r) == -1);
   assert(ext_trust_verify_sig((const uint8_t *)"a", 1, (const uint8_t *)"b", 1) == -1);

   printf("security_test: ALL TESTS PASSED\n");
   return 0;
}
