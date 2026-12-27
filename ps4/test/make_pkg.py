"""Writes a file shaped like a PS4 package: real header, table, param.sfo and icon, junk for the rest."""
import os, struct, sys, zlib
out, size, kind = sys.argv[1], int(sys.argv[2]), sys.argv[3]
def sfo(d):
    k = b''; v = b''; idx = b''
    for key, val in d.items():
        val = val.encode() + b'\0'
        idx += struct.pack('<HHIII', len(k), 0x204, len(val), len(val) + 4, len(v)); k += key.encode() + b'\0'; v += val + b'\0' * 4
    k += b'\0' * (-len(k) % 4)
    return struct.pack('<IIIII', 0x46535000, 0x101, 20 + len(idx), 20 + len(idx) + len(k), len(d)) + idx + k + v
def png():
    c = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    raw = b''.join(b'\0' + bytes(x for i in range(64) for x in (i * 4, j * 4, 160)) for j in range(64))
    return b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', 64, 64, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(raw)) + c(b'IEND', b'')
s, p = sfo({'APP_VER': '01.05', 'TITLE': 'Test Uygulaması ™', 'VERSION': '01.00'}), png()
h = bytearray(0x2000)
struct.pack_into('>I', h, 0, 0x7F434E54); struct.pack_into('>I', h, 0x10, 2); struct.pack_into('>I', h, 0x18, 0x1000)
h[0x40:0x64] = b'IV0000-TEST00001_00-PKGBRIDGETEST000'
struct.pack_into('>II', h, 0x74, 0x1A, 0x60000000 if kind == 'patch' else 0x0A000000); struct.pack_into('>Q', h, 0x430, size)
struct.pack_into('>IIIIII', h, 0x1000, 0x1000, 0, 0, 0, 0x2000, len(s)); struct.pack_into('>IIIIII', h, 0x1020, 0x1200, 0, 0, 0, 0x4000, len(p))
PFS, n = 0x100000 * (1 + size // (1 << 33)), size // 65536
struct.pack_into('>QQ', h, 0x410, PFS, size - PFS)
if size < 1 << 32:
    struct.pack_into('>I', h, 0x10, 3); struct.pack_into('>IIIIII', h, 0x1040, 0x1002, 0, 0, 0, 0x10000, n * 4)
if kind == 'junk': h[0:4] = b'PK\3\4'
import hashlib
with open(out, 'w+b') as f:
    f.truncate(size); f.write(h); f.seek(0x2000); f.write(s); f.seek(0x4000); f.write(p)
    f.seek(PFS); step = max(1 << 20, size // 300 + 12345)
    while f.tell() < size - (1 << 20): f.write(os.urandom(1 << 19)); f.seek(step, 1)
    f.seek(size - 777); f.write(os.urandom(777))
    if size < 1 << 32: # the package's own checksum list, then optionally damage the file behind its back
        t = b''
        for i in range(n): f.seek(i * 65536); t += hashlib.sha256(f.read(65536)).digest()[:4]
        f.seek(0x10000); f.write(t)
        if kind == 'damaged': f.seek(size * 3 // 5); f.write(b'oops' * 100)
