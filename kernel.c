#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "include/kernel.h"
#include "include/shell.h"
#include "include/userspace.h"
#include "include/linux_service.h"
#include "include/drivers.h"
#include "include/security.h"

uintptr_t mtime = 0;
uintptr_t mtimecmp = 0;
handler_t interrupt_handlers[16];
handler_t exception_handlers[16];

extern void kernel_init() {
   start_screen();
   successn("Kernel Starting");
#ifdef __PARTITION_PERMISSIVE__
   warning("PARTITION_LEVEL=permissive is insecure; use only for testing");
   printn("[WARNING] PARTITION_LEVEL=permissive is insecure; use only for testing");
#endif
   
   #ifdef __USE_AB__
      update_protection();
   #endif
   
   infon("Starting MMU");
   init_memory();
   successn("Memory Started");
   
   infon("Starting Virtual Memory");
   init_virtual_memory();
   successn("Virtual Memory Started");

#ifdef __USE_KASLR__
   kaslr_init();
#endif
#ifdef __USE_FUNC_HASH__
   func_hash_init();
#endif
   
   infon("Starting Trap Handlers");
   for (uint32_t i = 0; i < 16; i++) {
      interrupt_handlers[i] = unknown_error;
      exception_handlers[i] = unknown_error;
   }// for jump table
   
   exception_handlers[2] = handle_illegal_instruction;
   exception_handlers[3] = handle_breakpoint;
   exception_handlers[5] = handle_load_access_error;
   exception_handlers[7] = handle_store_access_error;
   interrupt_handlers[7] = handle_clock_error;
   exception_handlers[8] = test_call;
   exception_handlers[12] = handle_instruction_page_error;
   exception_handlers[13] = handle_load_page_error;
   exception_handlers[15] = handle_store_page_error;
#if defined(__RISCV__) || defined(__riscv)
   asm volatile("csrw mtvec, %0" :: "r"(trap_vector));
#endif
   successn("Trap Handlers Started");
   
   infon("Starting Clock");
   init_mtimecmp();
   successn("Clock Started");
   
   #ifdef __DEBUG__
   debugn("Testing keyboard");
   if (test_keyboard()) {
      infon("Keyboard correct");
   } else {
      errorn("Keyboard error");
   }// if to see result
   #endif
   
   #ifdef __DEBUG__
      #ifdef __NOSHELL__
         debugn("Not opening shell due to noshell compilation");
      #else
         infon("Starting shell");
         init_shell();
      #endif
   #endif
   
   create_print_process();

   init_modules();

   #ifdef __LOAD_SCREEN_AS_MODULE__
      register_screen_module();
   #else
      create_screen_process();
   #endif
   
   #ifdef __LOAD_KEYBOARD_AS_MODULE__
      register_keyboard_module();
   #else
      create_keyboard_process();
   #endif
   
   #ifdef __LOAD_VIRTIO_AS_MODULE__
      register_virtio_module();
   #else
      create_virtio_process();
   #endif
   
   #ifdef __LOAD_DEFAULT_FS_AS_MODULE__
      register_default_fs_module();
   #else
      #ifdef __USE_EXT2__
         create_ext2_process();
      #endif
   #endif
   
   #ifndef __USE_NTAR__
      create_dirs();
      create_slot_dirs();
   #else
      ntar_init();
   #endif
   
   #if defined(__USE_AB__) || defined(__USE_AB_NO_REBOOT__)
      create_update_process();
   #endif

   #ifdef __USE_ANTARTICA__
      create_antartica_process();
   #endif

   #ifdef __USE_LINUX_MODULES__
      create_linux_module_process();
   #endif
   
   infon("Starting userspace");
   userspace_init();
   
}// kernel_init
extern struct trap_frame *trap_handler(struct trap_frame *frame) {
   if (__builtin_expect(!frame, 0)) {
      fataln("trap_handler received NULL frame");
      return frame;
   }// if

#if defined(__RISCV__) || defined(__riscv) || defined(__aarch64__)
#if defined(__RISCV__) || defined(__riscv)
   uintptr_t cause;
   asm volatile("csrr %0, mcause" : "=r" (cause));
   bool is_hardware = ((intptr_t)cause < 0);
   uint32_t trap_reason = (uint32_t)(cause & 0xFFF);
#else
   uintptr_t esr;
   asm volatile("mrs %0, esr_el1" : "=r"(esr));
   uint32_t ec = (uint32_t)((esr >> 26) & 0x3F);
   bool is_hardware = false;
   uint32_t trap_reason = (ec == 0x15) ? 8 : 0;
   if (ec != 0x15) {
      errorn("trap_handler: unhandled aarch64 exception");
      return schedule(frame);
   }// if
#endif

   if (__builtin_expect(trap_reason > 15, 0)) {
      fataln("trap reason is bigger than 15");
      __builtin_unreachable();
   }// if
   
   if (!is_hardware) {
      if (__builtin_expect(trap_reason == 8 || trap_reason == 9 || trap_reason == 11, 1)) {
         kcall_analyze(frame);
         return schedule(frame);
      }// if
      if (exception_handlers[trap_reason]) {
         exception_handlers[trap_reason]();
      } else {
         unknown_error();
      }// if
   } else {
      if (__builtin_expect(trap_reason == 7, 1)) {
         handle_clock_error();
      } else {
         if (interrupt_handlers[trap_reason]) {
            interrupt_handlers[trap_reason]();
         } else {
            unknown_error();
         }// if
      }// if
   }// if hardware
#elif defined(__X86__) || defined(__i386__) || defined(__x86_64__)
   fataln("trap_handler: x86 vector dispatch not wired");
   __builtin_unreachable();
#else
   fataln("trap_handler: arm32 trap cause not wired");
   __builtin_unreachable();
#endif
   return schedule(frame);
}// trap_handler
