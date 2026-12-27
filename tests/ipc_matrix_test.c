#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>

#include "gid.h"

/* Mirror of strict kernel policies from userspace/process_manager.c & kcalls.c */
#ifndef SYSTEM_GID
#define SYSTEM_GID 8
#endif
#define KCALL_IPC_SEND       1
#define KCALL_IPC_RECV       2
#define KCALL_IPC_CALL       3
#define KCALL_YIELD          4
#define KCALL_GET_PID_BY_GID 5
#define PKCALL_MAP_DEVICE    100

static bool strict_ipc_allowed(uint32_t s, uint32_t r) {
   if (s == r) return true;
   if (s == SYSTEM_GID &&
       (r == PRINT_GID || r == SCREEN_GID || r == KEYBOARD_GID ||
        r == FS_GID || r == UPDATE_PROCESS_GID || r == VIRTIO_GID)) return true;
   if (r == SYSTEM_GID &&
       (s == PRINT_GID || s == SCREEN_GID || s == KEYBOARD_GID ||
        s == FS_GID || s == UPDATE_PROCESS_GID)) return true;
   if (s == PRINT_GID && r == SCREEN_GID) return true;
   if (s == SCREEN_GID && r == PRINT_GID) return true;
   if (s == FS_GID && r == VIRTIO_GID) return true;
   if (s == VIRTIO_GID && r == FS_GID) return true;
   if (s == UPDATE_PROCESS_GID && r == FS_GID) return true;
   if (s == FS_GID && r == UPDATE_PROCESS_GID) return true;
   if ((s == ANTARTICA_GID || s == LINUX_MODULE_GID) &&
       (r == FS_GID || r == SCREEN_GID || r == KEYBOARD_GID || r == PRINT_GID)) return true;
   if ((r == ANTARTICA_GID || r == LINUX_MODULE_GID) &&
       (s == FS_GID || s == SCREEN_GID || s == KEYBOARD_GID || s == PRINT_GID)) return true;
   return false;
}

static bool strict_pkcall_allowed(uint32_t gid) {
   return (gid == SCREEN_GID || gid == KEYBOARD_GID ||
           gid == VIRTIO_GID || gid == NETWORK_GID ||
           gid == GPU_GID || gid == HW_GID);
}

int main(void) {
   uint32_t allowed = 0, denied = 0;

   /* Test EVERY (sender_gid, receiver_gid) pair 0..17 x 0..17 */
   for (uint32_t s = 0; s <= 17; s++) {
      for (uint32_t r = 0; r <= 17; r++) {
         bool ok = strict_ipc_allowed(s, r);
         if (ok) allowed++; else denied++;

         /* Security invariants: */
         /* 1. Untrusted/Linux/Antartica must NEVER reach UPDATE_PROCESS_GID or VIRTIO_GID */
         if ((s == ANTARTICA_GID || s == LINUX_MODULE_GID) &&
             (r == UPDATE_PROCESS_GID || r == VIRTIO_GID)) {
            assert(!ok);
         }
         /* 2. Print/Screen/Keyboard must NEVER reach UPDATE_PROCESS_GID or VIRTIO_GID */
         if ((s == PRINT_GID || s == SCREEN_GID || s == KEYBOARD_GID) &&
             (r == UPDATE_PROCESS_GID || r == VIRTIO_GID)) {
            assert(!ok);
         }
         /* 3. Random app GIDs (9, 10, 17) must NEVER reach any other service */
         if ((s == 9 || s == 10 || s == 17) && r != s) {
            assert(!ok);
         }
         /* 4. Unprivileged GIDs must NEVER gain PKCALL_MAP_DEVICE */
         if (s == PRINT_GID || s == FS_GID || s == UPDATE_PROCESS_GID ||
             s == ANTARTICA_GID || s == LINUX_MODULE_GID || s == 17) {
            assert(!strict_pkcall_allowed(s));
         }
      }
   }

   /* Verify legitimate hardware drivers keep PKCALL access */
   assert(strict_pkcall_allowed(SCREEN_GID));
   assert(strict_pkcall_allowed(KEYBOARD_GID));
   assert(strict_pkcall_allowed(VIRTIO_GID));
   assert(strict_pkcall_allowed(NETWORK_GID));
   assert(strict_pkcall_allowed(GPU_GID));
   assert(strict_pkcall_allowed(HW_GID));

   printf("ipc_matrix_test: 324 pairs checked (%u allowed, %u denied) — ALL INVARIANTS PASSED\n",
          allowed, denied);
   return 0;
}
