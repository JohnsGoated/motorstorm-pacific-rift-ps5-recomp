"""Puts the PC port's hooks into the translated game code.   hooks.py <motorstorm-pacific-rift-pc folder> <recomp folder>
The list of them (PATCHES) is read from the PC port's own work/tools/patch_lift.py; only the place differs, because the PS5 build uses the lifter's faster output."""
import glob, os, sys
src = open(os.path.join(sys.argv[1], 'work/tools/patch_lift.py'), encoding='utf-8').read(); i = src.index('PATCHES = ['); ns = {}; exec(src[i:src.index('\n]\n', i) + 3], ns)
left = {fn: hook for fn, _, hook in ns['PATCHES']}; n = len(left)
for p in sorted(glob.glob(os.path.join(sys.argv[2], 'ppu_recomp_[0-9]*.cpp'))):
    t = open(p, encoding='utf-8', errors='surrogateescape').read(); changed = False
    for fn in list(left):
        a = 'void %s(ppu_context* __restrict ctx) {\n    PPU_MM_SNAP\n' % fn
        if a not in t: continue
        assert t.count(a) == 1 and left[fn].strip() not in t, fn
        t = t.replace(a, a + left.pop(fn)); changed = True
    if changed: open(p, 'w', encoding='utf-8', errors='surrogateescape', newline='\n').write(t)
if left: sys.exit('functions not found: %s' % sorted(left))
print(n, 'hooks')
