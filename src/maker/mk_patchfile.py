#!/usr/bin/env python3
"""Makes the patch files that `hmipatch apply` uses on the unit.  Own code.

  mk_patchfile.py delta STOCK PATCHED OUT.btp      any file (used for the wireless adapter program)
  mk_patchfile.py zip   STOCK.zip PATCHED.zip OUT.btp   a zip file (used for the skin's viewhandler.zip): changed
                                                        entries packed again in their own form; the result must be
                                                        PATCHED.zip byte for byte or nothing is written
  mk_patchfile.py zipstored STOCK.zip PATCHED.zip OUT.btp   old kind: changed entries stored unpacked. NOT for the
                                                        view file (a US PQ 0478 unit did not start with it)

A patch file holds only the bytes that differ plus check values; it does not hold the unit's file.
Format: see "apply" in ../hmipatch/hmipatch.c.  Every unchanged entry is copied as it is; this script builds the same result the unit tool builds and writes its
sha256 into the patch file, so the unit tool refuses anything that does not come out identical.
"""
import sys, struct, hashlib, zipfile, zlib

def head(magic, a, b, count):
    return magic + struct.pack('<I', len(a)) + hashlib.sha256(a).digest() + struct.pack('<I', len(b)) + hashlib.sha256(b).digest() + struct.pack('<I', count)

def seal(body):
    return body + hashlib.sha256(body).digest()

def runs(a, b, gap=8):
    """(offset, bytes) list: where b differs from a (a taken as cut / zero-filled to len(b))"""
    a = a[:len(b)] + bytes(max(0, len(b) - len(a)))
    out, i, n = [], 0, len(b)
    while i < n:
        if a[i] == b[i]: i += 1; continue
        j = i; last = i
        while j < n and j - last <= gap:
            if a[j] != b[j]: last = j
            j += 1
        out.append((i, b[i:last + 1])); i = last + 1
    return out

def mk_delta(stock, patched):
    ch = runs(stock, patched)
    body = head(b'BTCDELT1', stock, patched, len(ch))
    for off, d in ch: body += struct.pack('<II', off, len(d)) + d
    return seal(body), ch

def zip_result(z, changes, pack=False):
    """the result zip exactly as the unit tool builds it. changes: {name: new unpacked bytes}"""
    e = z.rindex(b'PK\x05\x06')
    n, cdl, cdo = struct.unpack_from('<HII', z, e + 10)
    cd = bytearray(z[cdo:cdo + cdl]); out = bytearray(); c = 0; ents = []
    for i in range(n):
        assert cd[c:c + 4] == b'PK\x01\x02'
        nl, xl, cl = struct.unpack_from('<HHH', cd, c + 28); lo, = struct.unpack_from('<I', cd, c + 42)
        ents.append((c, lo, bytes(cd[c + 46:c + 46 + nl]))); c += 46 + nl + xl + cl
    for i, (c, lo, name) in enumerate(ents):
        end = ents[i + 1][1] if i + 1 < n else cdo
        struct.pack_into('<I', cd, c + 42, len(out))
        nm = name.decode('latin1')
        if nm not in changes: out += z[lo:end]; continue
        d = changes[nm]; hl = 30 + struct.unpack_from('<H', z, lo + 26)[0] + struct.unpack_from('<H', z, lo + 28)[0]
        h = bytearray(z[lo:lo + hl]); crc = zlib.crc32(d)
        if pack:                                            # packed again, in the entry's own form (BTCZIPF2)
            cs, = struct.unpack_from('<I', cd, c + 20); assert struct.unpack_from('<H', cd, c + 10)[0] == 8
            tl = end - (lo + hl + cs); assert tl in (0, 12, 16)
            co = zlib.compressobj(9, zlib.DEFLATED, -15); pk = co.compress(d) + co.flush()
            if tl == 0: struct.pack_into('<III', h, 14, crc, len(pk), len(d))
            out += h + pk + (b'PK\x07\x08' if tl == 16 else b'') + (struct.pack('<III', crc, len(pk), len(d)) if tl else b'')
            struct.pack_into('<II', cd, c + 16, crc, len(pk)); continue
        struct.pack_into('<H', h, 6, struct.unpack_from('<H', h, 6)[0] & ~8); struct.pack_into('<H', h, 8, 0)
        struct.pack_into('<III', h, 14, crc, len(d), len(d)); out += h + d
        struct.pack_into('<H', cd, c + 8, struct.unpack_from('<H', cd, c + 8)[0] & ~8); struct.pack_into('<H', cd, c + 10, 0)
        struct.pack_into('<II', cd, c + 16, crc, len(d))
    ncd = len(out); out += cd; tail = bytearray(z[e:]); struct.pack_into('<I', tail, 16, ncd); out += tail
    return bytes(out)

def mk_zip(stock_path, patched_path, pack=False):
    z = open(stock_path, 'rb').read()
    zo, zn = zipfile.ZipFile(stock_path), zipfile.ZipFile(patched_path)
    io, inn = zo.infolist(), zn.infolist()
    assert [x.filename for x in io] == [x.filename for x in inn], 'entry lists differ'
    changes, recs = {}, []
    for x, y in zip(io, inn):
        if x.CRC == y.CRC: continue
        a, b = zo.read(x), zn.read(y); assert len(a) == len(b), 'entry size changed: ' + x.filename
        changes[x.filename] = b; recs.append((x.filename, zlib.crc32(a), zlib.crc32(b), len(a), runs(a, b, 0)))
    res = zip_result(z, changes, pack)
    if pack: assert res == open(patched_path, 'rb').read(), 'the packed result is not PATCHED.zip byte for byte'
    body = head(b'BTCZIPF2' if pack else b'BTCZIPF1', z, res, len(recs))
    for name, c0, c1, size, ch in recs:
        nb = name.encode('latin1'); body += struct.pack('<H', len(nb)) + nb + struct.pack('<IIII', c0, c1, size, len(ch))
        for off, d in ch: body += struct.pack('<II', off, len(d)) + d
    return seal(body), recs, res

if __name__ == '__main__':
    if len(sys.argv) != 5 or sys.argv[1] not in ('delta', 'zip', 'zipstored'): sys.exit(__doc__)
    kind, a, b, o = sys.argv[1:]
    if kind == 'delta':
        p, ch = mk_delta(open(a, 'rb').read(), open(b, 'rb').read())
        print('delta: %d chunks, %d own bytes, patch file %d bytes' % (len(ch), sum(len(d) for _, d in ch), len(p)))
    else:
        p, recs, res = mk_zip(a, b, kind == 'zip')
        for name, c0, c1, size, ch in recs: print('  %s: %d changes, %d bytes' % (name, len(ch), sum(len(d) for _, d in ch)))
        print('zip: %d entries changed, result %d bytes sha256 %s, patch file %d bytes' % (len(recs), len(res), hashlib.sha256(res).hexdigest()[:16], len(p)))
        if len(sys.argv) > 5: open(sys.argv[5], 'wb').write(res)
    open(o, 'wb').write(p)
