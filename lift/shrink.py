"""Makes the translated game code smaller without changing what it does.   shrink.py <lifter's output> <new folder>
 1. leaves out what was translated from data: everything from END on (the ELF's last executable section ends there)
 2. a function whose code lies wholly inside another one becomes a jump into that one, if every line of it is proven the same
 3. x86 needs no alignment test before a load"""
import re,glob,os,sys,collections,shutil,multiprocessing as mp
END=0xCC0DDC; CUT=set(); A,B=(os.path.join(x,'') for x in sys.argv[1:3])
HEAD=re.compile(r'^void func_([0-9A-F]{8})\(ppu_context\* __restrict ctx\) \{$')
REG=r'(?:ctx->(?:gpr|fpr|vr)\[\d+\]|ctx->(?:lr|ctr|cr|xer))'
FL=re.compile(r'(?:%s = (?:_[rfv]\d+|_lr|_ctr|_cr|_xer|\(_xca \| _xrest\)); ?)+'%REG)
RL=re.compile(r'(?:(?:_[rfv]\d+|_lr|_ctr|_cr|_xer) = %s; ?|\{ const uint32_t _xert = ctx->xer; _xca = _xert & 0x20000000u; _xrest = _xert & 0xDFFFFFFFu; \} ?)+'%REG)
TR=re.compile(r'\{ *g_trampoline_fn = \(void\(\*\)\(void\*\)\)func_([0-9A-F]{8}); return; \}')
def norm(l):
    s=l.strip()
    if RL.fullmatch(s): return ''
    s=FL.sub('',s); s=TR.sub(r'goto loc_\1;',s); s=re.sub(r'\s+',' ',s).strip()
    return '' if s in ('','/* nop */;') else s
def funcs(f):
    cur=None
    for ln in open(f,encoding='utf-8',errors='surrogateescape'):
        if cur is None:
            m=HEAD.match(ln)
            if m: cur=(int(m[1],16),[])
        elif ln.startswith('}'): yield cur; cur=None
        else: cur[1].append(ln)
def p1(f): return [(a,[int(l[4:12],16) for l in b if l.startswith('loc_')]) for a,b in funcs(f) if a<0xCC0DDC]
def p2(t):
    f,want=t; r=[]
    for a,b in funcs(f):
        if a not in want: continue
        k=next((i for i,l in enumerate(b) if l.startswith('    uint64_t _r') or l.startswith('    uint32_t _') ),None); hook=any('PPU_NATIVE' in l or 'ppu_native' in l for l in b)
        if k is None or not b[0].startswith('    PPU_MM_SNAP'): r.append((a,None,hook)); continue
        # a function that notes the caller's registers at its start (_cs_) can't be entered in the middle
        if any('_cs_' in l for l in b): r.append((a,None,hook)); continue
        # every local must be loaded from ctx where it is declared, or a jump into the middle would find it empty
        if not all('=' in d for d in re.split(r'[;,](?![^(]*\))',b[k].strip().rstrip(';'))): r.append((a,None,hook)); continue
        s=[]
        for l in b[k+1:]:
            if l.startswith('loc_'): s.append((0,int(l[4:12],16)))
            else:
                n=norm(l)
                if n:
                    m=re.fullmatch(r'goto loc_([0-9A-F]{8});',n); s.append((1,int(m[1],16)) if m else hash(n))
        r.append((a,s,hook))
    return r
def same(kid,a,own,pos):
    """kid: a copy's code from its entry a on; own: the whole function. (0,x) a label, (1,x) a jump to x, else a line"""
    p=pos.get(a); ended=False; n=len(own)
    if p is None: return False
    for k in kid:
        lab=isinstance(k,tuple)
        while p<n and isinstance(own[p],tuple) and own[p][0]==0 and not (lab and k[1]==own[p][1]): p+=1   # labels only the whole function has
        if lab and k[0]==0:
            if not ended and not (p<n and own[p]==k): return False
            if k[1] not in pos: return False
            p=pos[k[1]]; ended=False; continue
        if lab and p<n and own[p]==(0,k[1]): ended=True; continue      # the copy hands over where the whole function just goes on
        if p>=n or own[p]!=k: return False
        p+=1; ended=lab or k==RET
    return ended
RET=hash('return;')
def check(o,own,kids):
    pos={x[1]:i+1 for i,x in enumerate(own) if isinstance(x,tuple) and x[0]==0}
    return [a for a,s in kids if s is not None and same(s,a,own,pos)]
def p3(t):
    f,jump,owners=t; out=[]; skip=False; name=os.path.basename(f); st=collections.Counter(); o=open(B+name,'w',encoding='utf-8',errors='surrogateescape',newline='\n'); a=None
    decl=''.join('void func_%08X__at(ppu_context* __restrict ctx, uint32_t _at);\n'%x for x in sorted({v for v in jump.values()})); done=False
    for ln in open(f,encoding='utf-8',errors='surrogateescape'):
        if a is None:
            m=HEAD.match(ln)
            if not m: o.write(ln); continue
            if not done: o.write(decl); done=True
            a=int(m[1],16); cut=False; body=False
            if a>=END: st['data']+=1
            elif a in jump: o.write('void func_%08X(ppu_context* __restrict ctx) { func_%08X__at(ctx, 0x%08Xu); }\n'%(a,jump[a],a)); st['jumps']+=1
            elif a in owners: o.write('void func_%08X(ppu_context* __restrict ctx) { func_%08X__at(ctx, 0u); }\n'%(a,a)); o.write('void func_%08X__at(ppu_context* __restrict ctx, uint32_t _at) {\n'%a); body=True; st['owners']+=1
            else: o.write(ln); body=True; st['kept']+=1
            continue
        if ln.startswith('}'):
            if body: o.write(ln)
            a=None; continue
        if not body or cut: continue
        o.write(ln)
        if a in owners and (ln.startswith('    uint64_t _r') or ln.startswith('    uint32_t _')) and a in owners and not cut and owners[a] is not None:
            o.write('    switch (_at) { '+' '.join('case 0x%08Xu: goto loc_%08X;'%(k,k) for k in owners[a])+' default: break; }\n'); owners=dict(owners); owners[a]=None
        if a in CUT and ln=='        return;\n': cut=True
    o.close(); return st
def main():
    fs=sorted(glob.glob(A+'ppu_recomp_[0-9]*.cpp')); os.makedirs(B,exist_ok=True)
    os.environ['PYTHONHASHSEED']='0'
    with mp.Pool(8) as p: F=[x for l in p.map(p1,fs,1) for x in l]
    F.sort(key=lambda x:-len(x[1])); own={}; kids=collections.defaultdict(list);
    for a,l in F:
        o=own.get(a)
        if o is not None: kids[o].append(a)
        for x in l: own.setdefault(x,a)
        own.setdefault(a,a);
    want=set(kids)|{k for v in kids.values() for k in v}
    with mp.Pool(8) as p: S={a:(s,h) for r in p.imap_unordered(p2,[(f,want) for f in fs]) for a,s,h in r}
    jump={}; owners={}; no=0
    for o,ks in kids.items():
        s,h=S[o]
        if s is None or h: no+=len(ks); continue
        ok=check(o,s,[(k,S[k][0]) for k in ks if not S[k][1]]); no+=len(ks)-len(ok)
        if ok: owners[o]=sorted(ok); jump.update({k:o for k in ok})
    print('copies proven the same:',len(jump),'in',len(owners),'functions; kept as they are:',no,flush=True)
    if '--dry' in sys.argv: return
    for f in glob.glob(B+'ppu_*'): os.remove(f)
    with mp.Pool(8) as p: st=sum(p.imap_unordered(p3,[(f,jump,owners) for f in fs]),collections.Counter())
    print(dict(st))
    t=open(A+'ppu_recomp_table.cpp',encoding='utf-8').read(); E=re.compile(r'^    \{ 0x([0-9A-F]{8})ULL, func_\w+, "\w+" \},\n',re.M); n=[0,0]
    def keep(m): i=int(m[1],16)>=END; n[i]+=1; return '' if i else m[0]
    t=E.sub(keep,t); t=re.sub(r'(function_table_count = )\d+',lambda m:m[1]+str(n[0]),t); open(B+'ppu_recomp_table.cpp','w',newline='\n').write(t); print('table',n)
    h=open(A+'ppu_recomp.h',encoding='utf-8').read(); h,c=re.subn(r'if \(!\(ea & (\d)u\)\) v = (__atomic_load_n\([^;]+;)\n\s+else memcpy\(&v, m->vb \+ ea, \d\);',r'v = \2',h); print('loads without a test:',c); open(B+'ppu_recomp.h','w',newline='\n').write(h)
if __name__=='__main__': main()
