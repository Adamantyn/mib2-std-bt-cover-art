#!/usr/bin/env python3
"""mk_cover_patch.py STOCK_IMAGE.bin COVER_IMAGE.bin OUT.covp
DESK TOOL. Makes the cover patch file btmodtool's "cover" / "restore" modes use.
The file holds only the bytes of the program area (0x10000..0x380000) that differ between the two images
(our own code and the changed instructions), never the vendor program and never the module's private areas.
The cover image's application end word is raised to cover the added code (as mk_mot.py does).
Format: see src/btmodtool.c ("cover patch file")."""
import sys, struct, hashlib
LO, HI = 0x10000, 0x380000   # HI becomes 0x3a5000 for hardware 101A/201A (set below from the header)
def sum32(b): return ~sum(struct.unpack('>%dI' % (len(b)//4), b[:len(b)//4*4])) & 0xffffffff
a = open(sys.argv[1], 'rb').read(); b = bytearray(open(sys.argv[2], 'rb').read())
assert len(a) == len(b) == 0x800000
if not a[0x10018] & 0x0f: HI = 0x3a5000
base = a[LO:HI]; tgt = bytearray(b[LO:HI])
last = max(i for i in range(len(tgt)) if tgt[i] != 0xff) + 1
end = (LO + last + 3) & ~3
bend = struct.unpack('>I', base[4:8])[0] & 0xffffff
if end > bend: tgt[4:8] = struct.pack('>I', 0x18000000 | end)
tend = struct.unpack('>I', tgt[4:8])[0] & 0xffffff
chunks = []; i = 0; n = len(base)
while i < n:
    if base[i] != tgt[i]:
        j = i; gap = 0; e = i
        while j < n and gap < 16:
            if base[j] != tgt[j]: e = j + 1; gap = 0
            else: gap += 1
            j += 1
        chunks.append((LO + i, bytes(tgt[i:e]))); i = e
    else: i += 1
out = b'UGZCOVP1' + struct.pack('>II', bend, sum32(base[:bend-LO])) + hashlib.sha256(base).digest()
out += struct.pack('>II', tend, sum32(bytes(tgt[:tend-LO]))) + hashlib.sha256(tgt).digest() + struct.pack('>I', len(chunks))
for off, d in chunks: out += struct.pack('>II', off, len(d)) + d
out += hashlib.sha256(out).digest()
open(sys.argv[3], 'wb').write(out)
print('chunks %d, patch bytes %d, file %d bytes; base end %06x sum %08x; target end %06x sum %08x' % (len(chunks), sum(len(d) for _, d in chunks), len(out), bend, sum32(base[:bend-LO]), tend, sum32(bytes(tgt[:tend-LO]))))
