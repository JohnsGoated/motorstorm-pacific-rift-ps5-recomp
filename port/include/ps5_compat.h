/* Force-included into every file of the PS5 build: what the payload SDK's FreeBSD headers lack compared with Linux, and library loading by name
 * for the two libraries that are linked in here (the Vulkan driver, FFmpeg). */
#ifndef APOCALYPSE_PS5_COMPAT_H
#define APOCALYPSE_PS5_COMPAT_H
#ifndef __ASSEMBLER__
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <time.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <pthread.h>
#include <pthread_np.h>
#ifdef __cplusplus
extern "C" {
#endif
void* ps5_dlopen(const char*, int); void* ps5_dlsym(void*, const char*); int ps5_dlclose(void*); char* ps5_dlerror(void);
long ps5_syscall(long n, ...);      /* SYS_futex (wait and wake, private) and SYS_gettid only */
#ifdef __cplusplus
}
#endif
#define dlopen ps5_dlopen
#define dlsym ps5_dlsym
#define dlclose ps5_dlclose
#define dlerror ps5_dlerror
#define syscall ps5_syscall
#undef SYS_futex
#undef SYS_gettid
#define SYS_futex 1000001L
#define SYS_gettid 1000002L
#define pthread_setname_np(t, name) pthread_set_name_np((t), (name))
#ifndef MAP_NORESERVE
#define MAP_NORESERVE 0
#endif
#ifndef TIME_UTC
#define TIME_UTC 1
static inline int ps5_timespec_get(struct timespec* t, int b) { return b == TIME_UTC && clock_gettime(CLOCK_REALTIME, t) == 0 ? b : 0; }
#define timespec_get ps5_timespec_get
#endif
#endif
#endif
/* A full fence: clang 18 makes MFENCE of it, about 4 times as slow as a locked instruction on the stack, which orders ordinary memory just the same (fence.c checks it). */
#if !defined(__ASSEMBLER__) && defined(__x86_64__)
#ifdef __cplusplus
#include <atomic>
#else
#include <stdatomic.h>
#endif
static inline __attribute__((always_inline, unused)) void ps5_full_fence(void) { __asm__ __volatile__("lock; addl $0,-4(%%rsp)" ::: "memory", "cc"); }
#define __atomic_thread_fence(o) (__builtin_constant_p(o) && (o) == __ATOMIC_SEQ_CST ? ps5_full_fence() : __c11_atomic_thread_fence(o))
#endif
