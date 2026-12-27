#include <stdint.h>
#include <stdbool.h>

#include "../include/kernel.h"
#include "../include/userspace.h"
#include "../include/gid.h"
#include "../include/ntar.h"

#ifdef __USE_AB__
   #include "../include/ab_update.h"
#else
   #ifdef __USE_AB_NO_REBOOT__
      #include "../include/abnr_update.h"
   #else
      #warning("No AB or ABRN selected, updates will be normal");
      #include "../include/noab_update.h"
   #endif
#endif

int apply_patch(uint8_t *base_buf, uint32_t base_size, uint32_t base_capacity, const uint8_t *patch_buf, uint32_t patch_size) {
   if (!base_buf || !patch_buf || patch_size < sizeof(struct patch_header)) {
      errorn("Patch file too small or NULL buffer");
      return -1;
   }// if
   const struct patch_header *hdr = (const struct patch_header *)patch_buf;
   if (hdr->magic != PATCH_MAGIC) {
      errorn("Invalid patch magic");
      return -1;
   }// if
   if (hdr->old_size != base_size) {
      errorn("Patch base size mismatch");
      return -1;
   }// if
   if (hdr->new_size == 0 || hdr->new_size > base_capacity || hdr->new_size > 0x7FFFFFFFU) {
      errorn("Patch destination size exceeds buffer capacity");
      return -1;
   }// if
   const uint8_t *ptr = patch_buf + sizeof(struct patch_header);
   const uint8_t *patch_end = patch_buf + patch_size;
   for (uint32_t i = 0; i < hdr->chunk_count; i++) {
      if ((size_t)(patch_end - ptr) < 8) {
         errorn("Patch chunk header out of bounds");
         return -1;
      }// if
      uint32_t offset = *(const uint32_t *)ptr; ptr += 4;
      uint32_t len = *(const uint32_t *)ptr; ptr += 4;
      if (len > (size_t)(patch_end - ptr)) {
         errorn("Patch chunk data out of bounds");
         return -1;
      }// if
      if (offset > hdr->new_size || len > hdr->new_size - offset) {
         errorn("Patch chunk writes beyond destination bounds");
         return -1;
      }// if
      memcpy(base_buf + offset, ptr, len);
      ptr += len;
   }// for
   return (int)hdr->new_size;
}// apply_patch

void init_slot_status(void) {
   char buf[4] = {0};
   int res = read("/boot/slotstatus", buf, 2, 0);
   if (res <= 0) {
      infon("First boot: initializing /boot/slotstatus to a0");
      write("/boot/slotstatus", "a0", 2, 0);
   }// if
}// init_slot_status

char get_active_slot(void) {
   char buf[4] = {0};
   int res = read("/boot/slotstatus", buf, 2, 0);
   if (res <= 0) {
      init_slot_status();
      return 'a';
   }// if
   return buf[0];
}// get_active_slot

void flip_active_slot(void) {
   char current = get_active_slot();
   char next = (current == 'a') ? 'b' : 'a';
   char buf[4];
   buf[0] = next;
   buf[1] = '0';
   buf[2] = '\0';
   write("/boot/slotstatus", buf, 2, 0);
}// flip_active_slot

bool get_slot_status(void) {
   char buf[4] = {0};
   int res = read("/boot/slotstatus", buf, 2, 0);
   if (res <= 0) {
      init_slot_status();
      return true;
   }// if
   return (buf[1] == '1');
}// get_slot_status

void mark_slot_successful(void) {
   char current = get_active_slot();
   char buf[4];
   buf[0] = current;
   buf[1] = '1';
   buf[2] = '\0';
   write("/boot/slotstatus", buf, 2, 0);
   successn("Marked active slot as successful");
}// mark_slot_successful

bool start_update(const char *update_file) {
   if (ntar_is_active()) {
      errorn("NTAR live boot: system updates prohibited");
      return 1;
   }// if
   char test_byte = 0;
   if (read(update_file, &test_byte, 1, 0) <= 0) {
      errorn("Update file does not exist: Pausing update");
      return 1;
   }// if
   char active = get_active_slot();
   char target_slot = (active == 'a') ? 'b' : 'a';
   uint32_t status = install_update(target_slot, update_file);
   return status;
}// start_update

void update_process(void) {
   while (1) {
      struct updates_ipc_req req;
      memset(&req, 0, sizeof(req));
      uint32_t sender = user_ipc_recv(0, &req);
      if (sender != (uint32_t)-1) {
         req.path[sizeof(req.path) - 1] = '\0';
         bool has_traversal = false;
         for (size_t i = 0; req.path[i] != '\0'; i++) {
            if (req.path[i] == '.' && req.path[i + 1] == '.') {
               has_traversal = true;
               break;
            }// if
         }// for
         int status = -1;
         if (has_traversal) {
            errorn("Update path rejected: traversal detected");
         } else if (req.start == 1) {
            status = start_update(req.path);
         } else if (req.start == 0) {
            infon("Updates process called with start=0, waiting");
            status = 1;
         }// if
         uint8_t reply[64];
         memset(reply, 0, sizeof(reply));
         memcpy(reply, &status, sizeof(status));
         user_ipc_send(sender, reply);
      }// if
   }// while
}// update_process
    
void create_update_process(void) {
   init_slot_status();
   infon("Starting update process");
   uint32_t pid = create_process((void *)update_process, UPDATE_PROCESS_GID);
   struct process *update_proc = get_process_by_pid(pid);
   if (update_proc) {
      uint32_t gid = update_proc->gid;
      uint32_t sid = generate_sid(gid, (uintptr_t)update_process);
      update_proc->sid = sid;
   }// if
   successn("Update process started");
}// create_update_process
