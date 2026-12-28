#include <stddef.h>
#include <stdint.h>

#include "libc.h"

/* Kcall numbers & GIDs (kept local so libc never links kernel headers) */
#define LIBC_KCALL_YIELD          0
#define LIBC_KCALL_IPC_SEND       1
#define LIBC_KCALL_IPC_RECV       2
#define LIBC_KCALL_IPC_CALL       3
#define LIBC_KCALL_GET_PID_BY_GID 4
#define LIBC_KCALL_EXEC           5

#define LIBC_GID_PRINT    0
#define LIBC_GID_KEYBOARD 2

static uintptr_t libc_kcall3(uintptr_t nr, uintptr_t a0, uintptr_t a1, uintptr_t a2) {
#if defined(__RISCV__) || defined(__riscv)
   register uintptr_t r_a7 asm("a7") = nr;
   register uintptr_t r_a0 asm("a0") = a0;
   register uintptr_t r_a1 asm("a1") = a1;
   register uintptr_t r_a2 asm("a2") = a2;
   asm volatile("ecall" : "+r"(r_a0) : "r"(r_a7), "r"(r_a1), "r"(r_a2) : "memory");
   return r_a0;
#elif defined(__x86_64__) || defined(__i386__) || defined(__X86__)
   uintptr_t ret;
   asm volatile("int $0x80" : "=a"(ret) : "a"(nr), "b"(a0), "c"(a1), "d"(a2) : "memory");
   return ret;
#elif defined(__aarch64__)
   register uintptr_t x8 asm("x8") = nr;
   register uintptr_t x0 asm("x0") = a0;
   register uintptr_t x1 asm("x1") = a1;
   register uintptr_t x2 asm("x2") = a2;
   asm volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
   return x0;
#elif defined(__ARM__) || defined(__arm__)
   register uintptr_t r7 asm("r7") = nr;
   register uintptr_t r0 asm("r0") = a0;
   register uintptr_t r1 asm("r1") = a1;
   register uintptr_t r2 asm("r2") = a2;
   asm volatile("svc #0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory");
   return r0;
#else
   (void)nr;
   (void)a0;
   (void)a1;
   (void)a2;
   return (uintptr_t)-1;
#endif
}// libc_kcall3

#define LIBC_HEAP_SIZE (64 * 1024)
static uint8_t libc_heap[LIBC_HEAP_SIZE];
static size_t libc_heap_pos = 0;

void _exit(int status) {
   (void)status;
   while (1) {
      libc_kcall3(LIBC_KCALL_YIELD, 0, 0, 0);
   }// while
}// _exit

long write(int fd, const void *buf, size_t count) {
   if (!buf || count == 0) {
      return 0;
   }// if
   if (fd == 1 || fd == 2) {
      uint32_t print_pid = (uint32_t)libc_kcall3(LIBC_KCALL_GET_PID_BY_GID, LIBC_GID_PRINT, 0, 0);
      if (print_pid == (uint32_t)-1) {
         return -1;
      }// if
      const uint8_t *p = (const uint8_t *)buf;
      size_t sent = 0;
      while (sent < count) {
         uint8_t msg[64];
         uint8_t reply[64];
         size_t chunk = count - sent;
         if (chunk > 63) {
            chunk = 63;
         }// if
         for (size_t i = 0; i < 64; i++) {
            msg[i] = 0;
            reply[i] = 0;
         }// for
         for (size_t i = 0; i < chunk; i++) {
            msg[i] = p[sent + i];
         }// for
         if ((uint32_t)libc_kcall3(LIBC_KCALL_IPC_CALL, print_pid, (uintptr_t)msg, (uintptr_t)reply) == (uint32_t)-1) {
            return (sent > 0) ? (long)sent : -1;
         }// if
         sent += chunk;
      }// while
      return (long)sent;
   }// if
   return -1;
}// write

long read(int fd, void *buf, size_t count) {
   if (!buf || count == 0) {
      return 0;
   }// if
   if (fd == 0) {
      uint32_t kbd_pid = (uint32_t)libc_kcall3(LIBC_KCALL_GET_PID_BY_GID, LIBC_GID_KEYBOARD, 0, 0);
      if (kbd_pid == (uint32_t)-1) {
         return -1;
      }// if
      uint8_t req[64];
      uint8_t reply[64];
      for (size_t i = 0; i < 64; i++) {
         req[i] = 0;
         reply[i] = 0;
      }// for
      if ((uint32_t)libc_kcall3(LIBC_KCALL_IPC_CALL, kbd_pid, (uintptr_t)req, (uintptr_t)reply) == (uint32_t)-1) {
         return -1;
      }// if
      ((uint8_t *)buf)[0] = reply[0];
      return 1;
   }// if
   return -1;
}// read

void *sbrk(ptrdiff_t incr) {
   if (incr < 0) {
      size_t dec = (size_t)0 - (size_t)incr;
      if (dec > libc_heap_pos) {
         return (void *)-1;
      }// if
      libc_heap_pos -= dec;
      return &libc_heap[libc_heap_pos];
   }// if
   size_t inc = (size_t)incr;
   if (inc > LIBC_HEAP_SIZE - libc_heap_pos) {
      return (void *)-1;
   }// if
   void *prev = &libc_heap[libc_heap_pos];
   libc_heap_pos += inc;
   return prev;
}// sbrk

void *malloc(size_t size) {
   if (size == 0) {
      return NULL;
   }// if
   if (size > (size_t)(LIBC_HEAP_SIZE - libc_heap_pos)) {
      return NULL;
   }// if
   /* Align to 8 bytes */
   size_t aligned = (size + (size_t)7) & ~(size_t)7;
   if (aligned < size || aligned > LIBC_HEAP_SIZE - libc_heap_pos) {
      return NULL;
   }// if
   void *p = sbrk((ptrdiff_t)aligned);
   return (p == (void *)-1) ? NULL : p;
}// malloc

void free(void *ptr) {
   (void)ptr;
}// free

int open(const char *path, int flags, int mode) {
   (void)path;
   (void)flags;
   (void)mode;
   return -1;
}// open

int close(int fd) {
   (void)fd;
   return -1;
}// close

long lseek(int fd, long offset, int whence) {
   (void)fd;
   (void)offset;
   (void)whence;
   return -1;
}// lseek

int getpid(void) {
   return -1;
}// getpid

int kill(int pid, int sig) {
   (void)pid;
   (void)sig;
   return -1;
}// kill

int fstat(int fd, void *st) {
   (void)fd;
   (void)st;
   return -1;
}// fstat

int isatty(int fd) {
   return (fd == 0 || fd == 1 || fd == 2) ? 1 : 0;
}// isatty

int exec(const char *path, char *const argv[]) {
   if (!path || path[0] == '\0') {
      return -1;
   }// if
   return (int)libc_kcall3(LIBC_KCALL_EXEC, (uintptr_t)path, (uintptr_t)argv, 0);
}// exec
