#include <math.h>
// PS5 host layer for the MotorStorm Apocalypse port: startup settings, a size-limited log, and thread stacks in direct memory.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
extern "C" int sceKernelGetPhysPageSize(const void*, uint64_t*);
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <ps5platform/shm.h>
#include "ms_prof.h"
extern "C" int ms_game_main(int argc, char** argv);
extern "C" int sceKernelDebugOutText(int, const char*);
extern "C" int sceKernelAvailableFlexibleMemorySize(size_t*);
extern "C" int scePthreadSetaffinity(void*, uint64_t); extern "C" int scePthreadGetaffinity(void*, uint64_t*); extern "C" void* scePthreadSelf(void);
extern "C" void ms_tls_fresh(void); extern "C" void ms_tls_check(int);

// ---- cores. The game's main thread, the sound mixer and the drawing thread each get a core of their own; a core runs two threads at once at about 60%
// speed each, so the first two also keep the other half of theirs empty. Everything else shares the rest. MS_PIN=0 turns it off, MS_PIN=main,mixer,draw,rest
// (hex masks) sets it. The app may use logical cores 0-12.
static uint64_t s_mask[5]; static void* s_role[5]; static bool s_pin;   // 0 the rest, 1 main, 2 mixer, 3 drawing, 4 recorder of graphics calls (MS_MT=1)
static void pin(void* th, uint64_t m, const char* what) { int rc = scePthreadSetaffinity(th, m); uint64_t g = 0; int rg = scePthreadGetaffinity(th, &g); if (rc || what) fprintf(stderr, "[cores] %s: mask %llx, result 0x%08X, now %llx (0x%08X)\n", what ? what : "a thread", (unsigned long long)m, (unsigned)rc, (unsigned long long)g, (unsigned)rg); if (rc && !what) s_pin = false; }
// main and drawing threads are only noted here and moved by watch() later: threads the graphics driver starts from them would inherit the core
// the console keeps the game's launch picture (pic1.dds) over everything until the game says it has something to show
extern "C" int sceSystemServiceHideSplashScreen(void); extern "C" int sceKernelGetCurrentCpu(void);
static int s_hidden;
static void hide_splash(const char* when) { if (__atomic_load_n(&s_hidden, __ATOMIC_ACQUIRE)) return; int rc = sceSystemServiceHideSplashScreen(); if (!rc) __atomic_store_n(&s_hidden, 1, __ATOMIC_RELEASE); fprintf(stderr, "[ps5 host] launch picture hidden (%s): 0x%08X\n", when, (unsigned)rc); }
static void* s_worker[6];      // the SPU job workers, MS_PINW=mask,mask.. (hex) gives each its core
extern "C" void ms_thread_role(int r) { if (r == 4) { s_prof_role4 = pthread_self(); s_prof_r4set = true; } if (r == 3) hide_splash("drawing starts"); if (r >= 16 && r < 22) { s_worker[r - 16] = scePthreadSelf(); return; } if (!s_pin || r < 0 || r > 4) return; void* me = scePthreadSelf(); if (r == 1 || r == 3 || r == 4) s_role[r] = me; else pin(me, s_mask[r], r == 2 ? "sound mixer" : 0); }

// ---- stacks. An app has 448 MB of flexible memory, and pthread stacks come out of it; the toolkit asks for up to
// 256 MB each. The game's big ones come from direct memory instead, capped at MAX_STACK, and are kept for reuse.
static const size_t MAX_STACK = 32u << 20, GUARD = 64u << 10;
struct Stack { void* base; size_t size; double freed; bool busy; };
static Stack s_stacks[512]; static int s_count;
static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;
struct Start { void* (*fn)(void*); void* arg; int slot; };
static long s_started;   // threads started so far
static double now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void leave(void* p) { prof_leave((int)(intptr_t)p); }
static void done(void* p) { int i = (int)(intptr_t)p; if (i < 0) return; pthread_mutex_lock(&s_mu); s_stacks[i].busy = false; s_stacks[i].freed = now(); pthread_mutex_unlock(&s_mu); }
void crash_stack();
static void* tramp(void* p) { ms_tls_fresh(); crash_stack(); if (s_pin) pin(scePthreadSelf(), s_mask[0], 0); Start s = *(Start*)p; free(p); void* r; int pk = prof_enter((void*)s.fn); pthread_cleanup_push(leave, (void*)(intptr_t)pk); pthread_cleanup_push(done, (void*)(intptr_t)s.slot); r = s.fn(s.arg); pthread_cleanup_pop(1); pthread_cleanup_pop(1); return r; }
static int take(size_t size) {
    pthread_mutex_lock(&s_mu); double t = now(); int got = -1;
    // an exiting thread is still on its stack when done() runs, so it is reused only a quarter of a second later
    for (int i = 0; i < s_count; i++) if (!s_stacks[i].busy && s_stacks[i].size == size && t - s_stacks[i].freed > 0.25) { got = i; break; }
    if (got < 0 && s_count < 512) {
        void *base = 0, *view = 0; ps5_shm shm; size_t span = size + GUARD;   // the guard stays reserved and unmapped
        if (!ps5_vrange_reserve(span, (void*)0x3000000000ull, 0x10000, &base)) {
            if (!ps5_shm_create(size, &shm)) {
                if (!ps5_shm_map(&shm, 0, size, (char*)base + GUARD, PS5_SHM_READ | PS5_SHM_WRITE, PS5_SHM_FIXED, &view)) { got = s_count++; s_stacks[got].base = view; s_stacks[got].size = size; }
                else ps5_shm_destroy(&shm);
            }
            if (got < 0) ps5_vrange_release(base, span);
        }
    }
    if (got >= 0) s_stacks[got].busy = true;
    pthread_mutex_unlock(&s_mu); return got;
}
// ---- big blocks. malloc takes its memory from the same 448 MB, so the link step sends the game's and the toolkit's allocations through here, and
// those of 4 MB and more come from direct memory. A big block starts on a 64 KB boundary, which is how free() tells which pointers to look up.
struct Big { void* base; size_t size; ps5_shm shm; };
static Big s_big[2048]; static int s_bign; static size_t s_bigsum; static pthread_mutex_t s_bigmu = PTHREAD_MUTEX_INITIALIZER;
static const size_t BIG = 4u << 20;
static void* big_get(size_t n) {
    void *base = 0, *view = 0; ps5_shm shm; const size_t span = (n + 0xFFFFu) & ~(size_t)0xFFFFu;
    if (ps5_vrange_reserve(span, (void*)0x3800000000ull, 0x10000, &base)) return 0;
    if (ps5_shm_create(span, &shm)) { ps5_vrange_release(base, span); return 0; }
    if (ps5_shm_map(&shm, 0, span, base, PS5_SHM_READ | PS5_SHM_WRITE, PS5_SHM_FIXED, &view)) { ps5_shm_destroy(&shm); ps5_vrange_release(base, span); return 0; }
    pthread_mutex_lock(&s_bigmu); int i = 0; while (i < s_bign && s_big[i].base) i++;
    const bool room = i < 2048; if (room) { if (i == s_bign) s_bign++; s_big[i].base = view; s_big[i].size = span; s_big[i].shm = shm; s_bigsum += span; } const size_t sum = s_bigsum; pthread_mutex_unlock(&s_bigmu);
    if (!room) { ps5_shm_unmap(view, span, 0); ps5_shm_destroy(&shm); return 0; }
    static size_t said; if (sum > said + (32u << 20)) { said = sum; fprintf(stderr, "[ps5 host] big blocks: %zu MB in direct memory\n", sum >> 20); }
    memset(view, 0, span); return view; }
static size_t big_size(void* p, bool drop) {
    if (!p || ((uintptr_t)p & 0xFFFFu)) return 0; Big b = {0, 0, {}}; pthread_mutex_lock(&s_bigmu);
    for (int i = 0; i < s_bign; i++) if (s_big[i].base == p) { b = s_big[i]; if (drop) { s_big[i].base = 0; s_bigsum -= b.size; } break; }
    pthread_mutex_unlock(&s_bigmu); if (b.base && drop) { ps5_shm_unmap(p, b.size, 0); ps5_shm_destroy(&b.shm); } return b.size; }
extern "C" void* ap_malloc(size_t n) { if (n >= BIG) if (void* p = big_get(n)) return p; return malloc(n); }
extern "C" void* ap_calloc(size_t a, size_t b) { size_t n; if (__builtin_mul_overflow(a, b, &n)) return 0; if (n >= BIG) if (void* p = big_get(n)) return p; return calloc(a, b); }
extern "C" void ap_free(void* p) { if (!big_size(p, true)) free(p); }
extern "C" void* ap_realloc(void* p, size_t n) {
    const size_t was = big_size(p, false); if (!was && (n < BIG || !p)) return p ? realloc(p, n) : ap_malloc(n);
    if (was && n <= was && n >= BIG) return p;
    if (!was) { void* q = realloc(p, n); if (!q) return 0; void* v = big_get(n); if (!v) return q; memcpy(v, q, n); free(q); return v; }   // the old size isn't known: let the library grow it, then move it out
    if (!n) { ap_free(p); return 0; } void* q = ap_malloc(n); if (!q) return 0; memcpy(q, p, was < n ? was : n); ap_free(p); return q; }
// every other thread (graphics driver, C++ library, this file's own): the link step renames the platform library's version to ps5plat_pthread_create
extern "C" int ps5plat_pthread_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
static void* tramp_lib(void* p) { ms_tls_fresh(); if (s_pin) pin(scePthreadSelf(), s_mask[0], 0); Start s = *(Start*)p; free(p); return s.fn(s.arg); }
extern "C" int __wrap_pthread_create(pthread_t* th, const pthread_attr_t* attr, void* (*fn)(void*), void* arg) {
    Start* s = (Start*)malloc(sizeof *s); if (!s) return EAGAIN; s->fn = fn; s->arg = arg; s->slot = -1; int r = ps5plat_pthread_create(th, attr, tramp_lib, s); if (r) free(s); return r; }
extern "C" int ms_pthread_create(pthread_t* th, const pthread_attr_t* attr, void* (*fn)(void*), void* arg) {
    size_t want = 0; int det = PTHREAD_CREATE_JOINABLE; __atomic_add_fetch(&s_started, 1, __ATOMIC_RELAXED);
    if (attr) { pthread_attr_getstacksize(attr, &want); pthread_attr_getdetachstate(attr, &det); }
    if (want < (2u << 20)) { Start* s = (Start*)malloc(sizeof *s); if (!s) return pthread_create(th, attr, fn, arg); s->fn = fn; s->arg = arg; s->slot = -1; int r = pthread_create(th, attr, tramp, s); if (r) free(s); return r; }   // the platform library gives these 2 MiB of direct memory
    if (want > MAX_STACK) want = MAX_STACK; want = (want + 0xFFFF) & ~(size_t)0xFFFF;
    int slot = take(want); if (slot < 0) { fprintf(stderr, "[ps5 host] no direct-memory stack of %zu KB\n", want >> 10); return pthread_create(th, attr, fn, arg); }
    Start* s = (Start*)malloc(sizeof *s); if (!s) { done((void*)(intptr_t)slot); return EAGAIN; }
    s->fn = fn; s->arg = arg; s->slot = slot;
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstack(&a, s_stacks[slot].base, want); pthread_attr_setdetachstate(&a, det);
    int r = pthread_create(th, &a, tramp, s); pthread_attr_destroy(&a);
    if (r) { free(s); done((void*)(intptr_t)slot); fprintf(stderr, "[ps5 host] pthread_create: %d\n", r); }
    return r;
}
// ---- functions no PS5 module provides
extern "C" FILE* ms_tmpfile() __asm__("tmpfile");   // encrypted save-data files are unpacked into one
extern "C" FILE* ms_tmpfile() { static int n; char p[64]; snprintf(p, sizeof p, "/app0/ms-tmp-%d", __atomic_add_fetch(&n, 1, __ATOMIC_RELAXED)); FILE* f = fopen(p, "w+b"); if (f) unlink(p); return f; }
extern "C" void* ms_sbrk(intptr_t) __asm__("sbrk");
extern "C" void* ms_sbrk(intptr_t) { return (void*)-1; }
extern "C" time_t ms_timegm(struct tm*) __asm__("timegm");
extern "C" time_t ms_timegm(struct tm* t) {          // days from civil date (proleptic Gregorian)
    long y = t->tm_year + 1900L, m = t->tm_mon + 1; y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)t->tm_mday - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (era * 146097L + (long)doe - 719468L) * 86400L + t->tm_hour * 3600L + t->tm_min * 60L + t->tm_sec; }
extern "C" int ms_isatty(int) { return 0; }
extern "C" long ms_pathconf(const char*, int) { errno = EINVAL; return -1; }
// _setjmp/_longjmp: the callee-saved registers and floating-point control words; no signal mask. 72 bytes of jmp_buf's 96.
__asm__(".text\n.globl _setjmp\n.type _setjmp,@function\n_setjmp:\n mov (%rsp),%rdx\n mov %rdx,(%rdi)\n mov %rbx,8(%rdi)\n mov %rsp,16(%rdi)\n mov %rbp,24(%rdi)\n mov %r12,32(%rdi)\n mov %r13,40(%rdi)\n mov %r14,48(%rdi)\n mov %r15,56(%rdi)\n fnstcw 64(%rdi)\n stmxcsr 68(%rdi)\n xor %eax,%eax\n ret\n.size _setjmp,.-_setjmp\n"
        ".globl _longjmp\n.type _longjmp,@function\n_longjmp:\n mov %esi,%eax\n test %eax,%eax\n jne 1f\n inc %eax\n1: mov (%rdi),%rdx\n mov 8(%rdi),%rbx\n mov 16(%rdi),%rsp\n mov 24(%rdi),%rbp\n mov 32(%rdi),%r12\n mov 40(%rdi),%r13\n mov 48(%rdi),%r14\n mov 56(%rdi),%r15\n fldcw 64(%rdi)\n ldmxcsr 68(%rdi)\n mov %rdx,(%rsp)\n ret\n.size _longjmp,.-_longjmp\n");
// ---- log limit and optional time limit
static const char* LOG = "/app0/ms-log.txt"; static int s_limit;
// every 10 s: how long the console's short sleeps, yields and thread starts really take, and how many threads were started
static void* nothing(void* t) { *(double*)t = now(); return 0; }
static void* probe(void*) {
    for (;;) { double a = 0, am = 0, b = 0, bm = 0, y = 0, c = 0, cm = 0;
        for (int i = 0; i < 20; i++) { timespec d = {0, 1000000}; double t = now(); nanosleep(&d, 0); t = now() - t; a += t; if (t > am) am = t;
            d.tv_nsec = 30000; t = now(); nanosleep(&d, 0); t = now() - t; b += t; if (t > bm) bm = t;
            t = now(); sched_yield(); y += now() - t; }
        for (int i = 0; i < 3; i++) { pthread_t h; double in = 0, t = now(); if (pthread_create(&h, 0, nothing, &in)) { cm = -1; break; } pthread_join(h, 0); t = in - t; c += t; if (t > cm) cm = t; }
        size_t flex = 0; sceKernelAvailableFlexibleMemorySize(&flex);
        fprintf(stderr, "[probe] sleep 1 ms: %.2f ms (max %.2f), sleep 30 us: %.0f us (max %.0f), yield %.1f us, thread start %.0f us (max %.0f), threads started %ld, stacks %d, flexible memory free %zu MB\n",
            a * 50, am * 1e3, b * 5e4, bm * 1e6, y * 5e4, c / 3 * 1e6, cm * 1e6, __atomic_load_n(&s_started, __ATOMIC_RELAXED), s_count, flex >> 20);
        { const uint8_t* g = (const uint8_t*)0x1000000000ull; char o[300]; int w = 0; for (unsigned r = 0; g && r < 16; r++) { int k = 0; for (unsigned i = 0; i < 128; i++) { uint64_t z = 0; if (!sceKernelGetPhysPageSize(g + ((uint64_t)r << 28) + ((uint64_t)i << 21), &z) && z >= 0x200000) k++; } w += snprintf(o + w, sizeof o - w, " %d", k); }
          if (g) fprintf(stderr, "[pages] of the game's memory in 2 MB pages, for each 256 MB (128 is all):%s\n", o); }
        sleep(10); }
    return 0;
}
// MS_PGO=<start>,<end>,<every>  a training build's counters: cleared at <start> s, written to /app0/pgo.bin from <end> s on (sizes, then the three sections)
extern "C" { extern char __start___llvm_prf_cnts[] __attribute__((weak)), __stop___llvm_prf_cnts[] __attribute__((weak)), __start___llvm_prf_data[] __attribute__((weak)), __stop___llvm_prf_data[] __attribute__((weak)), __start___llvm_prf_names[] __attribute__((weak)), __stop___llvm_prf_names[] __attribute__((weak)); extern uint64_t __llvm_profile_raw_version __attribute__((weak)); __attribute__((weak)) int __llvm_profile_runtime; }
static void pgo_tick(double t) {
    static int st = -1, a, b; if (st < 0) { const char* e = getenv("MS_PGO"); st = e && __start___llvm_prf_cnts && sscanf(e, "%d,%d", &a, &b) == 2 ? 1 : 0; if (e) fprintf(stderr, "[pgo] %s\n", st ? "training build" : "nothing to record"); }
    if (st == 1 && t >= a) { memset(__start___llvm_prf_cnts, 0, __stop___llvm_prf_cnts - __start___llvm_prf_cnts); st = 2; fprintf(stderr, "[pgo] recording\n"); }
    if (st == 2 && t >= b) { st = 0; if (FILE* f = fopen("/app0/pgo.bin", "wb")) { uint64_t h[8] = {&__llvm_profile_raw_version ? __llvm_profile_raw_version : 0, (uint64_t)(__stop___llvm_prf_data - __start___llvm_prf_data), (uint64_t)(__stop___llvm_prf_cnts - __start___llvm_prf_cnts), (uint64_t)(__stop___llvm_prf_names - __start___llvm_prf_names), (uint64_t)__start___llvm_prf_data, (uint64_t)__start___llvm_prf_cnts, (uint64_t)__start___llvm_prf_names, 0};
        size_t n = fwrite(h, 1, sizeof h, f); n += fwrite(__start___llvm_prf_data, 1, h[1], f); n += fwrite(__start___llvm_prf_cnts, 1, h[2], f); n += fwrite(__start___llvm_prf_names, 1, h[3], f); fclose(f); fprintf(stderr, "[pgo] written %zu bytes\n", n); } }
}
// MS_TROPHY_TEST=<number>: unlocks that trophy once the game has set its trophies up, to see the message and the saved file. Use it with another PS3_GAMEDATA_ROOT, or it lands in the player's own list
extern "C" int sceNpTrophyUnlockTrophy(int context, int handle, int trophy, int* platinum);
static void trophy_test() { static const char* w = getenv("MS_TROPHY_TEST"); if (!w) return; const int rc = sceNpTrophyUnlockTrophy(1, 1, atoi(w), nullptr); if (rc) return; fprintf(stderr, "[trophies] test unlock of %s done\n", w); w = nullptr; }
extern "C" unsigned fw_mp3_frames, fw_mp3_loud;
static void* watch(void*) {
    double t0 = now(); bool cut = false;
    double last = t0, used = 0; int tick = 0;
    for (;;) { sleep(1); fflush(stdout); fflush(stderr); struct stat st; if (tick >= 3 && tick < 30) hide_splash("timer");
        if (s_pin && tick == 20) { if (s_role[1]) pin(s_role[1], s_mask[1], "main thread"); if (s_role[3]) pin(s_role[3], s_mask[3], "drawing thread"); if (s_role[4] && s_mask[4]) pin(s_role[4], s_mask[4], "recorder"); }
        if (tick == 20) if (const char* w = getenv("MS_PINW")) { char* q = (char*)w; for (int i = 0; i < 6 && *q; i++) { uint64_t m = strtoull(q, &q, 16); if (*q == ',') q++; if (m && s_worker[i]) pin(s_worker[i], m, "job worker"); } }
        if (++tick % 10 == 0) { rusage u; if (!getrusage(RUSAGE_SELF, &u)) { double c = u.ru_utime.tv_sec + u.ru_stime.tv_sec + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-6, t = now();
            fprintf(stderr, "[ps5 host] cpu use %.2f cores\n", (c - used) / (t - last)); used = c; last = t; }
            static unsigned music; if (fw_mp3_frames != music) { fprintf(stderr, "[mp3] %u frames of music, loudest point %u of 32768\n", fw_mp3_frames - music, fw_mp3_loud); music = fw_mp3_frames; fw_mp3_loud = 0; } }
        if (!cut && !stat(LOG, &st) && st.st_size > (48 << 20)) { fprintf(stderr, "[ps5 host] log limit reached\n"); freopen("/dev/null", "w", stderr); freopen("/dev/null", "w", stdout); cut = true; }
        pgo_tick(now() - t0);
        if (tick > 20) trophy_test();
        if (s_limit && now() - t0 > s_limit) { fprintf(stderr, "[ps5 host] time limit %d s reached, closing\n", s_limit); fflush(stderr); _exit(0); } }
    return 0;
}
// how much a busy neighbour slows core 0 down: about 2x on the other half of the same core, 1x elsewhere
struct Spin { int core; volatile int* go; double t; };
__attribute__((noinline)) static uint64_t burn(long n) { uint64_t a = 3, b = 5, c = 7, d = 9; for (long i = 0; i < n; i++) { a = a * 0x9E3779B97F4A7C15ull + 1; b = b * 0x9E3779B97F4A7C15ull + 1; c = c * 0x9E3779B97F4A7C15ull + 1; d = d * 0x9E3779B97F4A7C15ull + 1; } return a ^ b ^ c ^ d; }
static volatile uint64_t s_sink;
static void* spinner(void* p) { Spin* s = (Spin*)p; scePthreadSetaffinity(scePthreadSelf(), 1ull << s->core); while (!*s->go) s_sink = burn(2000); return 0; }
static void* timer(void* p) { Spin* s = (Spin*)p; scePthreadSetaffinity(scePthreadSelf(), 1); usleep(500); double best = 1; for (int i = 0; i < 4; i++) { double t = now(); s_sink = burn(3000000); t = now() - t; if (t < best) best = t; } s->t = best; return 0; }
static void cores_setup() {
    const char* e = getenv("MS_PIN"); if (e && !strcmp(e, "0")) { fprintf(stderr, "[cores] not assigned\n"); return; }
    for (int c = 0; c < 13; c += 4) { uint64_t was = 0, is = 0; void* me = scePthreadSelf(); int g0 = scePthreadGetaffinity(me, &was), rc = scePthreadSetaffinity(me, 1ull << c); usleep(300); int g1 = scePthreadGetaffinity(me, &is), on = sceKernelGetCurrentCpu(); int back = scePthreadSetaffinity(me, !g0 && was ? was : 0x1FFF);
        fprintf(stderr, "[cores] try core %d: was %llx (0x%08X), set 0x%08X, now %llx (0x%08X), running on %d, back 0x%08X\n", c, (unsigned long long)was, (unsigned)g0, (unsigned)rc, (unsigned long long)is, (unsigned)g1, on, (unsigned)back); }
    double alone = 0; char b[256]; int n = 0, twin = -1; double top = 0, next = 0;
    for (int c = 0; c < 13; c++) { volatile int go = 0; Spin s = {c, &go, 0}, q = {0, &go, 0}; pthread_t a, t; if (c && pthread_create(&a, 0, spinner, &s)) return; if (pthread_create(&t, 0, timer, &q)) { go = 1; if (c) pthread_join(a, 0); return; } pthread_join(t, 0); go = 1; if (c) pthread_join(a, 0);
        if (!c) alone = q.t; else { double x = q.t / alone; n += snprintf(b + n, sizeof b - n, " %d:%.2f", c, x); if (x > top) { next = top; top = x; twin = c; } else if (x > next) next = x; } }
    fprintf(stderr, "[cores] core 0 slowed down by a busy core:%s\n", b);
    unsigned long long m[5] = {0}; if (e && sscanf(e, "%llx,%llx,%llx,%llx,%llx", &m[1], &m[2], &m[3], &m[0], &m[4]) >= 4) for (int i = 0; i < 5; i++) s_mask[i] = m[i];
    else if (twin == 1 && top > 1.15 && next < 1.1) { s_mask[1] = 1; s_mask[2] = 4; s_mask[3] = 0x10; s_mask[0] = 0x1FE0; const char* mt = getenv("MS_MT"); if (mt && *mt == '1') { s_mask[4] = 0x40; s_mask[0] = 0x1FA0; } }
    else { fprintf(stderr, "[cores] not the expected layout, not assigned\n"); return; }
    s_pin = true;
}
extern "C" void ps5_wake_main(void);
extern "C" { __attribute__((visibility("hidden"))) void* ps5_hot_tp; __attribute__((visibility("hidden"))) uint64_t ps5_hot_ticks; __attribute__((visibility("hidden"))) uint64_t ps5_bar_ticks; __attribute__((visibility("hidden"))) double ps5_us_per_tick; }      // ps5_hot.h
static void hot_start();
static void* game(void*) { ms_thread_role(1); hot_start(); ps5_wake_main(); static char a0[] = "rift", a1[] = "/app0/disc"; static char* av[] = {a0, a1, 0}; int r = ms_game_main(2, av); fprintf(stderr, "[ps5 host] game returned %d\n", r); fflush(stderr); exit(r); }
// ---- how much of the console's direct memory is left, and the largest piece of it (the graphics driver's pictures live there)
extern "C" size_t sceKernelGetDirectMemorySize(); extern "C" int sceKernelAvailableDirectMemorySize(int64_t, int64_t, size_t, int64_t*, size_t*);
extern "C" unsigned long long ms_direct_free(unsigned long long* largest) {
    const int64_t end = (int64_t)sceKernelGetDirectMemorySize(); int64_t from = 0; unsigned long long all = 0; *largest = 0; bool any = false;
    for (int k = 0; k < 64 && from < end; k++) { int64_t at = -1; size_t n = 0; if (sceKernelAvailableDirectMemorySize(from, end, 0x10000, &at, &n) || !n) break;
        any = true; all += n; if (n > *largest) *largest = n; if (at < 0) break; from = at + (int64_t)n; }
    if (!any) *largest = all = ~0ull;      // the call told nothing: don't act on it
    return all;
}
// ---- the disc's files are added by the player (setup.py); without them the game would only crash
struct Note { char head[45]; char text[3075]; };
extern "C" int sceKernelSendNotificationRequest(int, Note*, size_t, int);
static void files_check() {
    static const struct { const char* path; long long size; } need[] = {   // size 0: any
        {"/app0/disc/PS3_GAME/PARAM.SFO", 0}, {"/app0/disc/PS3_GAME/USRDIR/EBOOT.elf", 19047304}, {"/app0/disc/PS3_GAME/USRDIR/ms2.psarc", 4811608561},
        {"/app0/disc/PS3_GAME/USRDIR/gui/fonts/kab_plain.ttf", 0}, {"/app0/dev_flash/sys/external/flashMP3.pic", 0}, {"/app0/dev_flash/data/font/SCE-PS3-RD-R-LATIN.TTF", 0} };
    for (auto& n : need) { struct stat st; const bool there = !stat(n.path, &st); if (there && (!n.size || st.st_size == n.size)) continue;
        static Note m; snprintf(m.text, sizeof m.text, there ? "MotorStorm Pacific Rift: %s isn't complete. Copy it to the PS5 again." : "MotorStorm Pacific Rift: %s is missing. Run setup.py on a PC with your own copy of the game, then copy the folder again.", n.path + 6);
        const int rc = sceKernelSendNotificationRequest(0, &m, sizeof m, 0); fprintf(stderr, "[ps5 host] %s (notice 0x%08X)\n", m.text, rc); fflush(stderr); hide_splash("files missing"); sleep(6); _exit(0); }
}
// ---- MS_FAULT_TEST=1: may an app catch writes to memory it made read-only? (texture write tracking needs it) and does the all-cores barrier's mprotect cost much
static uint8_t* s_ft; static volatile int s_fthits;
static void ft_handler(int, siginfo_t* si, void*) { uint8_t* a = (uint8_t*)si->si_addr; if (s_ft && a >= s_ft && a < s_ft + 0x10000) { s_fthits++; mprotect((void*)((uintptr_t)a & ~(uintptr_t)0x3FFF), 0x4000, PROT_READ | PROT_WRITE); return; } _exit(9); }
static void fault_test() {
    s_ft = (uint8_t*)big_get(0x10000); if (!s_ft) return; struct sigaction sa, was; memset(&sa, 0, sizeof sa); sa.sa_sigaction = ft_handler; sa.sa_flags = SA_SIGINFO | SA_RESTART; sigemptyset(&sa.sa_mask);
    const int r = sigaction(SIGSEGV, &sa, &was), rb = sigaction(SIGBUS, &sa, 0); const int m = mprotect(s_ft, 0x10000, PROT_READ); fprintf(stderr, "[fault test] sigaction %d %d, mprotect %d (errno %d)\n", r, rb, m, errno); fflush(stderr);
    if (!r && !m) { for (int i = 0; i < 4; i++) ((volatile uint8_t*)s_ft)[i * 0x4000 + 5] = 1; fprintf(stderr, "[fault test] %d of 4 writes caught\n", s_fthits);
        double t = now(); for (int i = 0; i < 1000; i++) { mprotect(s_ft, 0x4000, PROT_READ); ((volatile uint8_t*)s_ft)[7] = 2; } t = now() - t; fprintf(stderr, "[fault test] protect + caught write: %.2f us\n", t * 1e3);
        t = now(); for (int i = 0; i < 1000; i++) { mprotect(s_ft, 0x4000, PROT_READ | PROT_WRITE); ((volatile uint8_t*)s_ft)[7] = 2; mprotect(s_ft, 0x4000, PROT_READ); } t = now() - t; fprintf(stderr, "[fault test] barrier: %.2f us\n", t * 1e3); }
    sigaction(SIGSEGV, &was, 0); fflush(stderr); ap_free(s_ft); }
// ---- a crash leaves its place in the log: signal, address, registers, and the code addresses on the stack (as offsets from ms_game_main; crash.py names them)
static uint8_t s_alt[160][32768] __attribute__((aligned(16))); static int s_altn;
void crash_stack() { int i = __atomic_fetch_add(&s_altn, 1, __ATOMIC_RELAXED); if (i >= 160) return; stack_t st; memset(&st, 0, sizeof st); st.ss_sp = (decltype(st.ss_sp))s_alt[i]; st.ss_size = sizeof s_alt[i]; sigaltstack(&st, 0); }
// the parts of the PS3's 4 GB that get memory only when touched (ps5_guest_arena.h): 2 MB, zeroed, mapped over the reservation
extern "C" { uint8_t* ps5_arena_base; int ps5_arena_fault(void* address) {
    static uint8_t st[2048]; const uintptr_t b = (uintptr_t)ps5_arena_base, a = (uintptr_t)address; if (!b || a < b || a - b >= (1ull << 32)) return 0;
    const unsigned i = (unsigned)((a - b) >> 21); if (i < 0x380 || (i >= 0x600 && i < 0x700)) return 0;      // those have had memory from the start: a real fault
    uint8_t want = 0; if (!__atomic_compare_exchange_n(&st[i], &want, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) { if (want == 3) return 0; for (int k = 0; k < 100000; k++) { const uint8_t s = __atomic_load_n(&st[i], __ATOMIC_ACQUIRE); if (s == 2) return 1; if (s == 3) return 0; usleep(10); } return 0; }
    struct ps5_shm m; void* v = 0; int r = ps5_shm_create(2u << 20, &m); if (!r) r = ps5_shm_map(&m, 0, 2u << 20, (void*)(b + ((uintptr_t)i << 21)), PS5_SHM_READ | PS5_SHM_WRITE, PS5_SHM_FIXED, &v); if (!r) memset(v, 0, 2u << 20);
    char l[120]; const int n = snprintf(l, sizeof l, "[ps5 arena] %08X touched: 2 MB more (0x%08x)\n", (unsigned)(a - b), (unsigned)r); static int said; if (__atomic_fetch_add(&said, 1, __ATOMIC_RELAXED) < 40) write(2, l, n);
    __atomic_store_n(&st[i], r ? 3 : 2, __ATOMIC_RELEASE); return !r; } }
static void crash_handler(int sig, siginfo_t* si, void* u) {
    if ((sig == SIGSEGV || sig == SIGBUS) && si && ps5_arena_fault(si->si_addr)) return;
    static int once; if (__atomic_exchange_n(&once, 1, __ATOMIC_ACQ_REL)) { for (;;) sleep(1); }
    const mcontext_t& m = ((ucontext_t*)u)->uc_mcontext; const int64_t ref = (int64_t)(uintptr_t)&ms_game_main; char b[1600];
    int n = snprintf(b, sizeof b, "[crash] signal %d code %d address %p, at %lld, sp %llx bp %llx\n[crash] ax %llx bx %llx cx %llx dx %llx si %llx di %llx r8 %llx r9 %llx r10 %llx r11 %llx r12 %llx r13 %llx r14 %llx r15 %llx\n", sig, si ? si->si_code : 0, si ? (void*)si->si_addr : 0, (long long)(m.mc_rip - ref), (unsigned long long)m.mc_rsp, (unsigned long long)m.mc_rbp,
        (unsigned long long)m.mc_rax, (unsigned long long)m.mc_rbx, (unsigned long long)m.mc_rcx, (unsigned long long)m.mc_rdx, (unsigned long long)m.mc_rsi, (unsigned long long)m.mc_rdi, (unsigned long long)m.mc_r8, (unsigned long long)m.mc_r9, (unsigned long long)m.mc_r10, (unsigned long long)m.mc_r11, (unsigned long long)m.mc_r12, (unsigned long long)m.mc_r13, (unsigned long long)m.mc_r14, (unsigned long long)m.mc_r15);
    int fd = open("/app0/crash.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666); if (fd >= 0) { write(fd, b, n); fsync(fd); }
    n = snprintf(b, sizeof b, "[crash] stack:"); const uint64_t* s = (const uint64_t*)(m.mc_rsp & ~7ull); int k = 0; for (int i = 0; i < 500 && k < 60; i++) { const int64_t d = (int64_t)s[i] - ref; if (d > -(240ll << 20) && d < (240ll << 20)) { n += snprintf(b + n, sizeof b - n, " %lld", (long long)d); k++; if (n > 1500) break; } } b[n++] = '\n';
    if (fd >= 0) { write(fd, b, n); fsync(fd); close(fd); } _exit(11);
}
static void crash_init() { crash_stack(); struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = crash_handler; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&sa.sa_mask); static const int S[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP, SIGSYS}; int bad = 0; for (int s : S) bad += sigaction(s, &sa, 0) != 0; unlink("/app0/crash.txt"); fprintf(stderr, "[crash] reporter on, %d refused\n", bad); }
// ---- MS_ARENA_SCAN=<s>: how much of the 4 GB reserved for the PS3's memory holds anything, s seconds in: 2 MB blocks with a non-zero byte, per 256 MB
static void* arena_scan(void* p) {
    sleep((unsigned)(intptr_t)p); const uint64_t* g = (const uint64_t*)0x1000000000ull; char o[400]; int w = 0, all = 0;
    for (unsigned r = 0; r < 16; r++) { if (r == 13 || (r > 6 && r != 12)) { if (r == 13) w += snprintf(o + w, sizeof o - w, " D:not read"); continue; } int k = 0; for (unsigned i = 0; i < 128; i++) { const uint64_t* q = g + ((size_t)(r * 128 + i) << 18); bool any = false; for (unsigned n = 0; n < (1u << 18) && !any; n += 8) any = q[n] | q[n + 1] | q[n + 2] | q[n + 3] | q[n + 4] | q[n + 5] | q[n + 6] | q[n + 7]; k += any; } all += k; w += snprintf(o + w, sizeof o - w, " %X:%d", r, k); }
    fprintf(stderr, "[arena] %d MB of 4096 used; 2 MB blocks per 256 MB:%s\n", all * 2, o); fflush(stderr); return 0; }
extern "C" { volatile uint32_t g_fi_pic; float g_ms_scale; }
// The graphics driver's hand-over of a command stream to the console (radv_ps5_submit, replaced with --wrap in linkuse.sh). Sony's call goes through the
// whole stream while the caller waits, 1-2 ms each. MS_SUBMIT=1 (as is): calls are made in order by a thread of their own; 2: also without writing the
// cache back first (that memory is coherent); 0: by the caller, as in the driver. The driver learns of completion from the marker in the stream itself.
extern "C" { struct agc_desc { void* words; uint32_t count; uint8_t flag, pad[3]; }; int32_t sceAgcDriverSubmitDcb(agc_desc*); int32_t sceAgcSuspendPoint(void); void radv_ps5_cpu_flush(const void*, size_t); }
// Every picture handed to the screen (sceVideoOutSubmitFlip, --wrap in linkuse.sh): one goes out at each refresh, 59.94 a second; the refreshes that had to repeat
// the last picture are counted. MS_FLIPLOG=1: a line every 5 s.
extern "C" int32_t __real_sceVideoOutSubmitFlip(int32_t, int32_t, uint32_t, int64_t);
// Reading the clock is a system call on the console, 0.95 us each, and the port does it several times a draw. The processor's counter instead (--wrap in linkuse.sh),
// kept on the system's clock: twice a second the rate is set so that both agree again half a second later, so it never jumps and never runs backwards.
// MS_CLOCK=0: the system call.
extern "C" int __real_clock_gettime(clockid_t, struct timespec*);
static struct { std::atomic<uint32_t> seq; uint64_t tsc, ns; double rate; std::atomic<uint64_t> next; std::atomic<int> busy, state; } g_ck;
static uint64_t ck_sys() { timespec q; __real_clock_gettime(CLOCK_MONOTONIC, &q); return q.tv_sec * 1000000000ull + q.tv_nsec; }
static void ck_pair(uint64_t& c, uint64_t& n) { uint64_t best = ~0ull; for (int i = 0; i < 5; i++) { const uint64_t a = __builtin_ia32_rdtsc(), s = ck_sys(), b = __builtin_ia32_rdtsc(); if (b - a < best) { best = b - a; c = a + (b - a) / 2; n = s; } } }
static uint64_t ck_at(uint64_t c) { for (;;) { const uint32_t s = g_ck.seq.load(std::memory_order_acquire); const uint64_t t = g_ck.tsc, n = g_ck.ns; const double r = g_ck.rate; std::atomic_thread_fence(std::memory_order_acquire);
    if (!(s & 1) && s == g_ck.seq.load(std::memory_order_relaxed)) return n + (c > t ? (uint64_t)((double)(c - t) * r) : 0); } }
static void ck_set(uint64_t c, uint64_t n, double r) { g_ck.seq.fetch_add(1, std::memory_order_acq_rel); g_ck.tsc = c; g_ck.ns = n; g_ck.rate = r; g_ck.seq.fetch_add(1, std::memory_order_release); }
static uint64_t g_ck_c0, g_ck_n0;
static void ck_start() {      // before any other thread
    const char* e = getenv("MS_CLOCK"); if (e && e[0] == '0') { g_ck.state = 2; return; }
    ck_pair(g_ck_c0, g_ck_n0); usleep(50000); uint64_t c, n; ck_pair(c, n); const double r = (double)(n - g_ck_n0) / (double)(c - g_ck_c0);
    ck_set(c, n, r); g_ck.next = c + (uint64_t)(0.5e9 / r); g_ck.state = 1; fprintf(stderr, "[clock] the processor's counter at %.3f MHz\n", 1000.0 / r); }
static void ck_sync(uint64_t c0) {
    int z = 0; if (!g_ck.busy.compare_exchange_strong(z, 1)) return;
    if (c0 >= g_ck.next.load()) {
        uint64_t c, n; ck_pair(c, n); const uint64_t mine = ck_at(c); const double real = (double)(n - g_ck_n0) / (double)(c - g_ck_c0), off = (double)(int64_t)(n - mine);
        double r = real * (1.0 + off / 0.5e9); if (r < real * 0.99) r = real * 0.99; if (r > real * 1.01) r = real * 1.01;
        static double worst; static unsigned k; if (k > 2 && (off < 0 ? -off : off) > worst) worst = off < 0 ? -off : off; if (++k == 20 || k % 240 == 0) fprintf(stderr, "[clock] at most %.1f us off the system's\n", worst / 1e3);
        ck_set(c, mine, r); g_ck.next = c + (uint64_t)(0.5e9 / real); }
    g_ck.busy = 0; }
extern "C" __attribute__((visibility("hidden"))) int __wrap_clock_gettime(clockid_t id, struct timespec* t) {
    if (id != CLOCK_MONOTONIC || g_ck.state.load(std::memory_order_relaxed) != 1) return __real_clock_gettime(id, t);
    const uint64_t c = __builtin_ia32_rdtsc(); if (c >= g_ck.next.load(std::memory_order_relaxed)) ck_sync(c);
    const uint64_t n = ck_at(c); t->tv_sec = n / 1000000000ull; t->tv_nsec = n % 1000000000ull; return 0; }
static void hot_start() {      // on the main thread; the pinned core is what makes this safe
    const char* e = getenv("MS_HOTSPIN_US"); const double us = e ? atof(e) : 0; if (g_ck.rate <= 0) return; void* p; __asm__("movq %%fs:0x10,%0" : "=r"(p)); if (p != (void*)pthread_self()) return;
    ps5_hot_tp = p; ps5_us_per_tick = g_ck.rate / 1000.0;
    if (us <= 0 || !s_pin) return; ps5_hot_ticks = (uint64_t)(us * 1000.0 / g_ck.rate); fprintf(stderr, "[hot] the main thread stays awake for up to %.0f us a wait\n", us); }
extern "C" float ms_prof_ms(void) { return s_pf ? (float)((prof_now() - s_pt0) * 1000) : 0.0f; }      // the profile's clock
extern "C" { int ms_presents; }      // pictures given to the graphics library for the screen
static pthread_mutex_t g_fl_m = PTHREAD_MUTEX_INITIALIZER; static int64_t g_fl_shown; static uint64_t g_fl_first; static int g_fl_n;
static uint64_t fl_now() { timespec q; clock_gettime(CLOCK_MONOTONIC, &q); return q.tv_sec * 1000000000ull + q.tv_nsec; }
// how many refreshes the pictures already on their way still last
extern "C" float ms_flip_ahead(void) {
    pthread_mutex_lock(&g_fl_m); int p = __atomic_load_n(&ms_presents, __ATOMIC_RELAXED) - g_fl_n; if (p < 0 || p > 5) { g_fl_n += p; p = 0; }
    float s = g_fl_first ? (float)((double)(g_fl_shown + 1) - (double)(fl_now() - g_fl_first) * 59.94 / 1e9) : 0.0f; pthread_mutex_unlock(&g_fl_m); return (s > 0.0f ? s : 0.0f) + (float)p; }
extern "C" int32_t __wrap_sceVideoOutSubmitFlip(int32_t h, int32_t i, uint32_t mode, int64_t a) {
    static int on = -1; static uint64_t t0; static unsigned n, rep[4], w; if (on < 0) on = getenv("MS_FLIPLOG") ? 1 : 0;
    const uint64_t t = fl_now(); pthread_mutex_lock(&g_fl_m); if (!g_fl_first) g_fl_first = t0 = t;
    const int64_t at = (int64_t)((t - g_fl_first) * 59.94 / 1e9); int64_t v = at + 1; if (v <= g_fl_shown) v = g_fl_shown + 1;
    const int64_t miss = v - g_fl_shown - 1; g_fl_shown = v; g_fl_n++; pthread_mutex_unlock(&g_fl_m);
    if (on) { n++; if (n > 1) rep[miss > 3 ? 3 : miss]++;
        if (t - t0 > 5000000000ull) { fprintf(stderr, "[flip] %u: %.1f pictures a second; held one refresh too long %u times, two %u, more %u; queue %lld\n", w++, n * 1e9 / (t - t0), rep[1], rep[2], rep[3], (long long)(v - at)); t0 = t; n = 0; memset(rep, 0, sizeof rep); } }
    return __real_sceVideoOutSubmitFlip(h, i, mode, a); }
static struct { pthread_mutex_t m; pthread_cond_t go, room, kick; struct { uint32_t* w; uint32_t n; } q[256]; unsigned head, tail; int mode; bool kicked; uint64_t ns, words, calls, small_ns, small, t0; } s_sub = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, PTHREAD_COND_INITIALIZER, PTHREAD_COND_INITIALIZER, {}, 0, 0, -1 };
static uint64_t sub_ns() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static void* sub_kick(void*) { for (;;) { pthread_mutex_lock(&s_sub.m); while (!s_sub.kicked) pthread_cond_wait(&s_sub.kick, &s_sub.m); s_sub.kicked = false; pthread_mutex_unlock(&s_sub.m); sceAgcSuspendPoint(); } return 0; }
static int32_t sub_one(uint32_t* w, uint32_t n) {
    if (s_sub.mode < 2) radv_ps5_cpu_flush(w, n * 4u);
    agc_desc d = { w, n }; const uint64_t t = sub_ns(); const int32_t r = sceAgcDriverSubmitDcb(&d); const uint64_t e = sub_ns() - t;
    if (r) fprintf(stderr, "[submit] sceAgcDriverSubmitDcb failed: 0x%08X\n", (unsigned)r);
    pthread_mutex_lock(&s_sub.m); s_sub.kicked = true; pthread_cond_signal(&s_sub.kick);
    if (n < 3000) { s_sub.small++; s_sub.small_ns += e; } else { s_sub.calls++; s_sub.ns += e; s_sub.words += n; }
    if (t - s_sub.t0 > 10000000000ull) { if (s_sub.t0) fprintf(stderr, "[submit] 10 s: %llu big ones, %.2f ms and %llu words each; %llu small ones, %.3f ms each\n", (unsigned long long)s_sub.calls, s_sub.calls ? s_sub.ns / 1e6 / s_sub.calls : 0., (unsigned long long)(s_sub.calls ? s_sub.words / s_sub.calls : 0), (unsigned long long)s_sub.small, s_sub.small ? s_sub.small_ns / 1e6 / s_sub.small : 0.); s_sub.t0 = t; s_sub.calls = s_sub.ns = s_sub.words = s_sub.small = s_sub.small_ns = 0; }
    pthread_mutex_unlock(&s_sub.m); return r; }
static void* sub_thread(void*) { for (;;) { pthread_mutex_lock(&s_sub.m); while (s_sub.head == s_sub.tail) pthread_cond_wait(&s_sub.go, &s_sub.m); auto j = s_sub.q[s_sub.tail & 255]; pthread_mutex_unlock(&s_sub.m); sub_one(j.w, j.n); pthread_mutex_lock(&s_sub.m); s_sub.tail++; pthread_cond_signal(&s_sub.room); pthread_mutex_unlock(&s_sub.m); } return 0; }
extern "C" int32_t __wrap_radv_ps5_submit(uint32_t* words, uint32_t count, volatile uint32_t*, uint32_t) {      // called with the driver's submit lock held
    if (s_sub.mode < 0) { const char* e = getenv("MS_SUBMIT"); s_sub.mode = e ? atoi(e) : 1; pthread_t t; pthread_create(&t, 0, sub_kick, 0); if (s_sub.mode) pthread_create(&t, 0, sub_thread, 0); fprintf(stderr, "[submit] mode %d\n", s_sub.mode); }
    if (!s_sub.mode) return sub_one(words, count);
    pthread_mutex_lock(&s_sub.m); while (s_sub.head - s_sub.tail >= 256) pthread_cond_wait(&s_sub.room, &s_sub.m); s_sub.q[s_sub.head++ & 255] = { words, count }; pthread_cond_signal(&s_sub.go); pthread_mutex_unlock(&s_sub.m); return 0; }
/* MS_SIZE_FIND=<s>: which numbers in the guest's memory move with the size the game draws at (g_fi_pic, width << 16 | height) */
static void* size_find(void* p) {      /* scale_find */
    sleep((unsigned)(intptr_t)p); const uint32_t* g = (const uint32_t*)0x1000000000ull; const unsigned M = 6000000;
    uint32_t* at = (uint32_t*)malloc(M * 4u); uint32_t* v0 = (uint32_t*)malloc(M * 4u); if (!at || !v0) { fprintf(stderr, "[size] no memory\n"); return 0; }
    auto fl = [&](uint32_t i) { const uint32_t a = __builtin_bswap32(g[i]); float x; memcpy(&x, &a, 4); return x; };
    auto okf = [](float x) { return x > 0.2f && x < 1300.f; };
    unsigned n = 0; static uint32_t pg[0x30000]; /* checksum per 4 KB page: only pages that change are looked at */
    for (uint32_t k = 0; k < 0x30000; k++) { const uint64_t* q = (const uint64_t*)(g + k * 1024u); uint64_t h = 0; for (int i = 0; i < 512; i++) h = h * 31 + q[i]; pg[k] = (uint32_t)(h ^ h >> 32); if (!(k & 255)) usleep(100); }
    unsigned cp = 0; for (uint32_t k = 0; k < 0x30000; k++) { const uint64_t* q = (const uint64_t*)(g + k * 1024u); uint64_t h = 0; for (int i = 0; i < 512; i++) h = h * 31 + q[i]; if (!(k & 255)) usleep(100); if (pg[k] == (uint32_t)(h ^ h >> 32)) continue; cp++; for (uint32_t i = k * 1024u; i < (k + 1) * 1024u && n < M; i++) if (okf(fl(i))) { at[n] = i; v0[n++] = g[i]; } }
    fprintf(stderr, "[size] %u pages change, %u numbers\n", cp, n); usleep(700000);
    unsigned m = 0; for (unsigned c = 0; c < n; c++) if (g[at[c]] != v0[c] && okf(fl(at[c]))) at[m++] = at[c]; n = m; fprintf(stderr, "[size] %u of them changed\n", n); usleep(300000);
    if (n > 1000000) n = 1000000;
    struct acc { double x, xx, xy; }; acc* A = (acc*)calloc(n, sizeof(acc)); uint8_t* bad = (uint8_t*)calloc(n, 1); double y = 0, yy = 0; int T = 0; if (!A || !bad) return 0;
    for (; T < 250; T++) { const uint32_t s = g_fi_pic; const double Y = (double)(s >> 16) * (s & 65535) / 1264800.0; y += Y; yy += Y * Y; for (unsigned c = 0; c < n; c++) if (!bad[c]) { const float f = fl(at[c]); if (!okf(f)) { bad[c] = 1; continue; } A[c].x += f; A[c].xx += (double)f * f; A[c].xy += f * Y; } usleep(35000); }
    struct best { double r; unsigned c; } b[40] = {}; const double vy = yy / T - (y / T) * (y / T); fprintf(stderr, "[size] size varied by %.4f\n", vy);
    for (unsigned c = 0; c < n; c++) { if (bad[c]) continue; const double mx = A[c].x / T, vx = A[c].xx / T - mx * mx; if (vx < 1e-9) continue; const double r = fabs((A[c].xy / T - mx * y / T) / sqrt(vx * vy)); for (int k = 0; k < 40; k++) if (r > b[k].r) { memmove(b + k + 1, b + k, sizeof(best) * (39 - k)); b[k] = { r, c }; break; } }
    for (int k = 0; k < 14; k++) { const float m = A[b[k].c].x / T; const uint32_t i = at[b[k].c]; if (!(m > 0.93f && m <= 1.0f && fl(i) <= 1.0f && fl(i + 1) == fl(i))) continue;
        for (uint32_t j = i - 96; j < i + 224; j += 8) { char o[300]; int w = snprintf(o, sizeof o, "[obj] %08X:", j * 4); for (int q = 0; q < 8; q++) { const float f = fl(j + q); const uint32_t u = __builtin_bswap32(g[j + q]); w += fabsf(f) > 1e-4f && fabsf(f) < 1e6f ? snprintf(o + w, sizeof o - w, " %.5g", f) : snprintf(o + w, sizeof o - w, " x%X", u); } fprintf(stderr, "%s\n", o); }
        break; }
    for (int k = 0; k < 40; k++) fprintf(stderr, "[size] %08X r %.4f mean %.4f now %.4f\n", at[b[k].c] * 4, b[k].r, A[b[k].c].x / T, fl(at[b[k].c]));
    fflush(stderr); return 0; }
int main() {
    freopen(LOG, "w", stderr); setvbuf(stderr, 0, _IOLBF, 1 << 16); freopen("/app0/ms-out.txt", "w", stdout); setvbuf(stdout, 0, _IOLBF, 1 << 16);
    fprintf(stderr, "[ps5 host] MotorStorm port starts\n"); sceKernelDebugOutText(0, "[ms-port] starts\n");
    setenv("PS3_LOG_DIRECT", "0", 1); setenv("PS3_HDD0_ROOT", "/app0/hdd0", 1); setenv("PS3_HDD1_ROOT", "/app0/hdd1", 1); setenv("PS3_DEV_FLASH", "/app0/dev_flash", 1); setenv("PS3RECOMP_VK_WINDOW", "1", 1); setenv("PS3RECOMP_VK_GUEST_PROGRAMS", "1", 1); setenv("PS3RECOMP_VK_FPS", "1", 1);
    setenv("PS3_NO_GUEST_PTR_TRAP", "1", 1);   // it reserves the low 4 GB with plain mmap, which an app is refused
    if (FILE* f = fopen("/app0/ms-env.txt", "r")) { char l[256]; while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; char* e = strchr(l, '='); if (e && l[0] != '#') { *e = 0; setenv(l, e + 1, 1); } } fclose(f); }
    files_check(); crash_init();
    if (const char* t = getenv("MS_SCALE")) { const float v = (float)atof(t); if (v >= 0.4f && v <= 1.0f) g_ms_scale = v; }   // the game's picture size, see patchres.py
    if (getenv("MS_FAULT_TEST")) fault_test();
    if (const char* t = getenv("MS_TIME_LIMIT")) s_limit = atoi(t);
    ck_start();
    if (const char* pr = getenv("MS_PROFILE")) prof_start(pr, (void*)ms_game_main);
    { const char* t = getenv("MS_TLS"); ms_tls_check(t && !strcmp(t, "0")); }
    if (const char* t = getenv("MS_ARENA_SCAN")) { pthread_t q; pthread_create(&q, 0, arena_scan, (void*)(intptr_t)atoi(t)); }
    if (const char* t = getenv("MS_SIZE_FIND")) { pthread_t q; pthread_create(&q, 0, size_find, (void*)(intptr_t)atoi(t)); }
    cores_setup();
    pthread_t w, g; pthread_create(&w, 0, watch, 0); { pthread_t q; pthread_create(&q, 0, probe, 0); } pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 64u << 20);
    if (ms_pthread_create(&g, &a, game, 0)) { fprintf(stderr, "[ps5 host] could not start the game thread\n"); return 1; }
    pthread_join(g, 0); return 0;
}
