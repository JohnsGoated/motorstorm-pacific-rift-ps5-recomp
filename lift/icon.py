"""The PS5 home screen pictures, made from PIC1.PNG on the player's own disc: the icon (512x512) and the background (3840x2160).
Used by setup.py. Only Python's own library, so there is nothing to install."""
import math, struct, zlib

def read_png(b):
    """8-bit RGB or RGBA -> width, height, rows of (r, g, b) triples in one flat list each"""
    if b[:8] != b'\x89PNG\r\n\x1a\n': raise ValueError('not a PNG')
    w, h, depth, kind, _, _, lace = struct.unpack('>IIBBBBB', b[16:29]); p = 8; z = b''
    if depth != 8 or kind not in (2, 6) or lace: raise ValueError('unexpected kind of PNG')
    while p < len(b):
        n = struct.unpack('>I', b[p:p + 4])[0]
        if b[p + 4:p + 8] == b'IDAT': z += b[p + 8:p + 8 + n]
        p += n + 12
    d = zlib.decompress(z); c = 3 if kind == 2 else 4; l = w * c; up = bytearray(l); rows = []
    for y in range(h):
        f = d[y * (l + 1)]; r = bytearray(d[y * (l + 1) + 1:(y + 1) * (l + 1)])
        if f == 1:
            for i in range(c, l): r[i] = (r[i] + r[i - c]) & 255
        elif f == 2:
            for i in range(l): r[i] = (r[i] + up[i]) & 255
        elif f == 3:
            for i in range(l): r[i] = (r[i] + ((r[i - c] if i >= c else 0) + up[i] >> 1)) & 255
        elif f == 4:
            for i in range(l):
                a = r[i - c] if i >= c else 0; u = up[i]; q = up[i - c] if i >= c else 0; e = a + u - q; pa, pu, pq = abs(e - a), abs(e - u), abs(e - q)
                r[i] = (r[i] + (a if pa <= pu and pa <= pq else u if pu <= pq else q)) & 255
        up = r
        if c == 4: r = bytearray(v for i in range(0, l, 4) for v in r[i:i + 3])
        rows.append(r)
    return w, h, rows

def write_png(w, h, rows):
    def part(k, d): return struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
    return b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + part(b'IDAT', zlib.compress(b''.join(b'\0' + bytes(r) for r in rows), 9)) + part(b'IEND', b'')

def crop(rows, x0, y0, x1, y1): return [r[x0 * 3:x1 * 3] for r in rows[y0:y1]]

def weights(n, m):
    """Lanczos: which of the n old points make each of the m new ones"""
    s = n / m; k = max(s, 1.0); out = []
    for i in range(m):
        c = (i + .5) * s - .5; W = []
        for j in range(math.ceil(c - 3 * k), math.floor(c + 3 * k) + 1):
            t = (j - c) / k; v = 1.0 if abs(t) < 1e-9 else 0.0 if abs(t) >= 3 else 3 * math.sin(math.pi * t) * math.sin(math.pi * t / 3) / (math.pi * t) ** 2
            if v: W.append((min(max(j, 0), n - 1), v))
        q = sum(v for _, v in W); out.append([(j, v / q) for j, v in W])
    return out

def resize(rows, ch, W, H):
    w, h = len(rows[0]) // ch, len(rows); wx = weights(w, W); wy = weights(h, H)
    a = [[sum(r[j * ch + c] * v for j, v in q) for q in wx for c in range(ch)] for r in rows]
    return [[sum(v * a[j][i] for j, v in q) for i in range(W * ch)] for q in wy]

def make(pic1):
    """-> icon, background"""
    w, h, P = read_png(pic1)
    if (w, h) != (1920, 1080): raise ValueError('unexpected size')
    icon = write_png(512, 512, [bytes(min(max(int(v + .5), 0), 255) for v in r) for r in resize(crop(P, 697, 230, 1487, 1020), 3, 512, 512)]); big = []
    for r in P:                                          # every point twice, in both directions
        d = bytearray(2 * len(r))
        for c in range(3): d[c::6] = r[c::3]; d[c + 3::6] = r[c::3]
        big += (d, d)
    return icon, write_png(3840, 2160, big)
