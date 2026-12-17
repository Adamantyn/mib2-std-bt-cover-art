#!/usr/bin/env python3
"""Cover image for module firmware D408 (hardware 101A), FOR THE DESK EMULATOR ONLY (own code, 2026-12-16).
Same cover client as C300 image v3 (../cover_code2.py), every firmware address translated with the table below
(found by byte matching, see README.md). Input: the clip read of the second unit's module (read only, private).
Output: out/ugzzf_d408_cover_v3.bin (private: holds that module's own data) + .changes.txt. Nothing is written to a module."""
import os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import cover_code, cover_code2, sh2asm
SRC = os.path.join(HERE, 'd408_program.bin')   # your own read of a stock D408 module (not included)
BASE = 0x18000000
FREE = 0x183a3e70                 # first byte after the D408 program
W_C300, W = 0x1c0e1090, 0x1c0d27a0   # 4 KB cut off the top of pool 0x1c07e7a0 (size 0x55000, next pool 0x1c0d37a0)
MAP = {  # C300 -> D408
 0x180250e6:0x1802680e, 0x18025140:0x18026868, 0x180264a4:0x18027bcc, 0x1808f264:0x1809f108, 0x1808b368:0x1809b310,
 0x1808ad78:0x1809ad20, 0x1804ebb4:0x18059848, 0x1804ebcc:0x18059860, 0x1804ec3e:0x180598d2, 0x1804ec96:0x1805992a,
 0x1804d77c:0x1805842e, 0x1804d7b6:0x18058468, 0x180ca1e8:0x180e9e84, 0x180ca3c4:0x180ea060, 0x180ffa02:0x18133386,
 0x18100006:0x1813398a, 0x18101c7a:0x181355fe, 0x18101c34:0x181355b8, 0x180ffcaa:0x1813362e, 0x181008f2:0x18134276,
 0x1810043e:0x18133dc2, 0x180ffd1e:0x181336a2, 0x1804e824:0x180594b8,
 0x1c000ab7:0x1c000b3f, 0x1c000b34:0x1c000bbc, W_C300:W }
used = set()
def tr(m):
    v = int(m.group(0), 16)
    if v not in MAP: raise SystemExit('address without a D408 counterpart: %08x' % v)
    used.add(v); return '0x%08x' % MAP[v]
def source():
    s = cover_code2.SRC
    old = 'featstub:\n'; assert s.count(old) == 1      # v3: own memory cleared at each module start
    s = s.replace(old, old + '        mov.l   =W,r1\n        mov     #0,r0\n        mov.l   r0,@r1\n')
    s = cover_code.expand(s)
    return re.sub(r'0x1[8c][0-9a-fA-F]{6}\b', tr, s)
PATCHES = [
 (0x1809f4ea, '04000105', '04000106', 'music control record: version 1.5 -> 1.6'),
 (0x18026818, 'e507', 'e508', 'attribute ids to ask, loop limit 7 -> 8'),
 (0x18026846, 'e507', 'e508', 'next pending attribute, loop limit 7 -> 8'),
 (0x18027896, 'e607', 'e608', 'attribute id clamp 7 -> 8'),
 (0x180313c0, '1802680e', 'hookA', 'start of song detail requests goes through hookA'),
 (0x18027d24, '18026868', 'hookB', 'after each song detail answer goes through hookB'),
 (0x1801beb0, '00055000', '00054000', 'kernel memory pool at 0x1c07e7a0 made 4 KB smaller: 0x1c0d27a0..0x1c0d37a0 kept for the cover client'),
 (0x1809f1c2, '3657', '0008', 'record builder: "features above 0x4f refused" taken out'),
 (0x18026ba8, '1809f108', 'featstub', 'record builder called through featstub'),
]
def main():
    img = bytearray(open(SRC, 'rb').read()); orig = bytes(img)
    code, labels = sh2asm.Asm(FREE, strict_slots=True).assemble(source())
    miss = set(MAP) - used
    if miss: raise SystemExit('table entries not used: ' + ' '.join('%08x' % x for x in miss))
    off = FREE - BASE
    if img[off:off + len(code)].strip(b'\xff'): raise SystemExit('free flash is not empty')
    img[off:off + len(code)] = code
    lines = ['%08x  new code: cover client v3 for D408, %d bytes (%08x..%08x)' % (FREE, len(code), FREE, FREE + len(code))]
    for a, old, new, what in PATCHES:
        if new in labels: new = '%08x' % labels[new]
        o, n = bytes.fromhex(old), bytes.fromhex(new); p = a - BASE
        if img[p:p + len(o)] != o: raise SystemExit('unexpected bytes at %08x: %s' % (a, img[p:p + len(o)].hex()))
        img[p:p + len(n)] = n; lines.append('%08x  %-8s -> %-8s %s' % (a, old, new, what))
    os.makedirs(os.path.join(HERE, 'out'), exist_ok=True)
    out = os.path.join(HERE, 'out', 'ugzzf_d408_cover_v3.bin'); open(out, 'wb').write(img)
    n = sum(1 for x, y in zip(orig, img) if x != y)
    open(out[:-4] + '.changes.txt', 'w').write('ugzzf_d408_cover_v3.bin: %d bytes differ from the chip read (desk only)\n\n' % n + '\n'.join(lines) + '\n\nnew code layout:\n' + ''.join('  %08x  %s\n' % (labels[k], k) for k in cover_code2.NAMES))
    print(out, 'written,', n, 'bytes differ, code ends %08x' % (FREE + len(code)))
if __name__ == '__main__': main()
