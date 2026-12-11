# Extrai o icone do exe original (RT_GROUP_ICON/RT_ICON) para um .ico.  uso: python mkicon.py exe saida.ico
import struct, sys
d = open(sys.argv[1], 'rb').read()
lf = struct.unpack_from('<I', d, 0x3c)[0]
nsec = struct.unpack_from('<H', d, lf + 6)[0]
osz = struct.unpack_from('<H', d, lf + 20)[0]
opt = lf + 24
rsrc_rva, _ = struct.unpack_from('<II', d, opt + 96 + 16)
secs = []
for i in range(nsec):
    o = opt + osz + i * 40
    vs, va, rs, rp = struct.unpack_from('<IIII', d, o + 8)
    secs.append((va, max(vs, rs), rp))
def off(rva):
    for va, sz, rp in secs:
        if va <= rva < va + sz: return rva - va + rp
    raise SystemExit('rva fora das secoes')
base = off(rsrc_rva)
def entries(o):
    n = struct.unpack_from('<H', d, o + 12)[0] + struct.unpack_from('<H', d, o + 14)[0]
    for i in range(n):
        nm, ofs = struct.unpack_from('<II', d, o + 16 + 8 * i)
        yield nm, ofs
def walk(dirofs, ident):
    for nm, ofs in entries(base + dirofs):
        if nm == ident or ident is None: yield nm, ofs
def leaf(ofs):
    while ofs & 0x80000000:
        nm, o2 = next(iter(entries(base + (ofs & 0x7fffffff))))
        ofs = o2
    rva, size, _, _ = struct.unpack_from('<IIII', d, base + ofs)
    return d[off(rva):off(rva) + size]
root = {nm: ofs for nm, ofs in entries(base)}
if 14 not in root or 3 not in root: raise SystemExit('exe sem icone')
icons = {}
for nm, ofs in entries(base + (root[3] & 0x7fffffff)): icons[nm] = leaf(ofs)
_, g = next(iter(entries(base + (root[14] & 0x7fffffff))))
grp = leaf(g)
cnt = struct.unpack_from('<H', grp, 4)[0]
hdr = struct.pack('<HHH', 0, 1, cnt); dirs = b''; blobs = b''
pos = 6 + 16 * cnt
for i in range(cnt):
    w, h, c, r, pl, bc, sz, idn = struct.unpack_from('<BBBBHHIH', grp, 6 + 14 * i)
    img = icons[idn]
    dirs += struct.pack('<BBBBHHII', w, h, c, r, pl, bc, len(img), pos + len(blobs)); blobs += img
open(sys.argv[2], 'wb').write(hdr + dirs + blobs)
print('ok', cnt, 'imagens')
