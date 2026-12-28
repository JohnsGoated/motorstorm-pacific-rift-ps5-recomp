/* The game's main thread has a core of its own on the PS5 (MS_PIN), so a short wait of it stays awake: a wake-up through the system costs tens of
 * microseconds, a sleep of any length about 100 more than asked, and it waits some twenty times a frame. MS_HOTSPIN_US=<us>: how long; 0 = off.
 * Every other thread sleeps as before: they share their cores, and waiters that never sleep once kept a lock's holder from running (spin_nap.h). */
#ifndef APOCALYPSE_PS5_HOT_H
#define APOCALYPSE_PS5_HOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern void* ps5_hot_tp; extern uint64_t ps5_hot_ticks;       /* ap_host.cpp */
#ifdef __cplusplus
}
#endif
static inline int ps5_hot(void) { void* p; if (!ps5_hot_ticks) return 0; __asm__("movq %%fs:0x10,%0" : "=r"(p)); return p == ps5_hot_tp; }
static inline int ps5_hot_main(void) { void* p; __asm__("movq %%fs:0x10,%0" : "=r"(p)); return p == ps5_hot_tp; }
/* 1: the word changed */
static inline int ps5_hot_wait(const uint32_t* w, uint32_t v)
{
    if (!ps5_hot()) return 0;
    const uint64_t t0 = __builtin_ia32_rdtsc();
    do { for (int i = 0; i < 4; i++) { if (__atomic_load_n(w, __ATOMIC_ACQUIRE) != v) return 1; __builtin_ia32_pause(); } } while (__builtin_ia32_rdtsc() - t0 < ps5_hot_ticks);
    return 0;
}
#endif
