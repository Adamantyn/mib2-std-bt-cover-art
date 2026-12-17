#!/usr/bin/env python3
"""Small SH-2A assembler (own code, 2026-12-16), for the new code in the Bluetooth module image. Desk only.

Subset: what the cover-art code needs and what the module firmware commonly uses. Big-endian output.

Source syntax (one statement per line, ';' or '!' starts a comment, 'name:' defines a label):
    mov #50,r0            mov r5,r14          mov.l @(4,r2),r7     mov.b r0,@(1,r1)     mov.l r1,@-r15
    mov.l =0x1804e824,r7  load a 32-bit constant through the literal pool (emitted at the next .pool / end)
    mov.l label,r2        PC-relative load from a label (or absolute address) holding the value; also mov.w, mova
    movi20 #0x21f0,r4     SH-2A 20-bit signed constant
    bsr/bra/bt/bf/bt/s/bf/s label        jsr @r7   jmp @r7   rts   rts/n   jsr/n @r7   nop
    movmu.l r14,@-r15 / movmu.l @r15+,r14   SH-2A multi-register push/pop (as the firmware's own functions do)
    .org ADDR  .align N  .long E[,E..]  .word E  .byte E  .ascii "text"  .asciz "text"  .pool  .equ NAME,E  .fill N[,B]
Expressions: numbers, labels, + - * / & | << >> ( ), '.' = address of the statement.

Use as a module:  code = Asm(base).assemble(text) -> (bytes, labels)   (bytes start at 'base'; gaps filled with 0xff)
Command line:     sh2asm.py in.s BASE out.bin        or   sh2asm.py --selftest
"""
import re, struct, sys

class AsmError(Exception): pass

REG = {('r%d' % i): i for i in range(16)}; REG['sp'] = 15

def _split(ops):
    out, depth, cur, q = [], 0, '', False
    for ch in ops:
        if ch == '"': q = not q
        if not q:
            if ch == '(': depth += 1
            if ch == ')': depth -= 1
            if ch == ',' and depth == 0: out.append(cur.strip()); cur = ''; continue
        cur += ch
    if cur.strip(): out.append(cur.strip())
    return out

# two-register forms: mnemonic -> (pattern with n = second operand (destination), m = first)
RR = {'mov': 0x6003, 'add': 0x300c, 'addc': 0x300e, 'addv': 0x300f, 'sub': 0x3008, 'subc': 0x300a, 'neg': 0x600b, 'negc': 0x600a,
      'not': 0x6007, 'and': 0x2009, 'or': 0x200b, 'xor': 0x200a, 'tst': 0x2008, 'cmp/eq': 0x3000, 'cmp/hs': 0x3002,
      'cmp/ge': 0x3003, 'cmp/hi': 0x3006, 'cmp/gt': 0x3007, 'cmp/str': 0x200c, 'extu.b': 0x600c, 'extu.w': 0x600d,
      'exts.b': 0x600e, 'exts.w': 0x600f, 'swap.b': 0x6008, 'swap.w': 0x6009, 'xtrct': 0x200d, 'shld': 0x400d, 'shad': 0x400c,
      'mul.l': 0x0007, 'muls.w': 0x200f, 'mulu.w': 0x200e, 'dmulu.l': 0x3005, 'dmuls.l': 0x300d, 'div1': 0x3004}
# one-register forms
R1 = {'movt': 0x0029, 'cmp/pl': 0x4015, 'cmp/pz': 0x4011, 'dt': 0x4010, 'shll': 0x4000, 'shlr': 0x4001, 'shal': 0x4020,
      'shar': 0x4021, 'shll2': 0x4008, 'shlr2': 0x4009, 'shll8': 0x4018, 'shlr8': 0x4019, 'shll16': 0x4028, 'shlr16': 0x4029,
      'rotl': 0x4004, 'rotr': 0x4005, 'rotcl': 0x4024, 'rotcr': 0x4025, 'braf': 0x0023, 'bsrf': 0x0003, 'tas.b': None,
      'mulr': None, 'divu': None, 'divs': None, 'rtv/n': 0x007b}
R0IMM = {'and': 0xc900, 'or': 0xcb00, 'xor': 0xca00, 'tst': 0xc800, 'cmp/eq': 0x8800}
NOOP = {'rts': 0x000b, 'nop': 0x0009, 'rts/n': 0x006b, 'clrt': 0x0008, 'sett': 0x0018, 'clrmac': 0x0028, 'rte': 0x002b, 'div0u': 0x0019, 'sleep': 0x001b}
BR8 = {'bt': 0x8900, 'bf': 0x8b00, 'bt/s': 0x8d00, 'bf/s': 0x8f00}
BR12 = {'bra': 0xa000, 'bsr': 0xb000}
SZ = {'b': 0, 'w': 1, 'l': 2}
SYS = {'mach': 0x0, 'macl': 0x1, 'pr': 0x2}
CTL = {'sr': 0, 'gbr': 1, 'vbr': 2}

class Asm:
    def __init__(self, base=0, strict_slots=False):
        # strict_slots (2026-12-16): refuse what the real SH-2A does not run in a delay slot: a 32-bit instruction
        # (slot-illegal instruction exception), a branch, or a PC-relative load (would use the branch target's PC).
        self.base = base; self.labels = {}; self.listing = []; self.strict_slots = strict_slots

    # ---- expressions ----
    def ev(self, e, pc, final):
        e = e.strip()
        if e.startswith('#'): e = e[1:]
        names = dict(self.labels); names['__dot'] = pc
        e2 = re.sub(r'(?<![\w.])\.(?![\w.])', '__dot', e)
        try:
            return int(eval(e2.replace('/', '//'), {'__builtins__': {}}, names))
        except NameError:
            if final: raise AsmError('unknown name in "%s"' % e)
            return pc
        except Exception as x:
            raise AsmError('bad expression "%s": %s' % (e, x))

    # ---- one statement -> size (pass 1) or bytes (pass 2) ----
    def size(self, mn, ops):
        if mn == 'movi20' or mn == 'movi20s': return 4
        if mn.startswith('mov') and len(ops) == 2 and mn in ('mov.b', 'mov.w', 'mov.l', 'movu.b', 'movu.w'):
            for o in ops:
                m = re.match(r'@\((.+),\s*(r\d+|sp)\)$', o)
                if m and m.group(1).strip() not in REG:
                    try: d = self.ev(m.group(1), 0, True)
                    except AsmError: return 4          # displacement by name: always the long form
                    if self.long_disp(mn, d, ops, o): return 4
        return 2

    def long_disp(self, mn, d, ops, o):
        if mn in ('movu.b', 'movu.w'): return True
        s = SZ[mn[-1]]; other = ops[1] if o == ops[0] else ops[0]
        if d < 0 or d % (1 << s) or (d >> s) > 15: return True
        if s < 2 and REG.get(other) != 0: return True
        return False

    def enc(self, mn, ops, pc):
        ev = lambda e: self.ev(e, pc, True)
        w = lambda v: struct.pack('>H', v & 0xffff)
        def reg(o):
            if o not in REG: raise AsmError('register expected, got "%s"' % o)
            return REG[o]
        def simm8(v):
            if not -128 <= v <= 255: raise AsmError('8-bit constant out of range: %d' % v)
            return v & 0xff
        def pcrel(target, align4, scale, bits):
            basepc = ((pc + 4) & ~3) if align4 else pc + 4
            d = target - basepc
            if d % scale: raise AsmError('target 0x%x not aligned for this instruction' % target)
            d //= scale
            return d
        if mn in NOOP and not ops: return w(NOOP[mn])
        if mn in BR8:
            d = pcrel(ev(ops[0]), False, 2, 8)
            if not -128 <= d <= 127: raise AsmError('%s target out of range (%d words)' % (mn, d))
            return w(BR8[mn] | (d & 0xff))
        if mn in BR12:
            d = pcrel(ev(ops[0]), False, 2, 12)
            if not -2048 <= d <= 2047: raise AsmError('%s target out of range (%d words)' % (mn, d))
            return w(BR12[mn] | (d & 0xfff))
        if mn in ('jmp', 'jsr', 'jsr/n'):
            m = re.match(r'@(r\d+|sp)$', ops[0])
            if not m: raise AsmError('%s needs @rN' % mn)
            return w({'jmp': 0x402b, 'jsr': 0x400b, 'jsr/n': 0x404b}[mn] | reg(m.group(1)) << 8)
        if mn in ('movi20', 'movi20s'):
            v = ev(ops[0]); n = reg(ops[1])
            if mn == 'movi20s':
                if v & 0xff: raise AsmError('movi20s constant must have the low 8 bits clear')
                v >>= 8
            if not -(1 << 19) <= v < (1 << 20): raise AsmError('movi20 constant out of range: %d' % v)
            v &= 0xfffff
            return w((0x0000 if mn == 'movi20' else 0x0001) | n << 8 | (v >> 16) << 4) + w(v & 0xffff)
        if mn == 'movmu.l' or mn == 'movml.l':
            lo = 0 if mn == 'movmu.l' else 1
            if ops[1] == '@-r15': return w(0x40f0 | lo | reg(ops[0]) << 8)
            if ops[0] == '@r15+': return w(0x40f4 | lo | reg(ops[1]) << 8)
            raise AsmError('bad %s' % mn)
        if mn == 'mova':
            t = ops[0]; m = re.match(r'@\((.+),\s*pc\)$', t)
            d = (ev(m.group(1)) // 4) if m else pcrel(ev(t), True, 4, 8)
            if reg(ops[1]) != 0 or not 0 <= d <= 255: raise AsmError('bad mova')
            return w(0xc700 | d)
        if mn in ('sts', 'lds', 'sts.l', 'lds.l', 'stc', 'ldc'):
            a, b = ops
            if mn == 'sts' and a in SYS: return w(0x000a | SYS[a] << 4 | reg(b) << 8)
            if mn == 'lds' and b in SYS: return w(0x400a | SYS[b] << 4 | reg(a) << 8)
            if mn == 'sts.l' and a in SYS and re.match(r'@-(r\d+|sp)$', b): return w(0x4002 | SYS[a] << 4 | reg(b[2:]) << 8)
            if mn == 'lds.l' and b in SYS and re.match(r'@(r\d+|sp)\+$', a): return w(0x4006 | SYS[b] << 4 | reg(a[1:-1]) << 8)
            if mn == 'stc' and a in CTL: return w(0x0002 | CTL[a] << 4 | reg(b) << 8)
            if mn == 'ldc' and b in CTL: return w(0x400e | CTL[b] << 4 | reg(a) << 8)
            raise AsmError('bad %s %s' % (mn, ','.join(ops)))
        if mn in ('mulr', 'divu', 'divs') and len(ops) == 2 and ops[0] == 'r0':
            return w({'mulr': 0x4080, 'divu': 0x4084, 'divs': 0x4094}[mn] | reg(ops[1]) << 8)
        if mn == 'tas.b':
            return w(0x401b | reg(ops[0][1:]) << 8)
        if mn in ('mov.b', 'mov.w', 'mov.l', 'movu.b', 'movu.w') and len(ops) == 2:
            s = SZ[mn[-1]]; a, b = ops; uns = mn.startswith('movu')
            def mem(o):
                m = re.match(r'@\((.+),\s*(r\d+|sp|pc|gbr)\)$', o)
                if m: return ('disp', m.group(1).strip(), m.group(2))
                m = re.match(r'@-(r\d+|sp)$', o)
                if m: return ('dec', m.group(1))
                m = re.match(r'@(r\d+|sp)\+$', o)
                if m: return ('inc', m.group(1))
                m = re.match(r'@(r\d+|sp)$', o)
                if m: return ('ind', m.group(1))
                return None
            if b in REG and not uns:                         # loads
                n = reg(b); ma = mem(a)
                if ma is None or (ma[0] == 'disp' and ma[2] == 'pc'):        # PC-relative: label, address or @(disp,pc)
                    if s == 0: raise AsmError('no PC-relative mov.b')
                    if ma: d = ev(ma[1]) // (4 if s == 2 else 2)
                    else: d = pcrel(ev(a), s == 2, 4 if s == 2 else 2, 8)
                    if not 0 <= d <= 255: raise AsmError('PC-relative load out of range (target %s, %d units)' % (a, d))
                    return w((0xd000 if s == 2 else 0x9000) | n << 8 | d)
                if ma[0] == 'ind': return w(0x6000 | s | n << 8 | reg(ma[1]) << 4)
                if ma[0] == 'inc': return w(0x6004 | s | n << 8 | reg(ma[1]) << 4)
            if b in REG:
                n = reg(b); ma = mem(a)
                if ma and ma[0] == 'disp':
                    if ma[1] == 'r0' and not uns: return w(0x000c | s | n << 8 | reg(ma[2]) << 4)
                    if ma[2] == 'gbr' and n == 0 and not uns: return w(0xc400 | s << 8 | (ev(ma[1]) >> s))
                    d = ev(ma[1]); m_ = reg(ma[2])
                    if not self.long_disp(mn, d, ops, a):
                        if s == 2: return w(0x5000 | n << 8 | m_ << 4 | d >> 2)
                        return w((0x8400 if s == 0 else 0x8500) | m_ << 4 | d >> s)
                    if d < 0 or d % (1 << s) or (d >> s) > 0xfff: raise AsmError('displacement out of range: %d' % d)
                    sub = {('b', 0): 4, ('w', 0): 5, ('l', 0): 6, ('b', 1): 8, ('w', 1): 9}[(mn[-1], int(uns))]
                    return w(0x3001 | n << 8 | m_ << 4) + w(sub << 12 | d >> s)
            if a in REG and not uns:                         # stores
                m_ = reg(a); mb = mem(b)
                if mb:
                    if mb[0] == 'ind': return w(0x2000 | s | reg(mb[1]) << 8 | m_ << 4)
                    if mb[0] == 'dec': return w(0x2004 | s | reg(mb[1]) << 8 | m_ << 4)
                    if mb[0] == 'disp':
                        if mb[1] == 'r0': return w(0x0004 | s | reg(mb[2]) << 8 | m_ << 4)
                        if mb[2] == 'gbr' and m_ == 0: return w(0xc000 | s << 8 | (ev(mb[1]) >> s))
                        d = ev(mb[1]); n = reg(mb[2])
                        if not self.long_disp(mn, d, ops, b):
                            if s == 2: return w(0x1000 | n << 8 | m_ << 4 | d >> 2)
                            return w((0x8000 if s == 0 else 0x8100) | n << 4 | d >> s)
                        if d < 0 or d % (1 << s) or (d >> s) > 0xfff: raise AsmError('displacement out of range: %d' % d)
                        return w(0x3001 | n << 8 | m_ << 4) + w(s << 12 | d >> s)
            raise AsmError('unsupported operands: %s %s' % (mn, ','.join(ops)))
        if len(ops) == 2 and ops[0].startswith('#'):
            v = ev(ops[0]); n = reg(ops[1])
            if mn == 'mov':
                if not -128 <= v <= 127: raise AsmError('mov #imm out of range: %d (use movi20 or mov.l =value)' % v)
                return w(0xe000 | n << 8 | (v & 0xff))
            if mn == 'add':
                if not -128 <= v <= 127: raise AsmError('add #imm out of range: %d' % v)
                return w(0x7000 | n << 8 | (v & 0xff))
            if mn in R0IMM and n == 0:
                if mn == 'cmp/eq':
                    if not -128 <= v <= 127: raise AsmError('cmp/eq #imm out of range')
                elif not 0 <= v <= 255: raise AsmError('%s #imm out of range' % mn)
                return w(R0IMM[mn] | (v & 0xff))
            raise AsmError('unsupported: %s %s' % (mn, ','.join(ops)))
        if mn in RR and len(ops) == 2 and ops[0] in REG and ops[1] in REG:
            return w(RR[mn] | reg(ops[1]) << 8 | reg(ops[0]) << 4)
        if mn in R1 and R1[mn] is not None and len(ops) == 1:
            return w(R1[mn] | reg(ops[0]) << 8)
        raise AsmError('unsupported: %s %s' % (mn, ','.join(ops)))

    # ---- driver ----
    def assemble(self, text):
        stmts = []
        for ln, raw in enumerate(text.split('\n'), 1):
            line = raw; q = False; cut = len(line)
            for i, ch in enumerate(line):
                if ch == '"': q = not q
                if not q and ch in ';!': cut = i; break
            line = line[:cut].strip()
            while True:
                m = re.match(r'([A-Za-z_]\w*):\s*', line)
                if not m: break
                stmts.append((ln, 'label', [m.group(1)])); line = line[m.end():]
            if not line: continue
            parts = line.split(None, 1); mn = parts[0].lower(); ops = _split(parts[1]) if len(parts) > 1 else []
            if not mn.startswith('.') or mn in ('.equ',): pass
            if not mn.startswith('.'): ops = [o if '"' in o else re.sub(r'\s+', '', o) for o in ops]; ops = [o.lower() if o.lower() in REG or re.match(r'^@[-(]?(r\d+|sp)\b', o.lower()) else o for o in ops]
            stmts.append((ln, mn, ops))
        for final in (False, False, True):
            pc = self.base; out = {}; pool = []; self.listing = []; pno = [0]     # pno: literal labels are per pool
            def emit(b, pc0):
                for i, x in enumerate(b): out[pc0 + i] = x
            def flush(pc):
                if not pool: return pc
                if pc & 3: pad = 4 - (pc & 3); emit(b'\x00\x09'[: pad] if pad == 2 else b'\xff' * pad, pc); pc += pad
                for key in pool:
                    self.labels['__lit_%s_%d' % (key, pno[0])] = pc
                    v = 0
                    if final: v = self.ev(self.lits[key], pc, True) & 0xffffffff
                    emit(struct.pack('>I', v), pc); pc += 4
                del pool[:]; pno[0] += 1
                return pc
            self.lits = getattr(self, 'lits', {}); in_slot = False
            for ln, mn, ops in stmts:
                try:
                    if mn == 'label':
                        self.labels[ops[0]] = pc; continue
                    if mn == '.org':
                        pc = flush(pc) if False else pc; pc = self.ev(ops[0], pc, True); continue
                    if mn == '.equ': self.labels[ops[0]] = self.ev(ops[1], pc, final); continue
                    if mn == '.align':
                        a = self.ev(ops[0], pc, True)
                        while pc % a: emit(b'\x00', pc); pc += 1
                        continue
                    if mn == '.pool': pc = flush(pc); continue
                    if mn in ('.long', '.word', '.byte'):
                        f, k = {'.long': ('>I', 4), '.word': ('>H', 2), '.byte': ('>B', 1)}[mn]
                        for o in ops: emit(struct.pack(f, self.ev(o, pc, final) & ((1 << 8 * k) - 1)), pc); pc += k
                        continue
                    if mn in ('.ascii', '.asciz'):
                        s = eval(ops[0]).encode('latin-1') + (b'\0' if mn == '.asciz' else b''); emit(s, pc); pc += len(s); continue
                    if mn == '.fill':
                        n = self.ev(ops[0], pc, True); v = self.ev(ops[1], pc, True) if len(ops) > 1 else 0
                        emit(bytes([v]) * n, pc); pc += n; continue
                    if pc & 1: raise AsmError('instruction at odd address')
                    if len(ops) == 2 and ops[0].startswith('=') and mn == 'mov.l':
                        key = re.sub(r'\W', '_', ops[0][1:]) + '_%x' % (abs(hash(ops[0])) & 0xffff)
                        key = ops[0][1:].strip()
                        key = ''.join('%02x' % c for c in key.encode())
                        self.lits[key] = ops[0][1:]
                        if key not in pool: pool.append(key)
                        ops = ['__lit_%s_%d' % (key, pno[0]), ops[1]]
                    if final:
                        b = self.enc(mn, ops, pc)
                        self.listing.append((pc, b, mn + ' ' + ','.join(ops)))
                        if self.strict_slots and in_slot:
                            if len(b) == 4: raise AsmError('32-bit instruction in a delay slot')
                            if mn in BR8 or mn in BR12 or mn in ('jmp', 'jsr', 'jsr/n', 'rts', 'rts/n', 'rte', 'braf', 'bsrf'): raise AsmError('branch in a delay slot')
                            if mn == 'mova' or (mn in ('mov.l', 'mov.w') and ops[1] in REG and not ops[0].startswith('@')): raise AsmError('PC-relative load in a delay slot')
                        in_slot = mn in ('bra', 'bsr', 'jmp', 'jsr', 'rts', 'rte', 'bt/s', 'bf/s', 'braf', 'bsrf')
                    else:
                        b = b'\0' * self.size(mn, ops)
                    emit(b, pc); pc += len(b)
                except AsmError as x:
                    raise AsmError('line %d (%s %s): %s' % (ln, mn, ','.join(ops), x))
            pc = flush(pc)
        if not out: return b'', self.labels
        lo, hi = self.base, max(out) + 1
        img = bytearray(b'\xff' * (hi - lo))
        for a, x in out.items():
            if a < lo: raise AsmError('output below the base address')
            img[a - lo] = x
        return bytes(img), {k: v for k, v in self.labels.items() if not k.startswith('__lit_')}

def _selftest():
    src = '''
start:  movmu.l r14,@-r15
        add #-60,r15
        mov.l =0x1804e824,r7
        mov.l @r2,r1
        mov #50,r0
        mov.l @(4,r2),r7
        mov r5,r14
        mov.l r1,@r15
        mov.l r7,@(4,r15)
        mov.b r0,@(1,r1)
        mov.b @(5,r6),r0
        mov.w @(6,r6),r0
        mov.w r0,@(8,r6)
        mov.l @(0x200,r4),r5
        mov.b r3,@(0x123,r4)
        movu.b @(3,r4),r5
        mov.b @(r0,r1),r2
        mov.l r3,@(r0,r4)
        mov.l @r15+,r8
        mov.l r8,@-r15
        sts.l pr,@-r15
        lds.l @r15+,pr
        sts pr,r3
        lds r3,pr
        movi20 #0x21f0,r4
        movi20 #-5,r4
        extu.w r4,r5
        exts.b r4,r5
        tst r0,r0
        bt done
        cmp/eq #8,r0
        bf/s start
        nop
        cmp/hi r1,r2
        and #0x7f,r0
        or r1,r2
        shll2 r3
        shlr8 r3
        shld r1,r2
        add r1,r2
        sub r1,r2
        dt r5
        jsr @r7
        mov r15,r5
        bsr sub1
        nop
        bra done
        nop
sub1:   rts
        mov #1,r0
done:   add #60,r15
        movmu.l @r15+,r14
        rts/n
        .pool
tab:    .long 0x12345678, start
        .word 0x1234
        .byte 1,2
        .asciz "x-bt/img-thm"
'''
    a = Asm(0x1837c400); code, labels = a.assemble(src)
    print('assembled %d bytes, labels: %s' % (len(code), ', '.join('%s=%x' % kv for kv in sorted(labels.items(), key=lambda kv: kv[1]))))
    for pc, b, t in a.listing: print('  %08x: %-8s %s' % (pc, b.hex(), t))
    return code

if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == '--selftest': _selftest(); sys.exit(0)
    if len(sys.argv) != 4: print(__doc__); sys.exit(1)
    code, labels = Asm(int(sys.argv[2], 16)).assemble(open(sys.argv[1]).read())
    open(sys.argv[3], 'wb').write(code)
    for k, v in sorted(labels.items(), key=lambda kv: kv[1]): print('%08x %s' % (v, k))
