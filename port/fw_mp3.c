/* The music's MP3 decoder. The game's sound mixer (an SPU program) loads one from the console's firmware, /dev_flash/sys/external/flashMP3.pic, and calls it
 * once per frame. This stands in for it with minimp3 (public domain), so no firmware code is translated or shipped: the game still reads the player's own file
 * into the mixer's memory, and whenever it is there, calls to its entry come here.
 *
 * The call (seen with test files, against the real one): r3 the frame, r4 -> bytes used, r5 -> bytes of sound per channel, r6 work space; returns the address of
 * the sound (r6 + 0x900, the second channel 0x1000 further: 16 bit, big-endian), 0 or -1 without any. What has to last from frame to frame lives in blocks
 * the mixer keeps for each piece of music: r7/r8 (2304 bytes) and r9/r10 (2176 bytes) for the two channels, r11 (512 bytes). A stopped or new one is all zeros. */
#include "spu_context.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xmmintrin.h>
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include "minimp3.h"

#define LS(r) (ctx->ls + (ctx->gpr[r]._u32[0] & 0x3FFF0u))
enum { IMAGE = 300, LOADED_AT = 0x19780, OUT = 0x900, OUT2 = 0x1000, HALF = 15 * 32 };
_Static_assert(sizeof(((mp3dec_t*)0)->reserv_buf) <= 512 && sizeof(((mp3dec_t*)0)->qmf_state) == 2 * HALF * sizeof(float), "minimp3's own memory fits the game's blocks");
typedef struct { int reserv, free_format; unsigned char header[4]; } rest;

static void state_in(const spu_context* ctx, mp3dec_t* d, int stereo)
{
    const float *a = (const float*)LS(9), *b = (const float*)LS(stereo ? 10 : 9); rest r;
    memset(d, 0, sizeof *d); memcpy(d->mdct_overlap[0], LS(7), sizeof d->mdct_overlap[0]); if (stereo) memcpy(d->mdct_overlap[1], LS(8), sizeof d->mdct_overlap[1]);
    for (int i = 0; i < HALF; i++) { d->qmf_state[2 * i] = a[i]; d->qmf_state[2 * i + 1] = b[i]; }
    memcpy(&r, LS(7) + sizeof d->mdct_overlap[0], sizeof r); memcpy(d->reserv_buf, LS(11), sizeof d->reserv_buf);
    if (r.reserv < 0 || r.reserv > (int)sizeof d->reserv_buf) { memset(d, 0, sizeof *d); return; }
    d->reserv = r.reserv; d->free_format_bytes = r.free_format; memcpy(d->header, r.header, 4);
}
static void state_out(const spu_context* ctx, const mp3dec_t* d, int stereo)
{
    float *a = (float*)LS(9), *b = (float*)LS(10); rest r = { d->reserv, d->free_format_bytes, { d->header[0], d->header[1], d->header[2], d->header[3] } };
    memcpy(LS(7), d->mdct_overlap[0], sizeof d->mdct_overlap[0]); if (stereo) memcpy(LS(8), d->mdct_overlap[1], sizeof d->mdct_overlap[1]);
    for (int i = 0; i < HALF; i++) { a[i] = d->qmf_state[2 * i]; if (stereo) b[i] = d->qmf_state[2 * i + 1]; }
    memcpy(LS(7) + sizeof d->mdct_overlap[0], &r, sizeof r); memcpy(LS(11), d->reserv_buf, sizeof d->reserv_buf);
}
static void put(const spu_context* ctx, int reg, uint32_t v) { v = __builtin_bswap32(v); memcpy(ctx->ls + (ctx->gpr[reg]._u32[0] & 0x3FFFCu), &v, 4); }

unsigned fw_mp3_frames, fw_mp3_loud;    /* for the log (ap_host.cpp): frames decoded, and the loudest point since it last looked */
void fw_mp3_frame(spu_context* ctx)
{
    const uint32_t in = ctx->gpr[3]._u32[0] & 0x3FFFFu, room = 0x40000u - in; const uint8_t* p = ctx->ls + in; uint8_t* out = LS(6) + OUT;
    uint32_t used, bytes = 2304; mp3d_sample_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME]; int n = 0, ch = 2;
    const unsigned csr = _mm_getcsr(); _mm_setcsr(0x9F80u);          /* the mixer's thread rounds towards zero */
    if (room > 4 && hdr_valid(p) && HDR_GET_LAYER(p) == 1 && !HDR_IS_FREE_FORMAT(p) && (used = hdr_frame_bytes(p, 0) + hdr_padding(p)) > 4 && used <= room) {
        mp3dec_t d; mp3dec_frame_info_t f; ch = HDR_IS_MONO(p) ? 1 : 2; bytes = hdr_frame_samples(p) * 2;
        state_in(ctx, &d, ch == 2); n = mp3dec_decode_frame(&d, p, (int)used, pcm, &f); state_out(ctx, &d, ch == 2);
    } else for (used = 1; used < 2048 && used + 4 < room && !hdr_valid(p + used); used++) ;   /* not a frame: silence, and on to the next one */
    for (int c = 0; c < ch; c++) {
        uint16_t* o = (uint16_t*)(out + c * OUT2);
        if (n) for (int i = 0; i < n; i++) o[i] = __builtin_bswap16((uint16_t)pcm[i * ch + c]); else memset(o, 0, bytes);
    }
    if (n) { unsigned top = fw_mp3_loud; for (int i = 0; i < n * ch; i += 16) { const unsigned v = (unsigned)abs(pcm[i]); if (v > top) top = v; } fw_mp3_loud = top; fw_mp3_frames++; }
    put(ctx, 4, used); put(ctx, 5, bytes); { const uint32_t at = (ctx->gpr[6]._u32[0] & 0x3FFF0u) + OUT; for (int i = 0; i < 4; i++) ctx->gpr[3]._u32[i] = at; }
    _mm_setcsr(csr); SPU_RET(ctx);
}

/* Reads the player's file: its bytes tell the runtime when the decoder is in the mixer's memory. */
void fw_mp3_register(const char* flash)
{
    extern void spu_begin_image(int), spu_register_function(uint32_t, void (*)(spu_context*)), spu_overlay_register_bytes_at(const uint8_t*, uint32_t, uint32_t, int);
    char path[1024]; static uint8_t file[1 << 17]; FILE* f; size_t n;
    snprintf(path, sizeof path, "%s/sys/external/flashMP3.pic", flash ? flash : ""); f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "[mp3] %s is missing: no music in races\n", path); return; }
    n = fread(file, 1, sizeof file, f); fclose(f);
#define BE32(o) ((uint32_t)file[o] << 24 | file[(o) + 1] << 16 | file[(o) + 2] << 8 | file[(o) + 3])
    const uint32_t ph = n > 52 && !memcmp(file, "\177ELF", 4) ? BE32(28) : 0, off = ph && ph + 32 <= n ? BE32(ph + 4) : 0, at = off ? BE32(ph + 8) : 0, size = off ? BE32(ph + 16) : 0;
    if (!off || off > n || size > n - off || at + size > 0x20000) { fprintf(stderr, "[mp3] %s is not the file the game loads\n", path); return; }
    spu_begin_image(IMAGE); spu_register_function(LOADED_AT + BE32(24), fw_mp3_frame); spu_overlay_register_bytes_at(file + off, LOADED_AT + at, size, IMAGE); spu_begin_image(0);
    fprintf(stderr, "[mp3] ready, entry 0x%05X\n", LOADED_AT + BE32(24));
}
