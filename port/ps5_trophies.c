// Trophies. The disc's own TROPHY.TRP says what they are. From it a PS5 trophy set is made (once), and a small helper program (trophy_relay.c)
// puts that and what was earned into the console's own trophy list and shows the console's own trophy message.
// Without a payload loader on port 9021 a plain notification is shown instead. MS_NATIVE_TROPHIES=0: always the plain one.
// The set's file format is as RecompTrophy by lamarking makes it (GPL-3.0, https://github.com/cptlamarca/RecompTrophy).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#ifndef ROOT
#define ROOT ""
#endif
#define JOB ROOT "/app0/user/ps5-trophies"      /* the helper sees it as /data/homebrew/<title id>/user/ps5-trophies */
#define MAXT 128
typedef struct { char head[45]; char text[3075]; } Notice;
extern int sceKernelSendNotificationRequest(int, void*, size_t, int);
extern int sceUserServiceInitialize(const void*), sceUserServiceGetInitialUser(int*);
extern const unsigned char trophy_relay[], trophy_relay_end[];

/* ---- the disc's set */
static char* s_sfm; static int s_sfmtried; static char s_trp[256];
static uint64_t be(const unsigned char* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | *p++; return v; }
static unsigned char* trp_file(const char* name, size_t* len)       /* one file of the .TRP, with a 0 behind it */
{
    FILE* f = fopen(s_trp, "rb"); if (!f) return NULL; unsigned char h[64], e[64], *b = NULL;
    if (fread(h, 1, 64, f) == 64 && be(h, 4) == 0xDCA24D00u) for (unsigned i = 0, n = (unsigned)be(h + 16, 4); i < n && i < 512; i++) {
        if (fseek(f, 64L + 64L * (long)i, SEEK_SET) || fread(e, 1, 64, f) != 64) break;
        if (strncmp((char*)e, name, 32)) continue;
        const uint64_t at = be(e + 32, 8), l = be(e + 40, 8); if (l > 4u << 20) break;
        b = (unsigned char*)calloc(1, (size_t)l + 1); if (b && (fseek(f, (long)at, SEEK_SET) || fread(b, 1, (size_t)l, f) != l)) { free(b); b = NULL; } if (len) *len = (size_t)l;
        break; }
    fclose(f); return b;
}
static const char* sfm(const char* id)
{
    if (s_sfmtried) return s_sfm;
    s_sfmtried = 1; const char* root = getenv("MS_TROPDIR"); snprintf(s_trp, sizeof s_trp, "%s/%.9s_00/TROPHY.TRP", root ? root : ROOT "/app0/disc/PS3_GAME/TROPDIR", id);
    s_sfm = (char*)trp_file("TROP.SFM", NULL); if (!s_sfm) fprintf(stderr, "[trophies] no %s\n", s_trp); return s_sfm;
}
static const char* trophy_at(const char* id, int t) { const char* s = sfm(id); char k[32]; snprintf(k, sizeof k, "<trophy id=\"%03d\"", t); return s ? strstr(s, k) : NULL; }
static void tag(const char* at, const char* open, char* out, size_t n)
{
    static const struct { const char* a; char c; } ent[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
    size_t k = 0; const char* p = strstr(at, open); if (p) for (p += strlen(open); *p && *p != '<' && k + 1 < n;) { int hit = 0; if (*p == '&') for (int i = 0; i < 5; i++) if (!strncmp(p, ent[i].a, strlen(ent[i].a))) { out[k++] = ent[i].c; p += strlen(ent[i].a); hit = 1; break; } if (!hit) out[k++] = *p++; }
    out[k] = 0;
}
static int attr(const char* a, const char* k, char* out, size_t n)      /* k: like ttype=" */
{
    const char* end = strchr(a, '>'); const char* p = strstr(a, k); size_t i = 0; out[0] = 0; if (!p || !end || p > end) return 0;
    for (p += strlen(k); *p && *p != '"' && i + 1 < n; p++) out[i++] = *p;
    out[i] = 0; return 1;
}
static int grade_of(const char* a) { char g[8]; attr(a, "ttype=\"", g, sizeof g); return g[0] == 'P' ? 1 : g[0] == 'G' ? 2 : g[0] == 'S' ? 3 : 4; }
int ps5_trophy_total(const char* id) { int n = 0; while (n < MAXT && trophy_at(id, n)) n++; return n; }
/* the platinum's number once every trophy that counts for it is there, else -1 */
int ps5_trophy_platinum(const char* id, const unsigned char* have, int total)
{
    int plat = -1; for (int t = 0; t < total; t++) { const char* a = trophy_at(id, t); if (a && grade_of(a) == 1) { plat = t; break; } }
    if (plat < 0 || have[plat]) return -1;
    int need = 0; for (int t = 0; t < total; t++) { char p[8]; const char* a = trophy_at(id, t); if (!a || !attr(a, "pid=\"", p, sizeof p) || atoi(p) != plat) continue; need++; if (!have[t]) return -1; }
    return need ? plat : -1;
}

/* ---- the PS5 set: header, table and files without a key */
typedef struct { uint32_t h[5]; unsigned char b[64]; size_t n; uint64_t all; } sha;
static void sha_block(sha* s, const unsigned char* p)
{
    uint32_t w[80], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
#define ROL(x, n) ((x) << (n) | (x) >> (32 - (n)))
    for (int i = 0; i < 80; i++) w[i] = i < 16 ? (uint32_t)be(p + 4 * i, 4) : ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (int i = 0; i < 80; i++) { const uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 || i >= 60 ? b ^ c ^ d : (b & c) | (b & d) | (c & d), k = i < 20 ? 0x5A827999u : i < 40 ? 0x6ED9EBA1u : i < 60 ? 0x8F1BBCDCu : 0xCA62C1D6u;
        const uint32_t t = ROL(a, 5) + f + e + k + w[i]; e = d; d = c; c = ROL(b, 30); b = a; a = t; }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
static void sha_add(sha* s, const unsigned char* p, size_t n) { s->all += n; while (n) { size_t k = 64 - s->n; if (k > n) k = n; memcpy(s->b + s->n, p, k); s->n += k; p += k; n -= k; if (s->n == 64) { sha_block(s, s->b); s->n = 0; } } }
static void put(unsigned char* p, uint64_t v, int n) { while (n--) { p[n] = (unsigned char)v; v >>= 8; } }
static void sha_end(sha* s, unsigned char out[20]) { const uint64_t bits = s->all * 8; unsigned char x = 0x80, l[8]; sha_add(s, &x, 1); x = 0; while (s->n != 56) sha_add(s, &x, 1); put(l, bits, 8); sha_add(s, l, 8); for (int i = 0; i < 5; i++) put(out + 4 * i, s->h[i], 4); }

typedef struct { FILE* f; int n, bad; uint64_t at; unsigned char tab[(MAXT + 8) * 64]; } ucp;
static void ucp_add(ucp* u, const char* name, const void* d, size_t n)
{
    static const unsigned char zero[16]; if (u->bad || !d || !n || u->n >= MAXT + 8) { u->bad = 1; return; }
    unsigned char* e = u->tab + 64 * u->n++; memset(e, 0, 64); snprintf((char*)e, 32, "%s", name); put(e + 32, u->at, 8); put(e + 40, n, 8);
    const size_t pad = 16 - n % 16; if (fwrite(d, 1, n, u->f) != n || fwrite(zero, 1, pad, u->f) != pad) u->bad = 1; u->at += n + pad;
}
typedef struct { ucp* u; const char* name; unsigned char* b; size_t n, cap; } sink;
static void sink_add(void* c, void* d, int n) { sink* s = (sink*)c; if (s->n + (size_t)n > s->cap) { s->cap = (s->n + (size_t)n) * 2; unsigned char* q = (unsigned char*)realloc(s->b, s->cap); if (!q) { s->u->bad = 1; return; } s->b = q; } memcpy(s->b + s->n, d, (size_t)n); s->n += (size_t)n; }
/* a picture at 512x512, evenly enlarged, black around it when it isn't square */
static void ucp_picture(ucp* u, const char* name, const unsigned char* png, size_t len)
{
    enum { S = 512 }; int w = 0, h = 0, c; unsigned char* p = png ? stbi_load_from_memory(png, (int)len, &w, &h, &c, 4) : NULL; unsigned char* o = (unsigned char*)malloc(S * S * 3); if (!p || !o || w < 2 || h < 2) { u->bad = 1; free(p); free(o); return; }
    const float k = (float)(w > h ? w : h) / S; const float ox = ((float)w - S * k) / 2, oy = ((float)h - S * k) / 2;
    for (int y = 0; y < S; y++) for (int x = 0; x < S; x++) {
        float fx = ox + ((float)x + .5f) * k - .5f, fy = oy + ((float)y + .5f) * k - .5f; unsigned char* q = o + 3 * (y * S + x);
        if (fx < -.5f || fy < -.5f || fx > (float)w - .5f || fy > (float)h - .5f) { q[0] = q[1] = q[2] = 0; continue; }
        if (fx < 0) fx = 0;
        if (fy < 0) fy = 0;
        int ix = (int)fx, iy = (int)fy; if (ix > w - 2) ix = w - 2;
        if (iy > h - 2) iy = h - 2;
        fx -= (float)ix; fy -= (float)iy; const unsigned char *a = p + 4 * (iy * w + ix), *b = a + 4 * w; const float g[4] = { (1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy };
        for (int j = 0; j < 3; j++) q[j] = (unsigned char)(g[0] * (float)(a[j] * a[3]) / 255 + g[1] * (float)(a[4 + j] * a[7]) / 255 + g[2] * (float)(b[j] * b[3]) / 255 + g[3] * (float)(b[4 + j] * b[7]) / 255 + .5f); }
    sink s = { u, name, NULL, 0, 0 }; if (!stbi_write_png_to_func(sink_add, &s, S, S, 3, o, S * 3)) u->bad = 1;
    ucp_add(u, name, s.b, s.n); free(s.b); free(o); free(p);
}
typedef struct { char* b; size_t n, cap; } text;
static void say(text* t, const char* f, ...) { va_list a; char x[2048]; va_start(a, f); const int k = vsnprintf(x, sizeof x, f, a); va_end(a); if (k < 0 || (size_t)k >= sizeof x) return; if (t->n + (size_t)k + 1 > t->cap) { t->cap = (t->n + (size_t)k + 1) * 2; char* q = (char*)realloc(t->b, t->cap); if (!q) return; t->b = q; } memcpy(t->b + t->n, x, (size_t)k + 1); t->n += (size_t)k; }
static void quoted(char* out, size_t n, const char* p) { size_t o = 0; for (; *p && o + 2 < n; p++) { if (*p == '"' || *p == '\\') out[o++] = '\\'; out[o++] = (unsigned char)*p < 0x20 ? ' ' : *p; } out[o] = 0; }
static unsigned char* whole(const char* path, size_t* n) { FILE* f = fopen(path, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); const long l = ftell(f); rewind(f); unsigned char* b = l > 0 && l < 8 << 20 ? (unsigned char*)malloc((size_t)l) : NULL; if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; } fclose(f); *n = b ? (size_t)l : 0; return b; }

static char s_id[16], s_set[16], s_game[128];
static int build_set(int total)
{
    ucp* u = (ucp*)calloc(1, sizeof *u); if (!u) return 0; unsigned char head[0x60] = { 0 }; const int files = total + 3; u->at = (0x60 + (uint64_t)files * 64 + 15) & ~15ull;
    u->f = fopen(JOB "/TROPHY.UCP.tmp", "wb+"); if (!u->f) { free(u); return 0; } for (uint64_t i = 0; i < u->at; i++) fputc(0, u->f);
    size_t n = 0; unsigned char* b = whole(ROOT "/app0/sce_sys/icon0.png", &n); if (!b) b = trp_file("ICON0.PNG", &n); ucp_picture(u, "icon0_en-US.png", b, n); free(b);
    text c = { 0 }, m = { 0 }; char q[600], d[1200], r[600], e[1200]; quoted(q, sizeof q, s_game);
    say(&c, "{\"schemaVersion\":\"1.00\",\"trophyDefinitionRevision\":1,\"platform\":[\"PS5\"],\"trophyNpCommId\":\"%s\",\"udsNpCommId\":\"%s\",\"trophySetVersion\":\"01.00\",\"defaultLanguage\":\"en-US\",\"languages\":[\"en-US\"],\"trophies\":[", s_set, s_set);
    say(&m, "{\"schemaVersion\":\"0.90\",\"trophyDefinitionRevision\":1,\"trophySetVersion\":\"01.00\",\"trophyNpCommId\":\"%s\",\"metadata\":{\"titleMetadata\":{\"name\":\"%s\"},\"trophyMetadata\":[", s_set, q);
    FILE* l = fopen(JOB "/trophies.txt", "w"); if (!l) u->bad = 1;
    for (int t = 0; t < total && !u->bad; t++) {
        const char* a = trophy_at(s_id, t); char nm[32], hid[8], pid[8]; const int g = grade_of(a); attr(a, "hidden=\"", hid, sizeof hid); attr(a, "pid=\"", pid, sizeof pid); const int p = pid[0] ? atoi(pid) : -1, hd = hid[0] == 'y';
        snprintf(nm, sizeof nm, "TROP%03d.PNG", t); b = trp_file(nm, &n); snprintf(nm, sizeof nm, "trop%04d.png", t); ucp_picture(u, nm, b, n); free(b);
        say(&c, "%s{\"id\":\"%04d\",\"hidden\":%s,\"grade\":\"%c\",\"hasReward\":false", t ? "," : "", t, hd ? "true" : "false", "?PGSB"[g]); if (p >= 0) say(&c, ",\"platinumTrophyId\":\"%04d\"", p);
        if (g != 1) say(&c, ",\"unlockCondition\":{\"udsStatId\":\"%d\",\"comparator\":\"ge\",\"targetValue\":\"1\",\"progressive\":false,\"locations\":[{\"unlockType\":\"client\",\"platform\":[\"PS5\"]}]}", t);
        say(&c, "}"); tag(a, "<name>", r, sizeof r / 2); quoted(q, sizeof q, r); tag(a, "<detail>", e, sizeof e / 2); quoted(d, sizeof d, e); say(&m, "%s{\"id\":\"%04d\",\"name\":\"%s\",\"detail\":\"%s\"}", t ? "," : "", t, q, d);
        if (l) fprintf(l, "%d %d %d %d\n", t, g, hd, p); }
    say(&c, "]}"); say(&m, "]}}"); if (l && fclose(l)) u->bad = 1;
    ucp_add(u, "tropconf.json", c.b, c.n); ucp_add(u, "tropmeta_en-US.json", m.b, m.n); free(c.b); free(m.b); if (u->n != files) u->bad = 1;
    put(head, 0xB228C60Au, 4); put(head + 4, 1, 4); put(head + 8, u->at, 8); put(head + 16, (uint64_t)files, 4); put(head + 20, 64, 4);
    if (!u->bad && (fseek(u->f, 0, SEEK_SET) || fwrite(head, 1, 0x60, u->f) != 0x60 || fwrite(u->tab, 64, (size_t)files, u->f) != (size_t)files || fflush(u->f))) u->bad = 1;
    if (!u->bad) { sha s = { { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u }, { 0 }, 0, 0 }; unsigned char* x = (unsigned char*)malloc(1 << 16); size_t k; rewind(u->f); while (x && (k = fread(x, 1, 1 << 16, u->f)) > 0) sha_add(&s, x, k);
        if (!x || s.all != u->at) u->bad = 1; free(x); sha_end(&s, head + 0x1C); if (fseek(u->f, 0x1C, SEEK_SET) || fwrite(head + 0x1C, 1, 20, u->f) != 20) u->bad = 1; }
    if (fclose(u->f)) u->bad = 1;
    const int ok = !u->bad && !rename(JOB "/TROPHY.UCP.tmp", JOB "/TROPHY.UCP"); free(u); if (!ok) remove(JOB "/TROPHY.UCP.tmp"); return ok;
}

/* ---- orders for the helper, one at a time on a thread of their own */
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t s_cv = PTHREAD_COND_INITIALIZER;
static uint64_t s_when[MAXT]; static int s_new[MAXT], s_nnew, s_total, s_sync, s_on;     /* s_when: 0 = not earned */
static void plain(int t)       /* the old way: a notification of the system */
{
    const char* a = trophy_at(s_id, t); char name[128] = "", what[256] = ""; static const char* const g[5] = { "", "Platinum", "Gold", "Silver", "Bronze" }; Notice* n = (Notice*)calloc(1, sizeof *n); if (!n) return;
    if (a) { tag(a, "<name>", name, sizeof name); tag(a, "<detail>", what, sizeof what); snprintf(n->text, sizeof n->text, "%s trophy earned: %s\n%s", g[grade_of(a)], name, what); } else snprintf(n->text, sizeof n->text, "Trophy earned (number %d)", t);
    sceKernelSendNotificationRequest(0, n, sizeof *n, 0); free(n);
}
static int send_relay(void)
{
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9021); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); const int s = socket(AF_INET, SOCK_STREAM, 0); if (s < 0) return 0;
    int ok = !connect(s, (struct sockaddr*)&a, sizeof a); for (const unsigned char* p = trophy_relay; ok && p < trophy_relay_end;) { const ssize_t k = send(s, p, (size_t)(trophy_relay_end - p), 0); if (k <= 0) ok = 0; else p += k; }
    close(s); return ok;
}
static int order(const uint64_t* when, const int* show, int nshow)
{
    static unsigned serial; char id[32], line[160], got[64] = "", st[16] = ""; int user = -1; sceUserServiceInitialize(NULL); if (sceUserServiceGetInitialUser(&user) < 0 || user == -1) { fprintf(stderr, "[trophies] no user\n"); return 0; }
    FILE* f = fopen(JOB "/unlocked.txt", "w"); if (!f) return 0; for (int t = 0; t < s_total; t++) if (when[t]) fprintf(f, "%d %llu\n", t, (unsigned long long)when[t]); if (fclose(f)) return 0;
    f = fopen(JOB "/toast.txt", "w"); if (!f) return 0; for (int i = 0; i < nshow; i++) { char nm[128] = ""; const char* a = trophy_at(s_id, show[i]); if (a) tag(a, "<name>", nm, sizeof nm); fprintf(f, "%d %s\n", show[i], nm); } if (fclose(f)) return 0;
    f = fopen(JOB "/name.txt", "w"); if (!f) return 0; fprintf(f, "%s\n", s_game); if (fclose(f)) return 0;
    snprintf(id, sizeof id, "%lu-%u", (unsigned long)time(NULL), ++serial); remove(JOB "/result.txt"); f = fopen(JOB "/job.txt", "w"); if (!f) return 0; fprintf(f, "%s %s %x\n", id, s_set, (unsigned)user); if (fclose(f)) return 0;
    if (!send_relay()) { fprintf(stderr, "[trophies] no payload loader on port 9021\n"); return 0; }
    for (int i = 0; i < 100 + 20 * nshow; i++) {
        usleep(250000); f = fopen(JOB "/result.txt", "r"); if (!f) continue; if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f);
        if (sscanf(line, "%63s %15s", got, st) == 2 && !strcmp(got, id)) { int shown = 0; const char* e = strrchr(line, ' '); if (e) shown = atoi(e); line[strcspn(line, "\n")] = 0; fprintf(stderr, "[trophies] console's list: %s\n", line + strlen(got) + 1); return !strcmp(st, "OK") && (!nshow || shown > 0); } }
    fprintf(stderr, "[trophies] the helper gave no answer\n"); return 0;
}
static void* worker(void* x)
{
    (void)x; mkdir(JOB, 0777); chmod(JOB, 0777); struct stat a, b; char want[64], has[64] = ""; int set = 0;
    if (!stat(s_trp, &a)) { snprintf(want, sizeof want, "2 %s %lld\n", s_set, (long long)a.st_size); FILE* f = fopen(JOB "/made.txt", "r"); if (f) { if (!fgets(has, sizeof has, f)) has[0] = 0; fclose(f); }
        set = !strcmp(want, has) && !stat(JOB "/TROPHY.UCP", &b) && !stat(JOB "/trophies.txt", &b);
        if (!set) { set = build_set(s_total); fprintf(stderr, "[trophies] PS5 set %s %s\n", s_set, set ? "made" : "could not be made"); if (set && (f = fopen(JOB "/made.txt", "w"))) { fputs(want, f); fclose(f); } } }
    for (;;) {
        uint64_t when[MAXT]; int show[MAXT], n; pthread_mutex_lock(&s_mx); while (!s_sync && !s_nnew) pthread_cond_wait(&s_cv, &s_mx);
        memcpy(when, s_when, sizeof when); n = s_nnew; memcpy(show, s_new, sizeof show); s_nnew = s_sync = 0; pthread_mutex_unlock(&s_mx);
        if (!set || !order(when, show, n)) for (int i = 0; i < n; i++) plain(show[i]); }
    return NULL;
}
/* after the game has read its trophies: brings the console's list up to date */
void ps5_trophy_sync(const char* id, const unsigned char* have, const unsigned long long* when, int total)
{
    static int started; if (!sfm(id)) return; const char* off = getenv("MS_NATIVE_TROPHIES"); pthread_t t;
    pthread_mutex_lock(&s_mx); if (total > MAXT) total = MAXT; s_total = total; for (int i = 0; i < total; i++) s_when[i] = have[i] ? when[i] ? when[i] : (uint64_t)time(NULL) : 0; s_sync = 1;
    snprintf(s_id, sizeof s_id, "%.9s", id); snprintf(s_set, sizeof s_set, "NPWR%05d_00", 99000 + atoi(id + 4) % 989); tag(s_sfm, "<title-name>", s_game, sizeof s_game);     /* a number of its own, not the PS3 game's */
    if (!started && !(off && off[0] == '0')) { started = 1; s_on = !pthread_create(&t, NULL, worker, NULL); if (s_on) pthread_detach(t); } pthread_cond_signal(&s_cv); pthread_mutex_unlock(&s_mx);
}
void ps5_trophy_popup(const char* id, int t)
{
    if (!s_id[0]) snprintf(s_id, sizeof s_id, "%.9s", id);
    pthread_mutex_lock(&s_mx); const int on = s_on && t >= 0 && t < s_total && s_nnew < MAXT; if (on) { s_when[t] = (uint64_t)time(NULL); s_new[s_nnew++] = t; pthread_cond_signal(&s_cv); } pthread_mutex_unlock(&s_mx);
    fprintf(stderr, "[trophies] number %d earned\n", t); if (!on) plain(t);
}
