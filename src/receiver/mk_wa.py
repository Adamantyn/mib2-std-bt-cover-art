#!/usr/bin/env python3
"""mk_wa.py BASE BLOB.elf OUT [--imports wa_imports.ld]      |      mk_wa.py --gen-imports STOCK wa_imports.ld

Adds our own compiled code (the cover picture receiver) to a COPY of the unit's wireless adapter program
(tsd.mibstd2.system.wirelessadapter.main, QNX 6.5 ARM ET_EXEC).  Same method as patch/wireless_aa/salpatch/mk_wa.py
(this file is that tool with the adapter's numbers; read its text for the layout rules):
  - BASE must be one of the known files (KNOWN below), else refuse.
  - blob segments (at most two) go above 0x210000 (stock .bss ends 0x20fc2c), appended to the file, the two NOTE
    program headers become their LOAD entries.
  - hooks from the blob's non-alloc section .salhooks, records kind, site, expected, new:
      1 word, 2 bl re-target, 3 exact instruction -> bl new, 4 exact instruction -> b new (jump, new for this tool).
Any mismatch: exit non-zero, nothing written.  Stdlib only; run with python3 -I."""
import sys, os, struct, hashlib, re

KNOWN = {'22c47ee33c85d69e23afedd37c6e30d4495174e09cc1fe650820026fc25fbe01': 'stock',
         '6bdb3b4574fbb4b9b37cde01b1add786adc9fada675576f030c4c19a85d8bb48': 'wifi1 (stock + starts /tsd/wm, with the Wi-Fi stand-in)',
         '5df8abe6c1c12b98b7ed040a589adb89a84376a0d0b06104bf611cae87259ea6': 'stock US PQ 0478 (3G0919360JP)',
         '7e1893e0bdd87fbc25b419668db7cfc2facac9a95414cdc9ceafe88f75fa5ba9': 'stock EU PQ 0478 JL / 0480 QT, nav unit (cpu)',
         'a070fc918ce1bbbee06e2a7f0f7d311a334195b5611cc6492e56583cccb4ae5e': 'stock EU PQ 0478 JL / 0480 QT, unit without nav (cpuplus)',
         '563545d5100e6930264d9c0c39cdccc258bd5a646036917d6416fed76b354b30': 'stock EU PQ 0604, nav unit (cpu)',
         '5365d397c5848e2ef9793464acd8b68f73c364a2ff908509732fa0514f57bb74': 'emulator copy (desk only)',
         '7a92e7d4224e5817f48a403165c94687ba265e4d530a361ae53ba5222338758b': 'emulator copy wifi1 (desk only)'}
STOCK_SHA256 = '22c47ee33c85d69e23afedd37c6e30d4495174e09cc1fe650820026fc25fbe01'
STOCKS = (STOCK_SHA256, '5df8abe6c1c12b98b7ed040a589adb89a84376a0d0b06104bf611cae87259ea6', '7e1893e0bdd87fbc25b419668db7cfc2facac9a95414cdc9ceafe88f75fa5ba9', 'a070fc918ce1bbbee06e2a7f0f7d311a334195b5611cc6492e56583cccb4ae5e', '563545d5100e6930264d9c0c39cdccc258bd5a646036917d6416fed76b354b30')   # files an import list may be made from
MIN_VA = 0x210000          # page after the stock RW segment (memsz end 0x20fc2c)
MAX_VA = 0x2000000         # keep the blob within `bl` reach of the stock code (0x100000..0x555000)
PAGE = 0x1000
PT_LOAD, PT_NOTE, PT_ARM_EXIDX = 1, 4, 0x70000001
PF_X, PF_W, PF_R = 1, 2, 4


class Refuse(Exception):
    pass


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def elf_hdr(b, want_type, name):
    if b[:4] != b'\x7fELF' or b[4] != 1 or b[5] != 1:
        raise Refuse('%s: not an ELF32 little-endian file' % name)
    (e_type, e_machine, _, e_entry, e_phoff, e_shoff, _, _, e_phentsize, e_phnum, e_shentsize, e_shnum,
     e_shstrndx) = struct.unpack_from('<HHIIIIIHHHHHH', b, 16)
    if e_type != want_type or e_machine != 40:
        raise Refuse('%s: not an ARM ET_EXEC (type %d machine %d)' % (name, e_type, e_machine))
    return dict(phoff=e_phoff, phnum=e_phnum, phentsize=e_phentsize, shoff=e_shoff, shnum=e_shnum,
                shentsize=e_shentsize, shstrndx=e_shstrndx, entry=e_entry)


def phdrs(b, h):
    out = []
    for i in range(h['phnum']):
        o = h['phoff'] + i * h['phentsize']
        t, off, va, pa, fs, ms, fl, al = struct.unpack_from('<8I', b, o)
        out.append(dict(i=i, at=o, type=t, off=off, va=va, pa=pa, fs=fs, ms=ms, fl=fl, al=al))
    return out


def sections(b, h):
    out = []
    for i in range(h['shnum']):
        o = h['shoff'] + i * h['shentsize']
        nm, t, fl, addr, off, size, link, info, al, es = struct.unpack_from('<10I', b, o)
        out.append(dict(nm=nm, type=t, flags=fl, addr=addr, off=off, size=size, link=link, info=info))
    strtab = out[h['shstrndx']]
    for s in out:
        e = b.index(b'\0', strtab['off'] + s['nm'])
        s['name'] = b[strtab['off'] + s['nm']:e].decode()
    return out


def arm_imm(insn):
    rot = ((insn >> 8) & 0xf) * 2
    v = insn & 0xff
    return ((v >> rot) | (v << (32 - rot))) & 0xffffffff if rot else v


def plt_got_slot(b, va2off, a):
    """Decode a GNU ld ARM PLT stub (add ip,pc,#; add ip,ip,#; ldr pc,[ip,#]!) -> GOT slot address."""
    w = [u32(b, va2off(a + 4 * k)) for k in range(3)]
    if (w[0] & 0xfffff000) != 0xe28fc000 or (w[1] & 0xfffff000) != 0xe28cc000 or (w[2] & 0xfffff000) != 0xe5bcf000:
        raise Refuse('0x%x is not a PLT stub (%s)' % (a, ' '.join('%08x' % x for x in w)))
    return (a + 8 + arm_imm(w[0]) + arm_imm(w[1]) + (w[2] & 0xfff)) & 0xffffffff


RUNTIME_ALIASES = ('memcpy', 'memmove', 'memset', 'memcmp', 'strlen', '__aeabi_uidiv', '__aeabi_uidivmod',
                   '__aeabi_idiv', '__aeabi_ldivmod', '__aeabi_uldivmod')


def gen_imports(stock_p, out_p):
    """Write a linker script fragment with one absolute symbol per stock PLT stub: wa_<name> = 0xSTUB; /* name */"""
    st = open(stock_p, 'rb').read()
    sha_st = hashlib.sha256(st).hexdigest()
    if sha_st not in STOCKS:
        raise Refuse('%s is not a known stock adapter program' % stock_p)
    sh = elf_hdr(st, 2, 'stock'); ssec = sections(st, sh)
    loads = [p for p in phdrs(st, sh) if p['type'] == PT_LOAD]
    va2off = lambda va: next(va - p['va'] + p['off'] for p in loads if p['va'] <= va < p['va'] + p['fs'])
    dynsym = next(s for s in ssec if s['name'] == '.dynsym'); dynstr = ssec[dynsym['link']]
    relplt = next(s for s in ssec if s['name'] == '.rel.plt'); plt = next(s for s in ssec if s['name'] == '.plt')
    slot2name = {}
    for o in range(relplt['off'], relplt['off'] + relplt['size'], 8):
        r_off, r_info = struct.unpack_from('<II', st, o)
        stn = u32(st, dynsym['off'] + 16 * (r_info >> 8))
        slot2name[r_off] = st[dynstr['off'] + stn:st.index(b'\0', dynstr['off'] + stn)].decode()
    lines = ['/* generated by mk_wa.py --gen-imports from the stock adapter program (sha256 %s...): one absolute symbol per PLT' %
             sha_st[:16], '   stub.  C code calls wa_<name>(); the call goes through the stock PLT/GOT.  Checked again by',
             '   mk_wa.py --imports at every build. */']
    names = {}
    for a in range(plt['addr'] + 20, plt['addr'] + plt['size'], 12):
        nm = slot2name[plt_got_slot(st, va2off, a)]
        names[nm] = a
        lines.append('wa_%s = 0x%x; /* %s */' % (nm, a, nm))
    lines.append('/* compiler runtime calls (clang may emit these by itself) resolved to the stock imports */')
    for nm in RUNTIME_ALIASES:
        if nm in names:
            lines.append('%s = wa_%s;' % (nm, nm))
    open(out_p, 'w').write('\n'.join(lines) + '\n')
    print('mk_wa: %d imports -> %s' % (len(names), out_p))
    return 0


def main(argv):
    if len(argv) == 4 and argv[1] == '--gen-imports':
        try:
            return gen_imports(argv[2], argv[3])
        except Refuse as e:
            print('mk_wa: REFUSED: %s' % e, file=sys.stderr); return 1
    imports = None
    if '--imports' in argv:
        k = argv.index('--imports'); imports = argv[k + 1]; del argv[k:k + 2]
    if len(argv) != 4:
        print(__doc__); return 2
    stock_p, blob_p, out_p = argv[1:4]
    try:
        return build(stock_p, blob_p, out_p, imports)
    except (Refuse, OSError, struct.error, StopIteration, ValueError, IndexError) as e:
        if os.path.exists(out_p):
            os.remove(out_p)
        print('mk_wa: REFUSED: %s (no output written)' % e, file=sys.stderr)
        return 1


def build(stock_p, blob_p, out_p, imports):
    st = open(stock_p, 'rb').read()
    sha_in = hashlib.sha256(st).hexdigest()
    if sha_in not in KNOWN:
        raise Refuse('%s sha256 %s is not a known adapter program' % (stock_p, sha_in))
    sh = elf_hdr(st, 2, 'stock')
    sph = phdrs(st, sh)
    ssec = sections(st, sh)
    loads = [p for p in sph if p['type'] == PT_LOAD]
    notes = [p for p in sph if p['type'] == PT_NOTE]
    if len(loads) != 2 or len(notes) != 2:
        raise Refuse('stock layout unexpected: %d LOAD, %d NOTE' % (len(loads), len(notes)))
    stock_end = max(p['va'] + p['ms'] for p in loads)

    def st_off(va, n=4):
        for p in loads:
            if p['va'] <= va and va + n <= p['va'] + p['fs']:
                return va - p['va'] + p['off']
        raise Refuse('address 0x%x is not in the file part of a stock PT_LOAD' % va)

    # dynamic relocation targets (the runtime linker writes these words: a hook there would be undone)
    reloc_at = {}
    dynsym = next(s for s in ssec if s['name'] == '.dynsym')
    dynstr = ssec[dynsym['link']]
    for s in ssec:
        if s['type'] == 9:                       # SHT_REL
            for o in range(s['off'], s['off'] + s['size'], 8):
                r_off, r_info = struct.unpack_from('<II', st, o)
                si = r_info >> 8
                nm = ''
                if si:
                    stn = u32(st, dynsym['off'] + 16 * si)
                    nm = st[dynstr['off'] + stn:st.index(b'\0', dynstr['off'] + stn)].decode()
                reloc_at[r_off] = (s['name'], r_info & 0xff, nm)

    # ---- imports check ----
    n_imp = 0
    if imports:
        for ln in open(imports):
            m = re.match(r'\s*(\w+)\s*=\s*(0x[0-9a-fA-F]+)\s*;\s*/\*\s*(\S+)\s*\*/', ln)
            if not m:
                continue
            name, addr, sym = m.group(1), int(m.group(2), 16), m.group(3)
            slot = plt_got_slot(st, st_off, addr)
            r = reloc_at.get(slot)
            if not r or r[0] != '.rel.plt' or r[1] != 22 or r[2] != sym:
                raise Refuse('import %s = 0x%x: PLT stub jumps through 0x%x = %s, expected JUMP_SLOT %s'
                             % (name, addr, slot, r, sym))
            n_imp += 1

    # ---- blob ----
    bl = open(blob_p, 'rb').read()
    bh = elf_hdr(bl, 2, 'blob')
    bph = phdrs(bl, bh)
    bsec = sections(bl, bh)
    bloads = sorted([p for p in bph if p['type'] == PT_LOAD and p['ms']], key=lambda p: p['va'])
    if not 1 <= len(bloads) <= 2:
        raise Refuse('blob has %d PT_LOAD segments (1 or 2 allowed: code RX, data RW)' % len(bloads))
    for p in bph:
        if p['type'] not in (PT_LOAD, 0x6474e551):          # PT_GNU_STACK is harmless; anything else is not expected
            raise Refuse('blob has an unexpected program header type 0x%x' % p['type'])
    for s in bsec:
        if s['type'] in (9, 4, 6, 11) or s['name'] in ('.got', '.plt', '.dynamic', '.interp'):
            raise Refuse('blob has section %s: it must be linked static, no PIC, no dynamic relocations' % s['name'])
        if (s['flags'] & 2) and s['name'].startswith('.ARM.ex'):
            raise Refuse('blob has %s: its unwind table would not be registered with the stock EXIDX' % s['name'])
    prev_end = MIN_VA
    for p in bloads:
        if p['va'] < prev_end or p['va'] + p['ms'] > MAX_VA:
            raise Refuse('blob segment 0x%x..0x%x outside 0x%x..0x%x or overlapping' %
                         (p['va'], p['va'] + p['ms'], prev_end, MAX_VA))
        if p['va'] % PAGE:
            raise Refuse('blob segment 0x%x is not page aligned' % p['va'])
        if p['fl'] & PF_X and p['fl'] & PF_W:
            raise Refuse('blob segment 0x%x is RWX; link code RX and data RW' % p['va'])
        prev_end = (p['va'] + p['ms'] + PAGE - 1) & ~(PAGE - 1)

    def in_blob(va, need_x=False):
        return any(p['va'] <= va < p['va'] + p['ms'] and (not need_x or p['fl'] & PF_X) for p in bloads)

    hooks = []
    hs = [s for s in bsec if s['name'] == '.salhooks']
    if len(hs) != 1 or hs[0]['flags'] & 2 or hs[0]['size'] % 16:
        raise Refuse('blob needs exactly one non-alloc .salhooks section of 16-byte records')
    for o in range(hs[0]['off'], hs[0]['off'] + hs[0]['size'], 16):
        hooks.append(struct.unpack_from('<4I', bl, o))
    if not hooks:
        raise Refuse('blob declares no hooks')

    # ---- compose output ----
    out = bytearray(st)
    seg_at = []
    for p in bloads:
        pad = (-len(out)) % PAGE
        out += b'\0' * pad
        off = len(out)                                  # page aligned, vaddr page aligned -> off == va mod PAGE
        out += bl[p['off']:p['off'] + p['fs']]
        seg_at.append(off)

    # program headers: NOTE entries -> PT_LOAD (kept in ascending vaddr order: both NOTEs come after the stock LOADs)
    if not all(n['i'] > loads[-1]['i'] for n in notes):
        raise Refuse('NOTE headers do not follow the stock LOAD headers')
    for n, p, off in zip(notes, bloads, seg_at):
        # The code segment is given R+W+X, not R+X.  Reason (unit libc.so.3 sha256 8cd95332..., the QNX runtime
        # linker, function at 0x3bbd8): it keeps ONE text range per object = vaddr of the FIRST non-writable PT_LOAD
        # and memsz of the LAST one.  A second non-writable PT_LOAD (in any order) breaks the executable's text range,
        # dlsym(RTLD_NEXT) from stock code then "could not determine the calling object", SAL's own
        # pthread_setname_np wrapper calls NULL and SAL dies at start (seen in the emulator, ip=0).  Writable
        # segments only touch the data fields, which the runtime linker ignores for an executable (bias forced 0).
        fl = PF_R | PF_W | PF_X if p['fl'] & PF_X else PF_R | PF_W
        struct.pack_into('<8I', out, n['at'], PT_LOAD, off, p['va'], p['va'], p['fs'], p['ms'], fl, PAGE)
    for n in notes[len(bloads):]:                       # one blob segment only: the spare NOTE becomes PT_NULL
        struct.pack_into('<8I', out, n['at'], 0, 0, 0, 0, 0, 0, 0, 0)

    # hooks
    done = []
    seen = set()
    for kind, site, exp, new in hooks:
        if site in seen:
            raise Refuse('hook site 0x%x listed twice' % site)
        seen.add(site)
        if site % 4:
            raise Refuse('hook site 0x%x is not 4-aligned' % site)
        o = st_off(site)
        if site in reloc_at:
            raise Refuse('hook site 0x%x is the target of dynamic relocation %s' % (site, reloc_at[site]))
        old = u32(st, o)
        if kind == 1:
            if old != exp:
                raise Refuse('word at 0x%x is 0x%08x, expected stock 0x%08x' % (site, old, exp))
            if not in_blob(new & ~1):
                raise Refuse('word hook 0x%x: new value 0x%x is not inside the blob' % (site, new))
            struct.pack_into('<I', out, o, new)
            done.append('word 0x%06x: 0x%08x -> 0x%08x' % (site, old, new))
        elif kind == 3:
            if old != exp:
                raise Refuse('instruction at 0x%x is 0x%08x, expected stock 0x%08x' % (site, old, exp))
            if new & 3 or not in_blob(new, need_x=True):
                raise Refuse('call hook 0x%x: target 0x%x is not 4-aligned ARM code in the blob' % (site, new))
            d = new - (site + 8)
            if not -(1 << 25) <= d < (1 << 25):
                raise Refuse('call hook 0x%x: target 0x%x out of +-32 MB' % (site, new))
            ins = 0xeb000000 | ((d >> 2) & 0xffffff)
            struct.pack_into('<I', out, o, ins)
            done.append('call 0x%06x: 0x%08x -> bl 0x%x (0x%08x)' % (site, old, new, ins))
        elif kind == 4:
            if old != exp:
                raise Refuse('instruction at 0x%x is 0x%08x, expected stock 0x%08x' % (site, old, exp))
            if new & 3 or not in_blob(new, need_x=True):
                raise Refuse('jump hook 0x%x: target 0x%x is not 4-aligned ARM code in the blob' % (site, new))
            d = new - (site + 8)
            ins = 0xea000000 | ((d >> 2) & 0xffffff)
            struct.pack_into('<I', out, o, ins)
            done.append('jump 0x%06x: 0x%08x -> b 0x%x (0x%08x)' % (site, old, new, ins))
        elif kind == 2:
            if old >> 24 != 0xeb:
                raise Refuse('0x%x holds 0x%08x, not an ARM bl' % (site, old))
            simm = old & 0xffffff
            simm = simm - (1 << 24) if simm & 0x800000 else simm
            tgt = (site + 8 + (simm << 2)) & 0xffffffff
            if tgt != exp:
                raise Refuse('bl at 0x%x calls 0x%x, expected stock 0x%x' % (site, tgt, exp))
            if new & 3 or not in_blob(new, need_x=True):
                raise Refuse('bl hook 0x%x: target 0x%x is not 4-aligned ARM code in the blob' % (site, new))
            d = new - (site + 8)
            if not -(1 << 25) <= d < (1 << 25):
                raise Refuse('bl hook 0x%x: target 0x%x out of +-32 MB' % (site, new))
            ins = 0xeb000000 | ((d >> 2) & 0xffffff)
            struct.pack_into('<I', out, o, ins)
            done.append('bl   0x%06x: bl 0x%x (0x%08x) -> bl 0x%x (0x%08x)' % (site, tgt, old, new, ins))
        else:
            raise Refuse('unknown hook kind %d at 0x%x' % (kind, site))

    # self-check: stock section headers and section bytes unchanged except hook words
    oh = elf_hdr(bytes(out), 2, 'output')
    if oh['shoff'] != sh['shoff'] or out[sh['shoff']:sh['shoff'] + sh['shnum'] * sh['shentsize']] != \
            st[sh['shoff']:sh['shoff'] + sh['shnum'] * sh['shentsize']]:
        raise Refuse('internal: section header table changed')
    diff = [i for i in range(0, len(st), 4) if out[i:i + 4] != st[i:i + 4]]
    allowed = {n['at'] + k for n in notes for k in range(0, 32, 4)} | {st_off(h[1]) for h in hooks}
    if not set(diff) <= allowed:
        raise Refuse('internal: unexpected changed words %s' % [hex(x) for x in sorted(set(diff) - allowed)][:8])

    tmp = out_p + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(out)
    os.chmod(tmp, 0o755)
    os.replace(tmp, out_p)

    print('mk_wa: base %s = %s, sha256 %s (image end 0x%x)' % (stock_p, KNOWN[sha_in], sha_in[:16] + '...', stock_end))
    if imports:
        print('mk_wa: %d imports checked against the stock PLT / .rel.plt' % n_imp)
    for n, p, off in zip(notes, bloads, seg_at):
        print('mk_wa: phdr[%d] NOTE -> LOAD %s va 0x%06x off 0x%06x filesz 0x%x memsz 0x%x' %
              (n['i'], 'RWE' if p['fl'] & PF_X else 'RW ', p['va'], off, p['fs'], p['ms']))
    for d in done:
        print('mk_wa: hook ' + d)
    print('mk_wa: %d stock bytes changed in %d words (8 phdr words per NOTE + hooks); %d bytes appended'
          % (len(diff) * 4, len(diff), len(out) - len(st)))
    print('mk_wa: wrote %s (%d bytes) sha256 %s' % (out_p, len(out), hashlib.sha256(out).hexdigest()))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
