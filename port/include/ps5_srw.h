/* SRWLOCK and CONDITION_VARIABLE for the PS5, living entirely in their 8-byte slot and sleeping on it (futex; _umtx_op on the console).
 * The pthread ones the shim makes on first use are never freed, and the console's thread library has a small fixed pool for them: the SPU jobs,
 * each with a fresh context, used it up within minutes and the game stopped. Zero is a free lock / a condition nobody waits on. */
#ifndef APOCALYPSE_PS5_SRW_H
#define APOCALYPSE_PS5_SRW_H
#include <errno.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <linux/futex.h>
#include "ps5_hot.h"
#ifndef FUTEX_WAIT_PRIVATE
#define FUTEX_WAIT_PRIVATE 128
#define FUTEX_WAKE_PRIVATE 129
#endif
/* the lock's word: a writer holds it | somebody sleeps | a reader sleeps | number of readers holding it */
#define PS5_SRW_W 0x80000000u
#define PS5_SRW_S 0x40000000u
#define PS5_SRW_R 0x20000000u
#define PS5_SRW_N 0x1FFFFFFFu
static inline void ps5_fwait(uint32_t* w, uint32_t v) { const int e = errno; syscall(SYS_futex, w, FUTEX_WAIT_PRIVATE, v, (const struct timespec*)0, 0, 0); errno = e; }
static inline void ps5_fwake(uint32_t* w, int n) { const int e = errno; syscall(SYS_futex, w, FUTEX_WAKE_PRIVATE, n, (const struct timespec*)0, 0, 0); errno = e; }
static inline int ps5_srw_try_x(uint32_t* w, uint32_t slept)
{
    uint32_t s = __atomic_load_n(w, __ATOMIC_RELAXED);
    while (!(s & (PS5_SRW_W | PS5_SRW_N))) if (__atomic_compare_exchange_n(w, &s, s | PS5_SRW_W | slept, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return 1;
    return 0;
}
static inline int ps5_srw_try_s(uint32_t* w, uint32_t slept)
{
    uint32_t s = __atomic_load_n(w, __ATOMIC_RELAXED);
    while (!(s & PS5_SRW_W)) if (__atomic_compare_exchange_n(w, &s, (s + 1) | slept, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return 1;
    return 0;
}
/* A woken thread takes the lock with the "somebody sleeps" mark, as others may still be asleep: its unlock then wakes the next. */
static inline void ps5_srw_slow(uint32_t* w, int shared)
{
    if (ps5_hot()) { const uint64_t t0 = __builtin_ia32_rdtsc(); do { if (shared ? ps5_srw_try_s(w, 0) : ps5_srw_try_x(w, 0)) return; __builtin_ia32_pause(); } while (__builtin_ia32_rdtsc() - t0 < ps5_hot_ticks); }
    const uint32_t busy = shared ? PS5_SRW_W : PS5_SRW_W | PS5_SRW_N, mark = shared ? PS5_SRW_S | PS5_SRW_R : PS5_SRW_S; uint32_t slept = 0;
    for (;;) {
        for (int i = 0; i < 60; i++) { if (shared ? ps5_srw_try_s(w, slept) : ps5_srw_try_x(w, slept)) return; __builtin_ia32_pause(); }
        uint32_t s = __atomic_load_n(w, __ATOMIC_RELAXED);
        if (!(s & busy)) continue;
        if ((s & mark) != mark && !__atomic_compare_exchange_n(w, &s, s | mark, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) continue;
        ps5_fwait(w, s | mark); slept = PS5_SRW_S;
    }
}
static inline void ps5_srw_lock_x(void* l) { if (!ps5_srw_try_x((uint32_t*)l, 0)) ps5_srw_slow((uint32_t*)l, 0); }
static inline void ps5_srw_lock_s(void* l) { if (!ps5_srw_try_s((uint32_t*)l, 0)) ps5_srw_slow((uint32_t*)l, 1); }
static inline void ps5_srw_unlock_x(void* l)
{
    const uint32_t s = __atomic_exchange_n((uint32_t*)l, 0, __ATOMIC_RELEASE);
    if (s & PS5_SRW_S) ps5_fwake((uint32_t*)l, s & PS5_SRW_R ? 0x7FFFFFFF : 1);
}
static inline void ps5_srw_unlock_s(void* l)
{
    uint32_t* w = (uint32_t*)l; uint32_t s = __atomic_sub_fetch(w, 1, __ATOMIC_RELEASE);
    while (!(s & (PS5_SRW_N | PS5_SRW_W)) && (s & PS5_SRW_S))          /* the last one out, and somebody sleeps */
        if (__atomic_compare_exchange_n(w, &s, 0, 1, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) { ps5_fwake(w, s & PS5_SRW_R ? 0x7FFFFFFF : 1); return; }
}
/* The condition (PS5_CV): one 64-bit word, a count of wakes in the low half (what sleepers sleep on) and in the high half how many threads wait and
 * have not been woken yet. Both change in one step, and a wake takes the threads it wakes off the count itself: the next wake then costs no
 * system call, even before those threads have run (each call is slow on the console; the main thread spent 28% of its time in them). */
static inline void ps5_cv_wake(void* c, int n)
{
    uint64_t* q = (uint64_t*)c; __atomic_thread_fence(__ATOMIC_SEQ_CST);
    uint64_t v = __atomic_load_n(q, __ATOMIC_SEQ_CST), to;
    do { const uint32_t wait = (uint32_t)(v >> 32); if (!wait) return;
         to = (uint64_t)(n == 1 ? wait - 1u : 0u) << 32 | (uint32_t)((uint32_t)v + 1u); } while (!__atomic_compare_exchange_n(q, &v, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    ps5_fwake((uint32_t*)c, n);
}
/* 1: woken, 0: the time is up */
static inline int ps5_cv_sleep(void* c, uint32_t ms, void (*unlock)(void*), void (*relock)(void*), void* lock)
{
    uint64_t* q = (uint64_t*)c; uint32_t* w = (uint32_t*)c; int woke = 1; struct timespec t, end;
    if (ms != 0xFFFFFFFFu) { clock_gettime(CLOCK_MONOTONIC, &end); end.tv_sec += ms / 1000; end.tv_nsec += (long)(ms % 1000) * 1000000L; if (end.tv_nsec >= 1000000000L) { end.tv_nsec -= 1000000000L; end.tv_sec++; } }
    const uint32_t g = (uint32_t)__atomic_fetch_add(q, 1ull << 32, __ATOMIC_SEQ_CST);
    unlock(lock);
    if (ps5_hot_wait(w, g)) { relock(lock); return 1; }
    while (__atomic_load_n(w, __ATOMIC_SEQ_CST) == g) {
        const struct timespec* left = 0;
        if (ms != 0xFFFFFFFFu) {
            clock_gettime(CLOCK_MONOTONIC, &t); t.tv_sec = end.tv_sec - t.tv_sec; t.tv_nsec = end.tv_nsec - t.tv_nsec; if (t.tv_nsec < 0) { t.tv_nsec += 1000000000L; t.tv_sec--; }
            if (t.tv_sec < 0 || (!t.tv_sec && !t.tv_nsec)) {   /* no wake since: this thread is still on the count */
                uint64_t v = __atomic_load_n(q, __ATOMIC_SEQ_CST);
                while ((uint32_t)v == g) if (__atomic_compare_exchange_n(q, &v, v - (1ull << 32), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) { woke = 0; break; }
                break;
            }
            left = &t;
        }
        const int e = errno; syscall(SYS_futex, w, FUTEX_WAIT_PRIVATE, g, left, 0, 0); errno = e;
    }
    relock(lock); return woke;
}
#endif
