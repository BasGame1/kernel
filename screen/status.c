#include "../include/userspace.h"
#include "../include/gid.h"

static void print_tagged(char *tag, char *reason, bool newline) {
   print(tag);
   if (reason) {
      print(reason);
   }// if
   if (newline) {
      print("\n");
   }// if
}// print_tagged

static void halt_forever(void) {
   while (1) {
#if defined(__X86__) || defined(__i386__) || defined(__x86_64__)
      asm volatile("hlt");
#else
      asm volatile("wfi");
#endif
   }// while
}// halt_forever

void debugn(char *reason) {
   print_tagged("\e[0;93m[DEBUG]\e[0;0m ", reason, true);
}// debug

void errorn(char *reason) {
   print_tagged("\e[0;31m[ERROR]\e[0;0m ", reason, true);
}// error

void fataln(char *reason) {
   print_tagged("\e[0;91m[ERROR]\e[0;0m ", reason, true);
   halt_forever();
}// fatal

void successn(char *reason) {
   print_tagged("\e[0;32m[SUCCESS]\e[0;0m ", reason, true);
}// success

void infon(char *reason) {
   print_tagged("\e[0;33m[INFO]\e[0;0m ", reason, true);
}// info

void debug(char *reason) {
   print_tagged("\e[0;93m[DEBUG]\e[0;0m ", reason, false);
}// debug

void error(char *reason) {
   print_tagged("\e[0;31m[ERROR]\e[0;0m ", reason, false);
}// error

void fatal(char *reason) {
   print_tagged("\e[0;91m[ERROR]\e[0;0m ", reason, true);
   halt_forever();
}// fatal

void success(char *reason) {
   print_tagged("\e[0;32m[SUCCESS]\e[0;0m ", reason, false);
}// success

void info(char *reason) {
   print_tagged("\e[0;33m[INFO]\e[0;0m ", reason, false);
}// info

void printn(char *message) {
   if (message) {
      print_character(message);
   }// if
   print_character("\n");
}// printn
    
void print_service_process(void) {
   while (1) {
      char msg_buf[64];
      uint32_t sender = user_ipc_recv(0, msg_buf);
      if (sender != (uint32_t)-1 && sender != 0) {
         uint32_t screen_pid = user_get_pid_by_gid(SCREEN_GID);
         if (screen_pid != (uint32_t)-1) {
            uint32_t reply = 0;
            user_ipc_call(screen_pid, msg_buf, &reply);
         }// if
         user_ipc_send(sender, (void *)0);
       }// if
   }// while
}// print_service_process

void create_print_process(void) {
   infon("starting print process");
   uint32_t pid = create_process((void *)print_service_process, PRINT_GID);
   struct process *proc = get_process_by_pid(pid);
   if (proc) {
      proc->sid = generate_sid(proc->gid, (uintptr_t)print_service_process);
   }// if
   successn("print process started");
}// create_print_process
