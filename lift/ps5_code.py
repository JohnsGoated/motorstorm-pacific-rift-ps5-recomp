"""Fits the translated game code to the PS5.   ps5_code.py <recomp folder> <the PC port's spu folder> <new spu folder>     (after shrink.py, once)
 1. the pending tail call lives in the guest thread's own register block; a thread-local variable is a function call on the PS5
 2. MS_SCALE: a fixed size of the 3D picture instead of one that follows the load (func_00338718)
 3. SPU modules: small image numbers, which the runtime needs, and plain float maths for the sound (SPU_FP_PLAIN, spu_helpers.h)"""
import glob, os, re, shutil, sys
R, FROM, S = (os.path.join(os.path.abspath(x), '') for x in sys.argv[1:4])
def rd(p): return open(p, encoding='utf-8', errors='surrogateescape').read()
def wr(p, t): open(p, 'w', encoding='utf-8', errors='surrogateescape', newline='\n').write(t)
def one(t, a, c): assert t.count(a) == 1, (a[:70], t.count(a)); return t.replace(a, c)

# 1.
t = rd(R + 'ppu_recomp.h')
if '*tramp)' in t: sys.exit('already done')
wr(R + 'ppu_recomp.h', one(t, 'plain state      */\n} ppu_context;', 'plain state      */\n    void   (*tramp)(void*); /* the pending tail call (g_trampoline_fn) */\n} ppu_context;\n#define g_trampoline_fn (ctx->tramp)'))
old = 'extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);\n'; at = 'loc_00338A0C:\n'; done = 0
for p in sorted(glob.glob(R + 'ppu_recomp_*.cpp')):
    s = t = rd(p); t = t.replace(old, '/* g_trampoline_fn: ctx->tramp, ppu_recomp.h */\n')
    if at in t:         # 2.
        done += t.count(at)
        t = t.replace(at, at + '        if (g_ms_scale > 0.0f) { _f12 = g_ms_scale; const float ftmp = g_ms_scale; uint32_t tmp; memcpy(&tmp, &ftmp, 4); vm_write32(_r31 + 0x8, tmp); }      /* MS_SCALE: a fixed picture size instead of one that follows the load */\n')
        i = t.index('\nvoid func_'); t = t[:i] + '\nextern "C" float g_ms_scale;' + t[i:]
    if t != s: wr(p, t)
assert done == 1, done

# 3.
shutil.rmtree(S, ignore_errors=True); shutil.copytree(FROM, S); ids = {}
def small(m):
    v = int(m[0])
    if v < 100000: return m[0]
    if v not in ids: ids[v] = (400 if len(ids) < 9 else 410) + len(ids)
    return str(ids[v])
p = S + 'spu_workloads.c'; t = re.sub(r'(?<=spu_begin_image\()\d+', small, rd(p)); wr(p, re.sub(r'(?<=, )\d{8,}(?=, ")', small, t))
dsp = sorted(glob.glob(S + 'ms_dsp_*/spu_recomp.c')); assert not any('flashMP3' in d for d in dsp), "the firmware's decoder must not be translated (port/fw_mp3.c stands in for it)"
for i, p in enumerate(dsp):
    t = rd(p); n = re.search(r'spu_overlay_register_pinned\(0x\w+, sizeof \w+, (\d+)', t); wr(p, re.sub(r'\b%s\b' % n[1], str(420 + i), t))
wr(S + 'sources.cmake', re.sub(r'\[==\[.*?/(?=(?:spu_[^/\]]+/spu_recomp\.c|spu_workloads\.c)\]==\])', lambda m: '[==[' + S, rd(S + 'sources.cmake')))
plain = dsp + [q for k in ('spu_0e193327', 'spu_6260c969', 'spu_e7b23008') for q in glob.glob(S + k + '*/spu_recomp.c')]; assert len(plain) == len(dsp) + 3
for p in plain: wr(p, '#ifdef __PROSPERO__\n#define SPU_FP_PLAIN 1   /* see spu_helpers.h */\n#endif\n' + rd(p))
print('done:', len(ids), 'SPU programs,', len(dsp), 'sound filters')
