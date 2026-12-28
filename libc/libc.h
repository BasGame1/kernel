#ifndef __LYNCEX_LIBC_H
#define __LYNCEX_LIBC_H

#include <stddef.h>
#include <stdint.h>

/* Standalone userspace C library for Lyncex (communicates only via kcalls/IPC) */
void _exit(int status) __attribute__((noreturn));
long write(int fd, const void *buf, size_t count);
long read(int fd, void *buf, size_t count);
void *sbrk(ptrdiff_t incr);
void *malloc(size_t size);
void free(void *ptr);
int open(const char *path, int flags, int mode);
int close(int fd);
long lseek(int fd, long offset, int whence);
int getpid(void);
int kill(int pid, int sig);
int fstat(int fd, void *st);
int isatty(int fd);
int exec(const char *path, char *const argv[]);

#endif
