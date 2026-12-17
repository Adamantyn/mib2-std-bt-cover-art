#!/usr/bin/env python3
"""The cover-art client added to the Bluetooth module image (own code, 2026-12-16). DESK EMULATOR ONLY.
Assembled with sh2asm.py into the free flash; reached through two changed literals (no stock instruction changed).
See README.md in this folder for the layout and the host frames."""
import re, struct
import sh2asm

W = 0x1c0e1090                    # 4 KB of RAM cut off the top of the kernel's variable-size memory pool 0x1c05b830 (size entry made smaller)
POOL_SIZE_LIT = 0x1801beb0        # kernel configuration: size of that pool, 0x86860 -> 0x85860
HOOK_A_LIT = 0x1802fc8c           # literal used by FUN_1802fa1a to call FUN_180250e6 (start of the song detail requests)
HOOK_B_LIT = 0x180265fc           # literal used by the answer handler FUN_180263c8 to call FUN_18025140

SRC = r'''
        .equ W,        0x1c0e1090
        .equ MAGIC,    0x434f5631
        ; ---- RAM at W (offsets) ----
        .equ S_CONN,   0x04        ; 1 while the cover OBEX session is connected
        .equ S_IDX,    0x08        ; OBEX context number
        .equ S_OPEN,   0x0c        ; 1 once the OBEX context was taken
        .equ S_CID,    0x10        ; OBEX connection id
        .equ S_PSM,    0x14
        .equ S_SDPI,   0x18        ; s16 SDP link number
        .equ S_CNT,    0x1a        ; s16 record count
        .equ S_BUFS,   0x20        ; OBEX buffer description
        .equ S_PAR,    0x30        ; OBEX connect parameters (0x3c)
        .equ S_HDR,    0x70        ; header description (8)
        .equ S_BLD,    0x78        ; host frame builder (8)
        .equ S_FRAME,  0x80        ; host frame buffer (0x100)
        .equ S_LAST,   0x180       ; handle of the last picture sent (7)
        .equ S_UNI,    0x188       ; handle as 16-bit characters (16)
        .equ S_LEN,    0x198       ; SDP answer length
        .equ S_FINAL,  0x19c
        .equ S_RESP,   0x19d
        .equ S_TOTAL,  0x1a0
        .equ S_SENT,   0x1a4
        .equ S_SEQ,    0x1a8
        .equ S_TRIES,  0x1ac
        .equ S_ADDR,   0x1b0       ; phone address the tries belong to (6)
        .equ S_START,  0x1c0
        .equ S_STAGE,  0x1c4       ; how far the last connect got (for the desk memory print)
        .equ S_ERR,    0x1c8       ; last status seen
        .equ S_SDP,    0x200       ; SDP answer (0x200)
        .equ S_TX,     0x400       ; OBEX send buffer (0x297)
        .equ S_RXF,    0x698
        .equ S_RXH,    0x6a0       ; OBEX receive buffer (0x297)
        .equ S_HANDLES,0x940       ; SDP record handles (0x80)
        ; ---- firmware ----
        .equ PHONE_ADDR, 0x1c000ab7
        .equ ATTR,       0x1c000b34   ; parsed song detail: +0 id, +6 length, +10 text

; ===== hook A: in place of FUN_180250e6(r4), then goes on into it =====
hookA:
        movmu.l r8,@-r15
        mov     r4,r8
        mov.l   =W,r13
        bsr     init
        nop
        ldl     S_CONN,r0
        tst     r0,r0
        bf      A_done
        bsr     cov_connect
        nop
A_done:
        mov     r8,r4
        movmu.l @r15+,r8
        mov.l   =0x180250e6,r0
        jmp     @r0
        nop

; ===== hook B: in place of FUN_18025140(r4 = attribute id), then goes on into it =====
hookB:
        sts     pr,r0
        mov.l   =0x180264a4,r1
        cmp/eq  r1,r0
        bf      B_pass
        mov     r4,r0
        cmp/eq  #8,r0
        bf      B_pass
        movmu.l r8,@-r15
        mov     r4,r8
        mov.l   =W,r13
        bsr     init
        nop
        ldl     S_CONN,r0
        tst     r0,r0
        bt      B_out
        mov.l   =ATTR,r9
        mov.l   @r9,r0
        cmp/eq  #8,r0
        bf      B_out
        mov.w   @(6,r9),r0
        cmp/eq  #7,r0
        bf      B_out
        bsr     cov_get
        nop
B_out:
        mov     r8,r4
        movmu.l @r15+,r8
B_pass:
        mov.l   =0x18025140,r0
        jmp     @r0
        nop
        .pool

; ===== first use: clear our RAM (RAM is not zero after power-up on real hardware) =====
init:
        mov.l   @r13,r0
        mov.l   =MAGIC,r1
        cmp/eq  r1,r0
        bt      init_ret
        sts.l   pr,@-r15
        mov     r13,r4
        mov     #0,r5
        movi20  #0x200,r6
        call    0x1808b368
        mov.l   =MAGIC,r1
        mov.l   r1,@r13
        lds.l   @r15+,pr
init_ret:
        rts
        nop

; ===== callbacks given to the OBEX layer =====
cb_disc:
        mov.l   =W,r1
        mov     #0,r0
        mov.l   r0,@(S_CONN,r1)
        movi20  #S_LAST,r2
        add     r1,r2
        mov.b   r0,@r2
        rts
        nop
cb_zero:
        rts
        mov     #0,r0
        .pool

; ===== find the cover service of the phone and connect to it =====
cov_connect:
        sts.l   pr,@-r15
        mov     #1,r0
        stl     r0,S_STAGE
        mov.l   =PHONE_ADDR,r9
        ; tries are counted per phone address
        lea     S_ADDR,r1
        mov     r9,r2
        mov     #6,r3
cc_cmp: mov.b   @r1+,r0
        mov.b   @r2+,r4
        cmp/eq  r4,r0
        bf      cc_new
        dt      r3
        bf      cc_cmp
        bra     cc_old
        nop
cc_new: lea     S_ADDR,r4
        mov     r9,r5
        mov     #6,r6
        call    0x1808ad78
        mov     #0,r0
        stl     r0,S_TRIES
cc_old: ldl     S_TRIES,r0
        cmp/eq  #3,r0
        jt      cc_ret
        add     #1,r0
        stl     r0,S_TRIES
        ; SDP link
        mov     r9,r4
        lea     S_SDPI,r5
        call    0x1804d77c
        extu.w  r0,r0
        stl     r0,S_ERR
        tst     r0,r0
        jf      cc_ret
        mov     #2,r0
        stl     r0,S_STAGE
        ; search: service class 0x110c (music control target)
        lea     S_CNT,r1
        mov     #0x20,r0
        mov.w   r0,@r1
        movi20  #3000,r0
        mov.l   r0,@-r15
        mov.l   r1,@-r15
        lea     S_SDPI,r1
        mov.w   @r1,r4
        mov.l   =pat_110c,r5
        mov     #5,r6
        lea     S_HANDLES,r7
        call    0x180ca1e8
        add     #8,r15
        extu.w  r0,r10
        tst     r10,r10
        bf      cc_close
        lea     S_CNT,r1
        mov.w   @r1,r0
        tst     r0,r0
        bf      cc_attr
        bra     cc_close
        mov     #1,r10
        poolhere
cc_attr:
        mov     #3,r0
        stl     r0,S_STAGE
        ; attribute 0x000d (additional protocol descriptor lists) of the first record
        movi20  #0x200,r0
        stl     r0,S_LEN
        movi20  #3000,r0
        mov.l   r0,@-r15
        lea     S_LEN,r1
        mov.l   r1,@-r15
        lea     S_SDP,r1
        mov.l   r1,@-r15
        lea     S_SDPI,r1
        mov.w   @r1,r4
        lea     S_HANDLES,r1
        mov.l   @r1,r5
        mov.l   =pat_000d,r6
        mov     #5,r7
        call    0x180ca3c4
        add     #12,r15
        extu.w  r0,r10
cc_close:
        lea     S_SDPI,r1
        mov.w   @r1,r4
        call    0x1804d7b6
        stl     r10,S_ERR
        tst     r10,r10
        jf      cc_ret
        mov     #4,r0
        stl     r0,S_STAGE
        ; look for: L2CAP (19 01 00) with a PSM (09 pp pp), followed by OBEX (35 03 19 00 08)
        ldl     S_LEN,r2
        add     #-10,r2
        cmp/pl  r2
        jf      cc_ret
        lea     S_SDP,r1
cc_scan:
        mov.b   @r1,r0
        cmp/eq  #0x19,r0
        bf      cc_adv
        mov.b   @(1,r1),r0
        cmp/eq  #1,r0
        bf      cc_adv
        mov.b   @(2,r1),r0
        cmp/eq  #0,r0
        bf      cc_adv
        mov.b   @(3,r1),r0
        cmp/eq  #9,r0
        bf      cc_adv
        mov.b   @(6,r1),r0
        cmp/eq  #0x35,r0
        bf      cc_adv
        mov.b   @(7,r1),r0
        cmp/eq  #3,r0
        bf      cc_adv
        mov.b   @(8,r1),r0
        cmp/eq  #0x19,r0
        bf      cc_adv
        mov.b   @(9,r1),r0
        cmp/eq  #0,r0
        bf      cc_adv
        mov.b   @(10,r1),r0
        cmp/eq  #8,r0
        bt      cc_found
cc_adv: add     #1,r1
        dt      r2
        bf      cc_scan
        bra     cc_ret
        nop
cc_found:
        mov.b   @(4,r1),r0
        extu.b  r0,r3
        shll8   r3
        mov.b   @(5,r1),r0
        extu.b  r0,r0
        or      r3,r0
        stl     r0,S_PSM
        mov     #5,r0
        stl     r0,S_STAGE
        ; OBEX context: taken once and kept
        ldl     S_OPEN,r0
        tst     r0,r0
        bf      cc_opened
        lea     S_TX,r0
        stl     r0,S_BUFS
        lea     S_RXF,r0
        stl     r0,S_BUFS+4
        lea     S_RXH,r0
        stl     r0,S_BUFS+8
        movi20  #0x297,r0
        lea     S_BUFS+12,r1
        mov.w   r0,@r1
        lea     S_IDX,r4
        mov     #0,r5
        mov     #0,r6
        lea     S_BUFS,r7
        call    0x180ffa02
        extu.w  r0,r0
        stl     r0,S_ERR
        tst     r0,r0
        jf      cc_ret
        mov     #1,r0
        stl     r0,S_OPEN
        poolhere
cc_opened:
        mov     #6,r0
        stl     r0,S_STAGE
        lea     S_PAR,r4
        mov     #0,r5
        mov     #0x3c,r6
        call    0x1808b368
        lea     S_PAR,r10
        ldl     S_PSM,r0
        mov.w   r0,@(4,r10)             ; PSM of the phone's cover service (goes into the connect request)
        movi20  #0x1003,r0
        mov.w   r0,@(2,r10)             ; own PSM: one of the two the OBEX L2CAP transport registered (0x1001, 0x1003; FUN_18119b32)
        movi20  #2000,r0
        mov.w   r0,@(6,r10)
        mov     r10,r4
        add     #9,r4
        mov     r9,r5
        mov     #6,r6
        call    0x1808ad78
        mov     #0,r0
        mov.l   r0,@(0x10,r10)          ; transport 0 = L2CAP
        mov.l   =cb_zero,r0
        mov.l   r0,@(0x14,r10)
        mov.l   r0,@(0x1c,r10)
        mov.l   =cb_disc,r0
        mov.l   r0,@(0x18,r10)
        movi20  #30000,r0
        mov.l   r0,@(0x28,r10)
        mov.l   r0,@(0x38,r10)
        mov.l   =target,r0
        mov.l   r0,@(0x30,r10)
        mov     #0x10,r0
        mov     r10,r1
        add     #0x34,r1
        mov.b   r0,@r1
        ldl     S_IDX,r4
        mov     r10,r5
        call    0x18100006
        extu.w  r0,r0
        stl     r0,S_ERR
        tst     r0,r0
        jf      cc_ret
        mov.l   @(0x2c,r10),r0
        stl     r0,S_CID
        mov     #0,r0
        stl     r0,S_TRIES
        lea     S_LAST,r1
        mov.b   r0,@r1
        mov     #1,r0
        stl     r0,S_CONN
        mov     #7,r0
        stl     r0,S_STAGE
cc_ret:
        lds.l   @r15+,pr
        rts
        nop
        .pool

; ===== get the picture of the handle at ATTR+10 and pass it to the host =====
cov_get:
        sts.l   pr,@-r15
        mov.l   =ATTR+10,r9
        ; same handle as the last picture sent: nothing to do
        lea     S_LAST,r1
        mov     r9,r2
        mov     #7,r3
cg_cmp: mov.b   @r1+,r0
        mov.b   @r2+,r4
        cmp/eq  r4,r0
        bf      cg_new
        dt      r3
        bf      cg_cmp
        bra     cg_ret
        nop
cg_new: ; handle as 16-bit characters with the end mark
        lea     S_UNI,r1
        mov     r9,r2
        mov     #7,r3
        mov     #0,r4
cg_uni: mov.b   r4,@r1
        mov.b   @r2+,r0
        mov.b   r0,@(1,r1)
        add     #2,r1
        dt      r3
        bf      cg_uni
        mov.w   r4,@r1
        ; request headers: connection id, type, image handle
        ldl     S_IDX,r4
        ldl     S_CID,r5
        call    0x18101c7a
        ldl     S_IDX,r4
        mov     #13,r5
        mov.l   =type_thm,r6
        call    0x18101c34
        lea     S_HDR,r5
        mov     #0x30,r0
        mov.b   r0,@r5
        mov     #0,r0
        mov.b   r0,@(1,r5)
        mov     #16,r0
        mov.w   r0,@(2,r5)
        lea     S_UNI,r0
        mov.l   r0,@(4,r5)
        ldl     S_IDX,r4
        call    0x180ffcaa
        mov     #0,r0
        stl     r0,S_TOTAL
        stl     r0,S_SENT
        stl     r0,S_SEQ
        stl     r0,S_START
        poolhere
cg_loop:
        ldl     S_IDX,r4
        lea     S_FINAL,r5
        lea     S_RESP,r6
        movi20  #30000,r7
        call    0x181008f2
        extu.w  r0,r0
        stl     r0,S_ERR
        tst     r0,r0
        jf      cg_fail
        lea     S_RESP,r1
        mov.b   @r1,r0
        extu.b  r0,r10                  ; 0x10 = more follows, 0x20 = done
        mov     r10,r0
        cmp/eq  #0x10,r0
        bt      cg_ok
        cmp/eq  #0x20,r0
        jf      cg_fail
cg_ok:  ldl     S_START,r0
        tst     r0,r0
        bf      cg_body
        mov     #1,r0
        stl     r0,S_START
        bsr     rd_hdr                  ; Length header (if the phone gives one)
        mov     #-61,r4                 ; 0xc3
        tst     r0,r0
        bf      cg_st
        lea     S_HDR,r1
        mov.l   @(4,r1),r0
        stl     r0,S_TOTAL
cg_st:  bsr     bld_reset               ; frame 0x21f0: total length, handle
        nop
        ldl     S_TOTAL,r5
        call    0x1804ec3e
        lea     S_BLD,r4
        mov     r9,r5
        mov     #7,r6
        call    0x1804ec96
        bsr     frame_send
        movi20  #0x21f0,r4
cg_body:
        bsr     rd_hdr
        mov     #0x48,r4
        tst     r0,r0
        bt      cg_data
        bsr     rd_hdr
        mov     #0x49,r4
        tst     r0,r0
        bf      cg_next
        poolhere
cg_data:
        lea     S_HDR,r1
        mov.w   @(2,r1),r0
        extu.w  r0,r12                  ; bytes
        mov.l   @(4,r1),r11             ; where
cg_chunk:
        tst     r12,r12
        bt      cg_next
        movi20  #200,r14
        cmp/hs  r14,r12
        bt      cg_c1
        mov     r12,r14
cg_c1:  bsr     bld_reset               ; frame 0x21f1: number, length, bytes
        nop
        ldl     S_SEQ,r5
        call    0x1804ebcc
        lea     S_BLD,r4
        mov     r14,r5
        call    0x1804ebcc
        lea     S_BLD,r4
        mov     r11,r5
        mov     r14,r6
        call    0x1804ec96
        bsr     frame_send
        movi20  #0x21f1,r4
        ldl     S_SEQ,r0
        add     #1,r0
        stl     r0,S_SEQ
        ldl     S_SENT,r0
        add     r14,r0
        stl     r0,S_SENT
        add     r14,r11
        bra     cg_chunk
        sub     r14,r12
cg_next:
        mov     r10,r0
        cmp/eq  #0x10,r0
        jt      cg_loop
        ; complete
        bsr     bld_reset               ; frame 0x21f2: status 0, bytes sent
        nop
        mov     #0,r5
        call    0x1804ebb4
        lea     S_BLD,r4
        ldl     S_SENT,r5
        call    0x1804ec3e
        bsr     frame_send
        movi20  #0x21f2,r4
        lea     S_LAST,r4
        mov     r9,r5
        mov     #7,r6
        call    0x1808ad78
        bra     cg_ret
        nop
        .pool
cg_fail:
        bsr     bld_reset               ; frame 0x21f2: status 1, bytes sent
        nop
        mov     #1,r5
        call    0x1804ebb4
        lea     S_BLD,r4
        ldl     S_SENT,r5
        call    0x1804ec3e
        bsr     frame_send
        movi20  #0x21f2,r4
        ; give the session up; the next song detail request connects again
        ldl     S_IDX,r4
        lea     S_RESP,r5
        movi20  #5000,r6
        call    0x1810043e
        mov     #0,r0
        stl     r0,S_CONN
cg_ret:
        lds.l   @r15+,pr
        rts
        nop

; r4 = header id -> r0 = 0 when the answer has it (length at S_HDR+2, pointer or value at S_HDR+4)
rd_hdr:
        sts.l   pr,@-r15
        lea     S_HDR,r5
        mov.b   r4,@r5
        mov     #0,r0
        mov.b   r0,@(1,r5)
        mov.w   r0,@(2,r5)
        mov.l   r0,@(4,r5)
        ldl     S_IDX,r4
        mov     #0,r6
        call    0x180ffd1e
        extu.w  r0,r0
        lds.l   @r15+,pr
        rts
        nop

; empty host frame builder -> r4 = builder
bld_reset:
        lea     S_BLD,r4
        mov     #0,r0
        mov.l   r0,@r4
        lea     S_FRAME,r0
        rts
        mov.l   r0,@(4,r4)

; r4 = opcode: send the built frame to the host
frame_send:
        lea     S_BLD,r5
        mov.l   =0x1804e824,r0
        jmp     @r0
        nop
        .pool

        .align 4
pat_110c:  .byte 0x35,0x03,0x19,0x11,0x0c
        .align 4
pat_000d:  .byte 0x35,0x03,0x09,0x00,0x0d
        .align 4
target:    .byte 0x71,0x63,0xdd,0x54,0x4a,0x7e,0x11,0xe2,0xb4,0x7c,0x00,0x50,0xc2,0x49,0x00,0x48
type_thm:  .asciz "x-bt/img-thm"
        .align 4
'''

def expand(src):
    """Own short forms: lea OFF,rN (address W+OFF; r13 = W)   ldl OFF,rN / stl rN,OFF (32-bit load / store at W+OFF)
    call ADDR (through r0, with an empty delay slot)
    jt / jf LABEL (far conditional jump)   poolhere (literal pool inside a routine, jumped over)."""
    out = []; n = 0
    for line in src.split('\n'):
        code = line.split(';')[0]
        if code.strip() == 'poolhere':          # literal pool in the middle of a routine, jumped over
            n += 1; out += ['        bra __s%d' % n, '        nop', '        .pool', '__s%d:' % n]; continue
        m = re.match(r'^(\s*(?:\w+:)?\s*)(lea|ldl|stl|call|jt|jf)\s+(.+?)\s*$', code)
        if not m: out.append(line); continue
        pre, op, args = m.groups()
        a = [x.strip() for x in args.split(',')]
        if op in ('jt', 'jf'):                  # conditional jump to a far label
            n += 1; out += ['%s%s __s%d' % (pre, 'bf' if op == 'jt' else 'bt', n), '        bra %s' % a[0], '        nop', '__s%d:' % n]; continue
        if op == 'lea': out += ['%smovi20 #%s,%s' % (pre, a[0], a[1]), '        add r13,%s' % a[1]]
        elif op == 'ldl': out.append('%smov.l @(%s,r13),%s' % (pre, a[0], a[1]))
        elif op == 'stl': out.append('%smov.l %s,@(%s,r13)' % (pre, a[0], a[1]))
        else: out += ['%smov.l =%s,r0' % (pre, a[0]), '        jsr @r0', '        nop']
    return '\n'.join(out)

def build(base):
    return sh2asm.Asm(base).assemble(expand(SRC))

def apply(img, BASE, FREE, patch, log):
    code, labels = build(FREE)
    off = FREE - BASE
    if any(b != 0xff for b in img[off:off + len(code)]): raise SystemExit('free flash is not empty')
    img[off:off + len(code)] = code
    log.append((FREE, 'ff..', code.hex(), 'new code: cover client, %d bytes (%08x..%08x)' % (len(code), FREE, FREE + len(code))))
    patch(img, [
        (HOOK_A_LIT, '180250e6', '%08x' % labels['hookA'], 'literal of FUN_1802fa1a: start of song detail requests goes through hookA'),
        (HOOK_B_LIT, '18025140', '%08x' % labels['hookB'], 'literal of FUN_180263c8: after each song detail answer goes through hookB'),
        (POOL_SIZE_LIT, '00086860', '00085860', 'kernel memory pool at 0x1c05b830 made 4 KB smaller: 0x1c0e1090..0x1c0e2090 kept for the cover client'),
    ], log)
    txt = '\nnew code layout:\n'
    for n in ('hookA', 'hookB', 'init', 'cb_disc', 'cb_zero', 'cov_connect', 'cov_get', 'rd_hdr', 'bld_reset', 'frame_send', 'pat_110c', 'pat_000d', 'target', 'type_thm'):
        txt += '  %08x  %s\n' % (labels[n], n)
    return txt

if __name__ == '__main__':
    code, labels = build(0x1837c3d8)
    open('/dev/stdout', 'wb').write(code)
