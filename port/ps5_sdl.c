/* What the headers in include/ promise, on the PS5: see include/SDL2/SDL.h and include/ps5_compat.h. */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <stdarg.h>
#include <linux/futex.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/frame.h>
#include <libavutil/log.h>
extern int sceUserServiceInitialize(const void*), sceUserServiceGetInitialUser(int*);
static char s_err[160] = "";
static Uint32 s_init; static int s_window;
static uint64_t ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
int SDL_InitSubSystem(Uint32 f) { s_init |= f; return 0; }
void SDL_QuitSubSystem(Uint32 f) { s_init &= ~f; }
Uint32 SDL_WasInit(Uint32 f) { return s_init & f; }
const char* SDL_GetError(void) { return s_err; }
int SDL_SetHint(const char* a, const char* b) { (void)a; (void)b; return 1; }
Uint32 SDL_GetTicks(void) { static uint64_t t0; if (!t0) t0 = ns(); return (Uint32)((ns() - t0) / 1000000ull); }
void SDL_Delay(Uint32 ms) { usleep(ms * 1000u); }
int SDL_PollEvent(SDL_Event* e) { (void)e; return 0; }                       /* no window system: nothing ever happens to the window */
int SDL_PeepEvents(SDL_Event* e, int n, SDL_eventaction a, Uint32 lo, Uint32 hi) { (void)e; (void)n; (void)a; (void)lo; (void)hi; return 0; }

/* ---- the TV */
static int s_w = 3840, s_h = 2160;
SDL_Window* SDL_CreateWindow(const char* t, int x, int y, int w, int h, Uint32 f) { (void)t; (void)x; (void)y; (void)w; (void)h; (void)f; s_window = 1; return (SDL_Window*)&s_window; }
void SDL_DestroyWindow(SDL_Window* w) { (void)w; s_window = 0; }
void SDL_GetWindowSize(SDL_Window* v, int* w, int* h) { (void)v; if (w) *w = s_w; if (h) *h = s_h; }
void SDL_SetWindowSize(SDL_Window* v, int w, int h) { (void)v; (void)w; (void)h; }
void SDL_SetWindowPosition(SDL_Window* v, int x, int y) { (void)v; (void)x; (void)y; }
int SDL_SetWindowFullscreen(SDL_Window* v, Uint32 f) { (void)v; (void)f; return 0; }
Uint32 SDL_GetWindowFlags(SDL_Window* v) { (void)v; return SDL_WINDOW_SHOWN | SDL_WINDOW_VULKAN | SDL_WINDOW_FULLSCREEN; }
void SDL_RestoreWindow(SDL_Window* v) { (void)v; }
int SDL_GetWindowDisplayIndex(SDL_Window* v) { (void)v; return 0; }
int SDL_GetNumVideoDisplays(void) { return 1; }
int SDL_GetDisplayUsableBounds(int d, SDL_Rect* r) { (void)d; r->x = r->y = 0; r->w = s_w; r->h = s_h + 48; return 0; }
const char* SDL_GetCurrentVideoDriver(void) { return "ps5"; }
const char* SDL_GetDisplayName(int d) { (void)d; return "TV"; }
int SDL_GetCurrentDisplayMode(int d, SDL_DisplayMode* m) { (void)d; memset(m, 0, sizeof *m); m->w = s_w; m->h = s_h; m->refresh_rate = 60; return 0; }
extern PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance, const char*);
SDL_bool SDL_Vulkan_GetInstanceExtensions(SDL_Window* v, unsigned* n, const char** names)
{ (void)v; if (names) { if (*n < 2) return SDL_FALSE; names[0] = VK_KHR_SURFACE_EXTENSION_NAME; names[1] = VK_KHR_DISPLAY_EXTENSION_NAME; } *n = 2; return SDL_TRUE; }
void SDL_Vulkan_GetDrawableSize(SDL_Window* v, int* w, int* h) { SDL_GetWindowSize(v, w, h); }
SDL_bool SDL_Vulkan_CreateSurface(SDL_Window* v, VkInstance in, VkSurfaceKHR* out)
{
    (void)v;
#define GET(name) PFN_##name name = (PFN_##name)vk_icdGetInstanceProcAddr(in, #name); if (!name) { snprintf(s_err, sizeof s_err, "no " #name); return SDL_FALSE; }
    GET(vkEnumeratePhysicalDevices) GET(vkGetPhysicalDeviceDisplayPropertiesKHR) GET(vkGetDisplayModePropertiesKHR) GET(vkCreateDisplayPlaneSurfaceKHR)
#undef GET
    VkPhysicalDevice pd; VkDisplayPropertiesKHR dp; VkDisplayModePropertiesKHR dm[8]; uint32_t n = 1;
    VkResult r = vkEnumeratePhysicalDevices(in, &n, &pd); if (r < 0 || !n) { snprintf(s_err, sizeof s_err, "no graphics device (%d)", (int)r); return SDL_FALSE; }
    n = 1; r = vkGetPhysicalDeviceDisplayPropertiesKHR(pd, &n, &dp); if (r < 0 || !n) { snprintf(s_err, sizeof s_err, "no display (%d)", (int)r); return SDL_FALSE; }
    n = 8; r = vkGetDisplayModePropertiesKHR(pd, dp.display, &n, dm); if (r < 0 || !n) { snprintf(s_err, sizeof s_err, "no display mode (%d)", (int)r); return SDL_FALSE; }
    unsigned k = 0;
    for (unsigned i = 0; i < n && i < 8; i++) {
        const VkDisplayModeParametersKHR* p = &dm[i].parameters; const VkDisplayModeParametersKHR* b = &dm[k].parameters;
        fprintf(stderr, "[ps5 tv] mode %u: %ux%u at %.2f Hz\n", i, p->visibleRegion.width, p->visibleRegion.height, p->refreshRate / 1000.0);
        const int hz = abs((int)p->refreshRate - 60000) < 200, bhz = abs((int)b->refreshRate - 60000) < 200;
        if (hz > bhz || (hz == bhz && p->visibleRegion.width > b->visibleRegion.width)) k = i;     /* 60 Hz first, then the most pixels */
    }
    s_w = (int)dm[k].parameters.visibleRegion.width; s_h = (int)dm[k].parameters.visibleRegion.height;
    const VkDisplaySurfaceCreateInfoKHR si = { .sType = VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR, .displayMode = dm[k].displayMode, .transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
        .globalAlpha = 1.0f, .alphaMode = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR, .imageExtent = dm[k].parameters.visibleRegion };
    r = vkCreateDisplayPlaneSurfaceKHR(in, &si, NULL, out); fprintf(stderr, "[ps5 tv] mode %u chosen, surface %d\n", k, (int)r);
    if (r != VK_SUCCESS) { snprintf(s_err, sizeof s_err, "vkCreateDisplayPlaneSurfaceKHR: %d", (int)r); return SDL_FALSE; }
    return SDL_TRUE;
}

/* ---- the controller: the first user's, buttons 0-15 are laid out as the PS3's */
typedef struct { uint32_t buttons; uint8_t lx, ly, rx, ry, l2, r2, r0[66]; int32_t connected; uint64_t time_us; uint8_t ext[16], generation, r1[15]; } Pad;
_Static_assert(sizeof(Pad) == 120 && offsetof(Pad, connected) == 76 && offsetof(Pad, time_us) == 80 && offsetof(Pad, generation) == 104, "pad record");
extern int scePadInit(void), scePadOpen(int, int, int, const void*), scePadRead(int, Pad*, int), scePadClose(int), scePadSetVibrationMode(int, int), scePadSetVibration(int, const uint8_t*);
static pthread_mutex_t s_joy; static pthread_once_t s_joy_once = PTHREAD_ONCE_INIT;
static void joy_make(void) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&s_joy, &a); }
void SDL_LockJoysticks(void) { pthread_once(&s_joy_once, joy_make); pthread_mutex_lock(&s_joy); }
void SDL_UnlockJoysticks(void) { pthread_mutex_unlock(&s_joy); }
struct SDL_GameController { int h; } static s_gc = { -1 };
static Pad s_now; static int s_there, s_tries; static uint64_t s_next, s_rumble_end;
static void pad_open(void)                                                   /* the pad service can start later than the app */
{
    if (s_gc.h >= 0 || ns() < s_next) return;
    s_next = ns() + 1000000000ull; int user = -1; const int a = sceUserServiceInitialize(NULL), b = sceUserServiceGetInitialUser(&user), c = scePadInit();
    if (!b) s_gc.h = scePadOpen(user, 0, 0, NULL);
    if (s_gc.h >= 0) scePadSetVibrationMode(s_gc.h, 2);
    if (s_gc.h >= 0 || s_tries++ < 5) fprintf(stderr, "[ps5 pad] service 0x%08x user 0x%08x init 0x%08x open 0x%08x\n", (unsigned)a, (unsigned)b, (unsigned)c, (unsigned)s_gc.h);
}
static void rumble(uint8_t a, uint8_t b) { const uint8_t m[2] = { a, b }; if (s_gc.h >= 0) scePadSetVibration(s_gc.h, m); }
void SDL_GameControllerUpdate(void)
{
    SDL_LockJoysticks(); pad_open();
    if (s_gc.h >= 0) {
        static Pad r[64]; const int n = scePadRead(s_gc.h, r, 64);
        if (n) { const int was = s_there; if (n > 0) s_now = r[(n > 64 ? 64 : n) - 1]; s_there = n > 0 && s_now.connected;
            if (!s_there || (s_now.buttons & 0x80000000u)) { memset(&s_now, 0, sizeof s_now); s_now.lx = s_now.ly = s_now.rx = s_now.ry = 128; }   /* gone, or the PS5's own menu has it */
            if (was != s_there) fprintf(stderr, "[ps5 pad] %s (%d)\n", s_there ? "connected" : "gone", n); }
        if (s_rumble_end && ns() > s_rumble_end) { s_rumble_end = 0; rumble(0, 0); }
    }
    SDL_UnlockJoysticks();
}
int SDL_NumJoysticks(void) { SDL_GameControllerUpdate(); return s_gc.h >= 0; }     /* the port stays open while the pad sleeps, so the game keeps its player */
SDL_bool SDL_IsGameController(int i) { return i == 0 && s_gc.h >= 0; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int i) { return i ? -1 : 0; }
SDL_JoystickGUID SDL_JoystickGetDeviceGUID(int i) { SDL_JoystickGUID g; memset(&g, 5, sizeof g); (void)i; return g; }
SDL_GameController* SDL_GameControllerOpen(int i) { return i == 0 && s_gc.h >= 0 ? &s_gc : NULL; }
SDL_GameController* SDL_GameControllerFromInstanceID(SDL_JoystickID i) { return SDL_GameControllerOpen((int)i); }
void SDL_GameControllerClose(SDL_GameController* g) { (void)g; rumble(0, 0); }
SDL_bool SDL_GameControllerGetAttached(SDL_GameController* g) { return g && g->h >= 0; }
const char* SDL_GameControllerName(SDL_GameController* g) { (void)g; return "PS5 controller"; }
SDL_bool SDL_GameControllerHasRumble(SDL_GameController* g) { (void)g; return SDL_TRUE; }
int SDL_GameControllerRumble(SDL_GameController* g, Uint16 lo, Uint16 hi, Uint32 ms) { (void)g; SDL_LockJoysticks(); rumble((uint8_t)(lo >> 8), (uint8_t)(hi >> 8)); s_rumble_end = lo || hi ? ns() + ms * 1000000ull : 0; SDL_UnlockJoysticks(); return 0; }
Uint8 SDL_GameControllerGetButton(SDL_GameController* g, SDL_GameControllerButton b)
{
    (void)g;                /* PS3 bits: 0 select, 1 L3, 2 R3, 3 start, 4 up, 5 right, 6 down, 7 left, 8 L2, 9 R2, 10 L1, 11 R1, 12 triangle, 13 circle, 14 cross, 15 square; 20 = touchpad */
    static const uint32_t m[SDL_CONTROLLER_BUTTON_MAX] = { 1u << 14, 1u << 13, 1u << 15, 1u << 12, 1u | 1u << 20, 0, 1u << 3, 1u << 1, 1u << 2, 1u << 10, 1u << 11, 1u << 4, 1u << 6, 1u << 7, 1u << 5 };
    return b >= 0 && b < SDL_CONTROLLER_BUTTON_MAX && (s_now.buttons & m[b]) != 0;
}
static Sint16 stick(uint8_t v) { const int x = ((int)v - 128) * 256 + (v > 128 ? 255 : 0); return (Sint16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
Sint16 SDL_GameControllerGetAxis(SDL_GameController* g, SDL_GameControllerAxis a)
{ (void)g; switch (a) { case SDL_CONTROLLER_AXIS_LEFTX: return stick(s_now.lx); case SDL_CONTROLLER_AXIS_LEFTY: return stick(s_now.ly); case SDL_CONTROLLER_AXIS_RIGHTX: return stick(s_now.rx); case SDL_CONTROLLER_AXIS_RIGHTY: return stick(s_now.ry);
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return (Sint16)(s_now.l2 * 32767 / 255); case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return (Sint16)(s_now.r2 * 32767 / 255); default: return 0; } }

/* ---- sound: the main output, 48 kHz stereo 16 bit in blocks of 256; what is queued waits in a ring */
extern int sceAudioOutInit(void), sceAudioOutOpen(int, int, int, unsigned, unsigned, unsigned), sceAudioOutOutput(int, const void*), sceAudioOutClose(int);
#define BLOCK 256u
#define RING 16384u                      /* stereo samples, a power of two */
static int16_t s_ring[RING][2]; static atomic_uint s_put, s_get; static atomic_int s_run; static int s_out = -1, s_mute; static pthread_t s_snd;
static void* snd_thread(void* u)
{
    (void)u; static int16_t b[2][BLOCK][2]; unsigned k = 0, gaps = 0, n = 0, had = 0;
    while (atomic_load(&s_run)) {
        const unsigned g = atomic_load(&s_get), q = atomic_load(&s_put) - g; int16_t (*o)[2] = b[k ^= 1u];
        if (q >= BLOCK) { for (unsigned i = 0; i < BLOCK; i++) { o[i][0] = s_ring[(g + i) & (RING - 1u)][0]; o[i][1] = s_ring[(g + i) & (RING - 1u)][1]; } atomic_store(&s_get, g + BLOCK); had = 1; }
        else { memset(o, 0, sizeof b[0]); gaps += had; }
        if (s_mute) memset(o, 0, sizeof b[0]);
        const int rc = sceAudioOutOutput(s_out, o);          /* returns when the block before this one has played */
        if (rc < 0) { static int said; if (said++ < 4) fprintf(stderr, "[ps5 sound] output error 0x%08X\n", (unsigned)rc); usleep(5000); }
        if (++n % 1875u == 0) { fprintf(stderr, "[ps5 sound] 10 s: %u empty blocks\n", gaps); gaps = 0; }
    }
    return NULL;
}
SDL_AudioDeviceID SDL_OpenAudioDevice(const char* d, int cap, const SDL_AudioSpec* want, SDL_AudioSpec* have, int ch)
{
    (void)d; (void)ch; if (cap || want->freq != 48000 || want->channels != 2 || want->format != AUDIO_F32SYS) { snprintf(s_err, sizeof s_err, "only 48 kHz stereo float output"); return 0; }
    int user = -1; sceUserServiceInitialize(NULL); sceUserServiceGetInitialUser(&user); const int in = sceAudioOutInit();
    s_out = sceAudioOutOpen(0xFF, 0, 0, BLOCK, 48000, 1); if (s_out < 0) s_out = sceAudioOutOpen(user, 0, 0, BLOCK, 48000, 1);
    fprintf(stderr, "[ps5 sound] init 0x%08X, handle 0x%08X\n", (unsigned)in, (unsigned)s_out);
    if (s_out < 0) { snprintf(s_err, sizeof s_err, "sceAudioOutOpen: 0x%08X", (unsigned)s_out); return 0; }
    s_mute = getenv("PS3_MUTE") != NULL; if (have) *have = *want; atomic_store(&s_run, 1);
    if (pthread_create(&s_snd, NULL, snd_thread, NULL)) { atomic_store(&s_run, 0); sceAudioOutClose(s_out); s_out = -1; snprintf(s_err, sizeof s_err, "no sound thread"); return 0; }
    return 2;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; if (s_out < 0) return; atomic_store(&s_run, 0); pthread_join(s_snd, NULL); sceAudioOutClose(s_out); s_out = -1; }
void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { (void)d; (void)p; }
int SDL_QueueAudio(SDL_AudioDeviceID d, const void* v, Uint32 bytes)
{
    (void)d; const float* f = (const float*)v; const unsigned n = bytes / 8u, p = atomic_load(&s_put);
    if (s_out < 0 || p - atomic_load(&s_get) + n > RING) return -1;
    for (unsigned i = 0; i < n; i++) for (int c = 0; c < 2; c++) { const float x = f[i * 2u + (unsigned)c] * 32767.0f; s_ring[(p + i) & (RING - 1u)][c] = x >= 32767.0f ? 32767 : x <= -32768.0f ? -32768 : x == x ? (int16_t)x : 0; }
    atomic_store(&s_put, p + n); return 0;
}
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID d) { (void)d; return s_out < 0 ? 0 : (atomic_load(&s_put) - atomic_load(&s_get)) * 8u; }

/* ---- waiting on a word of memory, as Linux's futex does (private to the process) */
extern int _umtx_op(void*, int, unsigned long, void*, void*);
enum { WAIT_UINT_PRIVATE = 15, WAKE_PRIVATE = 16 };
static struct { pthread_mutex_t m; pthread_cond_t c; } s_ww[64]; static int s_umtx; static pthread_once_t s_ww_once = PTHREAD_ONCE_INIT;
static int s_wk_on; static void* wk_print(void*);
static void ww_make(void)
{
    for (int i = 0; i < 64; i++) { pthread_mutex_init(&s_ww[i].m, NULL); pthread_cond_init(&s_ww[i].c, NULL); }
    unsigned w = 1; errno = 0; const int r = _umtx_op(&w, WAIT_UINT_PRIVATE, 2, NULL, NULL);      /* the value differs: comes back at once */
    s_umtx = r == 0; if (getenv("MS_WAKESTATS")) { pthread_t t; s_wk_on = !pthread_create(&t, NULL, wk_print, NULL); } fprintf(stderr, "[ps5] _umtx_op: %d (errno %d), waits %s\n", r, errno, s_umtx ? "in the kernel" : "through pthread");
}
/* MS_WAKESTATS=1: every 10 s, who makes the wake calls (link address: look it up in syms), how many a second and how long they take */
static struct { void* ra; pthread_t th; int wait; unsigned long n, ns; } s_wk[512];
long ps5_syscall(long n, ...);
static pthread_t s_wk_main; void ps5_wake_main(void) { s_wk_main = pthread_self(); }
static void* wk_print(void* a) { (void)a; for (;;) { sleep(10); for (int kind = 0; kind < 3; kind++) { char b[1800]; int o = 0; b[0] = 0; for (int k = 0; k < 9; k++) { int m = -1; for (int i = 0; i < 512; i++) if (s_wk[i].n && (kind == 0 ? s_wk[i].th == s_wk_main : s_wk[i].th != s_wk_main && s_wk[i].wait == (kind == 1)) && (m < 0 || s_wk[i].ns > s_wk[m].ns)) m = i; if (m < 0) break;
        o += snprintf(b + o, sizeof b - (size_t)o, " | %s %+ld by %x: %lu/s, %.1f ms/s", s_wk[m].wait ? "sleep" : "wake", (long)((char*)s_wk[m].ra - (char*)ps5_syscall), (unsigned)((uintptr_t)s_wk[m].th >> 4), s_wk[m].n / 10, (double)s_wk[m].ns / 1e7); s_wk[m].n = s_wk[m].ns = 0; }
        fprintf(stderr, "[ps5 wakes] %s%s\n", kind == 0 ? "main" : kind == 1 ? "others sleep" : "others wake", b); } for (int i = 0; i < 512; i++) s_wk[i].n = s_wk[i].ns = 0; } return 0; }
static long wake_timed(uint32_t* w, uint32_t v, void* ra, int wait, void* ts)
{
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); const long r = _umtx_op(w, wait ? WAIT_UINT_PRIVATE : WAKE_PRIVATE, v, NULL, ts); clock_gettime(CLOCK_MONOTONIC, &b);
    const pthread_t me = pthread_self(); unsigned h = (unsigned)(((uintptr_t)ra ^ (uintptr_t)me >> 3) * 0x9E3779B1u) >> 23;
    for (int i = 0; i < 12; i++, h = (h + 1) & 511u) { if (!s_wk[h].ra) { s_wk[h].ra = ra; s_wk[h].th = me; s_wk[h].wait = wait; } if (s_wk[h].ra == ra && s_wk[h].th == me && s_wk[h].wait == wait) { __atomic_fetch_add(&s_wk[h].n, 1, __ATOMIC_RELAXED); __atomic_fetch_add(&s_wk[h].ns, (unsigned long)((b.tv_sec - a.tv_sec) * 1000000000L + b.tv_nsec - a.tv_nsec), __ATOMIC_RELAXED); break; } }
    return r;
}
#undef syscall
long ps5_syscall(long n, ...)
{
    if (n == SYS_gettid) return (long)(uint32_t)((uintptr_t)pthread_self() >> 4);
    if (n != SYS_futex) { errno = ENOSYS; return -1; }
    va_list a; va_start(a, n); uint32_t* w = va_arg(a, uint32_t*); const int op = va_arg(a, int); const uint32_t v = va_arg(a, uint32_t); const struct timespec* ts = va_arg(a, const struct timespec*); va_end(a);
    pthread_once(&s_ww_once, ww_make);
    if (s_umtx && s_wk_on) return wake_timed(w, v, __builtin_return_address(0), op == FUTEX_WAIT_PRIVATE, (void*)ts);
    if (s_umtx) return op == FUTEX_WAIT_PRIVATE ? _umtx_op(w, WAIT_UINT_PRIVATE, v, NULL, (void*)ts) : _umtx_op(w, WAKE_PRIVATE, v, NULL, NULL);
    const unsigned h = (unsigned)(((uintptr_t)w >> 2) * 0x9E3779B1u) >> 26 & 63u; int r = 0;
    pthread_mutex_lock(&s_ww[h].m);
    if (op != FUTEX_WAIT_PRIVATE) pthread_cond_broadcast(&s_ww[h].c);
    else if (__atomic_load_n(w, __ATOMIC_SEQ_CST) == v) {
        if (!ts) r = pthread_cond_wait(&s_ww[h].c, &s_ww[h].m);
        else { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += ts->tv_sec; t.tv_nsec += ts->tv_nsec; if (t.tv_nsec >= 1000000000L) { t.tv_nsec -= 1000000000L; t.tv_sec++; } r = pthread_cond_timedwait(&s_ww[h].c, &s_ww[h].m, &t); }
    }
    pthread_mutex_unlock(&s_ww[h].m); return r ? -1 : 0;
}

/* ---- the libraries that are linked in */
#undef dlopen
#undef dlsym
#undef dlclose
#undef dlerror
void* ps5_dlopen(const char* name, int f) { (void)f; if (name && (strstr(name, "vulkan") || strstr(name, "avcodec") || strstr(name, "avutil"))) return (void*)1; snprintf(s_err, sizeof s_err, "%s is not in this program", name ? name : "(self)"); return NULL; }
int ps5_dlclose(void* h) { (void)h; return 0; }
char* ps5_dlerror(void) { return s_err; }
void* ps5_dlsym(void* h, const char* n)
{
    (void)h;
#define F(x) { #x, (void*)&x }
    static const struct { const char* name; void* fn; } t[] = { { "vkGetInstanceProcAddr", (void*)&vk_icdGetInstanceProcAddr }, F(avcodec_version), F(avcodec_find_decoder), F(avcodec_alloc_context3), F(avcodec_open2), F(avcodec_free_context),
        F(avcodec_send_packet), F(avcodec_receive_frame), F(avcodec_flush_buffers), F(av_packet_alloc), F(av_packet_free), F(avutil_version), F(av_frame_alloc), F(av_frame_free), F(av_frame_unref), F(av_log_set_level), F(av_dict_set), F(av_dict_free),
        F(av_channel_layout_index_from_channel) };
#undef F
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(n, t[i].name)) return t[i].fn;
    snprintf(s_err, sizeof s_err, "no %s in this program", n); return NULL;
}
