"""Reads the user's own copy of MotorStorm: Pacific Rift (BCES00129, Europe): a decrypted disc image, or a folder with the disc's files. Nothing is written to it."""
import hashlib, os, re, struct, sys

EBOOT_SHA256 = '218cd8aa99355583026f203fcbbda03e17f6900118a942f7f086b556ea4994af'   # EBOOT.BIN of the disc, version 01.00

class Image:
    """the files of a disc image: files[name] = [(first sector, bytes), ...]; big files come in several pieces"""
    def __init__(self, iso):
        self.f = open(iso, 'rb'); vd = self.sectors(16, 2048); self.files = {}
        if vd[1:6] != b'CD001': sys.exit('not a disc image: ' + iso)
        self._walk(struct.unpack('<I', vd[158:162])[0], struct.unpack('<I', vd[166:170])[0], '')

    def sectors(self, s, n): self.f.seek(s * 2048); return self.f.read(n)

    def _walk(self, lba, size, p):
        d = self.sectors(lba, size); o = 0
        while o < size:
            n = d[o]
            if n == 0: o = (o // 2048 + 1) * 2048; continue
            r = d[o:o + n]; o += n; at = struct.unpack('<I', r[2:6])[0]; z = struct.unpack('<I', r[10:14])[0]; nm = r[33:33 + r[32]]
            if nm in (b'\0', b'\1'): continue
            nm = p + '/' + nm.decode('latin1').split(';')[0]
            if '..' in nm or '\\' in nm or ':' in nm: sys.exit('odd name on the disc: ' + nm)
            if r[25] & 2: self._walk(at, z, nm)
            else: self.files.setdefault(nm, []).append((at, z))

    def size(self, name): return sum(z for _, z in self.files[name])
    def read(self, name): return b''.join(self.sectors(at, z) for at, z in self.files[name])

    def pieces(self, name):
        for at, z in self.files[name]:
            self.f.seek(at * 2048)
            while z:
                b = self.f.read(min(z, 1 << 24))
                if not b: sys.exit('the disc image ends in the middle of ' + name)
                yield b; z -= len(b)

class Folder:
    """the same for a folder: the one with PS3_GAME in it, or PS3_GAME itself"""
    def __init__(self, d):
        d = os.path.abspath(d); sub = next((x for x in os.listdir(d) if x.upper() == 'PS3_GAME'), None); top = os.path.join(d, sub) if sub else d
        if not sub and os.path.basename(d).upper() != 'PS3_GAME': sys.exit('no PS3_GAME folder in ' + d)
        self.files = {}
        for r, _, fs in os.walk(top):
            for f in fs: q = os.path.join(r, f); self.files['/PS3_GAME/' + os.path.relpath(q, top).replace(os.sep, '/')] = [q]

    def size(self, name): return sum(os.path.getsize(q) for q in self.files[name])
    def read(self, name): return b''.join(self.pieces(name))

    def pieces(self, name):
        for q in self.files[name]:
            with open(q, 'rb') as f:
                while True:
                    b = f.read(1 << 24)
                    if not b: break
                    yield b

def join(files):
    """some dumps have big files cut into 1 GB parts, name.66600, .66601 and so on: one file again"""
    parts = {}
    for n in sorted(files):
        m = re.fullmatch(r'(.+)\.(666\d\d)', n)
        if m: parts.setdefault(m.group(1), []).append(n)
    for whole, p in parts.items():
        if [n[-5:] for n in p] != ['666%02d' % i for i in range(len(p))]: sys.exit('a part of %s is missing' % whole)
        if whole not in files: files[whole] = [x for n in p for x in files[n]]
        for n in p: del files[n]

def open_game(path):
    if not os.path.exists(path): sys.exit('not found: ' + path)
    g = Folder(path) if os.path.isdir(path) else Image(path); join(g.files); g.names = {n.lower(): n for n in g.files}
    boot = g.names.get('/ps3_game/usrdir/eboot.bin')
    if not boot: sys.exit('no PS3 game in ' + path)
    h = hashlib.sha256(g.read(boot)).hexdigest()
    if h != EBOOT_SHA256: sys.exit('This is not the European disc, BCES00129 version 01.00, or it is still encrypted, or a game update was put into it (its EBOOT.BIN is %s...).' % h[:16])
    g.boot = boot; return g

def copy(g, name, to):
    """by way of a .part file, so that a stopped copy is never taken for a whole one"""
    os.makedirs(os.path.dirname(to), exist_ok=True)
    with open(to + '.part', 'wb') as o:
        for b in g.pieces(name): o.write(b)
    if os.path.getsize(to + '.part') != g.size(name): sys.exit('could not copy the whole of ' + name)
    os.replace(to + '.part', to)
