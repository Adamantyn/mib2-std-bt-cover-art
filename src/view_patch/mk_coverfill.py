#!/usr/bin/env python3
"""Music screens: cover picture fills its square (no inner margin).
Stock: the cover widget (DynamicImage 'CoverImage', 242 x 242 before the screen's own scaling) draws the picture
inside a padding of 13 px on every side (SkinLiteralPool.INSETS_31), so the dark box shows as a margin.
Change: that one argument becomes INSETS_12 (0,0,0,0). Same length: one constant-pool index in a getstatic.
Views: Mbam (Bluetooth music), and any other view named on the command line that has the same widget.
Usage: mk_coverfill.py IN_viewhandler.zip OUT_viewhandler.zip [VIEW ...]      (default views: Mbam Mcdm)
DESK TOOL. The output is a skin file for the unit; nothing is copied anywhere by this script."""
import sys, os, struct, zlib, zipfile, io, importlib, tempfile, re
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'dump', 'work', 'j9'))
src = open(sys.argv[1], 'rb').read(); views = sys.argv[3:] or ['Mbam', 'Mcdm']
J = D = None
def load(rom):
    global J, D
    t = tempfile.NamedTemporaryFile(delete=False); t.write(rom); t.close(); os.environ['J9ROM'] = t.name
    import j9rom, j9dis
    J = importlib.reload(j9rom); D = importlib.reload(j9dis); os.unlink(t.name)
def insets_names(zin):
    """Names of the padding constants by VALUE (the numbering differs between software versions):
    0605: 13 px = INSETS_31, zero = INSETS_12;  US PQ 0478: 13 px = INSETS_32, zero = INSETS_13."""
    load(zipfile.ZipFile(io.BytesIO(zin.read('CommonClasses.jxe'))).read('rom.classes')); found = {}
    for o, name in J.find_classes():
        if not name.endswith('/SkinLiteralPool'): continue
        for m in J.methods(o):
            if m.name != '<clinit>': continue
            out = io.StringIO(); so = sys.stdout; sys.stdout = out
            try: D.show(o, m)
            finally: sys.stdout = so
            buf = []
            for l in out.getvalue().splitlines():
                mm = re.search(r'putstatic \d+\s.*\.(INSETS_\d+)L', l)
                if mm: found.setdefault(' '.join(buf[-5:-1]), []).append(mm.group(1))
                buf.append(l.split(':', 1)[1].split(';')[0].strip() if ':' in l else l)
    pad = found.get('bipush 13 bipush 13 bipush 13 bipush 13', []); zero = found.get('iconst_0 iconst_0 iconst_0 iconst_0', [])
    if len(pad) != 1 or len(zero) != 1: raise SystemExit('padding constants not found once each (%s, %s): nothing written' % (pad, zero))
    print('padding 13 px = %s, zero = %s' % (pad[0], zero[0]))
    return pad[0], zero[0]
def patch_rom(view, old):
    load(old); rom = bytearray(old); n = 0
    for o, name in J.find_classes():
        if not name.endswith('/' + view): continue
        for m in J.methods(o):
            if not m.name.startswith('initWidgets'): continue
            out = io.StringIO(); so = sys.stdout; sys.stdout = out
            try: D.show(o, m)
            finally: sys.stdout = so
            L = out.getvalue().splitlines()
            for k, l in enumerate(L):
                if not l.rstrip().endswith("str 'CoverImage'"): continue
                i12 = None
                for q in L:                                         # constant-pool index of INSETS_12 in this class
                    mm = re.match(r'\s*\d+: getstatic (\d+)\s.*SkinLiteralPool\'\.' + ZERO + 'L', q)
                    if mm: i12 = int(mm.group(1)); break
                assert i12 is not None
                for b in range(k - 1, k - 40, -1):
                    mm = re.match(r'\s*(\d+): getstatic (\d+)\s.*SkinLiteralPool\'\.' + PAD + 'L', L[b])
                    if mm:
                        pc, i31 = int(mm.group(1)), int(mm.group(2)); at = m.code_off + pc
                        assert rom[at] == old[at] and rom[at+1:at+3] == struct.pack('<H', i31), (view, hex(at))
                        rom[at+1:at+3] = struct.pack('<H', i12); n += 1
                        print('%s %s pc %d (rom 0x%x): getstatic %d %s -> %d %s' % (view, m.name, pc, at, i31, PAD, i12, ZERO)); break
                else: raise SystemExit(view + ': no padding argument found before CoverImage')
    return bytes(rom), n
new = {}
zin = zipfile.ZipFile(io.BytesIO(src))
PAD, ZERO = insets_names(zin)
for v in views:
    jxe = bytearray(zin.read(v + '.jxe')); old = zipfile.ZipFile(io.BytesIO(bytes(jxe))).read('rom.classes')
    rom, n = patch_rom(v, old)
    if n != 1: raise SystemExit('%s: %d places found, expected 1: nothing written' % (v, n))
    i = jxe.find(old); assert i > 0 and jxe.find(old, i+1) < 0          # rom.classes is stored, not compressed
    oc = struct.pack('<I', zlib.crc32(old)); nc = struct.pack('<I', zlib.crc32(rom))
    jxe[i:i+len(rom)] = rom; assert jxe.count(oc) == 2; jxe = jxe.replace(oc, nc)
    assert zipfile.ZipFile(io.BytesIO(bytes(jxe))).testzip() is None
    new[v + '.jxe'] = bytes(jxe)
# repack the skin zip, same method as patch/climatemenu/tempbar/mk_tempbar.py
eo = src.rfind(b'PK\x05\x06'); n, cdsize, cdoff = struct.unpack_from('<HII', src, eo+10)
ents = []; p = cdoff
for _ in range(n):
    assert src[p:p+4] == b'PK\x01\x02'
    crc, cs, us, nl, el, cl = struct.unpack_from('<IIIHHH', src, p+16); lo = struct.unpack_from('<I', src, p+42)[0]
    ents.append(dict(cd=p, cdlen=46+nl+el+cl, name=src[p+46:p+46+nl].decode(), crc=crc, cs=cs, us=us, lo=lo)); p += 46+nl+el+cl
order = sorted(ents, key=lambda e: e['lo']); out = bytearray()
for k, e in enumerate(order):
    lo = e['lo']; assert src[lo:lo+4] == b'PK\x03\x04'
    nl, el = struct.unpack_from('<HH', src, lo+26); hdr = bytearray(src[lo:lo+30+nl+el])
    nxt = order[k+1]['lo'] if k+1 < len(order) else cdoff
    data = src[lo+len(hdr):lo+len(hdr)+e['cs']]; desc = src[lo+len(hdr)+e['cs']:nxt]
    e['newlo'] = len(out)
    if e['name'] in new:
        raw = new[e['name']]; c = zlib.compressobj(9, zlib.DEFLATED, -15); data = c.compress(raw)+c.flush()
        e['crc'] = zlib.crc32(raw); e['cs'] = len(data); e['us'] = len(raw)
        body = struct.pack('<III', e['crc'], e['cs'], e['us'])
        if len(desc) == 16: assert desc[:4] == b'PK\x07\x08'; desc = desc[:4]+body
        elif len(desc) == 12: desc = body
        else: assert len(desc) == 0, len(desc); struct.pack_into('<III', hdr, 14, e['crc'], e['cs'], e['us'])
    out += hdr+data+desc
ncd = len(out)
for e in ents:
    cd = bytearray(src[e['cd']:e['cd']+e['cdlen']]); struct.pack_into('<III', cd, 16, e['crc'], e['cs'], e['us']); struct.pack_into('<I', cd, 42, e['newlo']); out += cd
eocd = bytearray(src[eo:]); struct.pack_into('<II', eocd, 12, len(out)-ncd, ncd); out += eocd
zo = zipfile.ZipFile(io.BytesIO(bytes(out))); assert zo.testzip() is None
for nme in zin.namelist(): assert nme in new and zo.read(nme) == new[nme] or zo.read(nme) == zin.read(nme), nme
open(sys.argv[2], 'wb').write(out)
print('written', sys.argv[2], len(out), 'bytes; changed:', ', '.join(sorted(new)))
