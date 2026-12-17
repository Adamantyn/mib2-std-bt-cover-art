#!/usr/bin/env python3
"""Cover-art client, second version (image v2, own code, 2026-12-16).
Differences to cover_code.py (v1, kept as it is so that v1 can be rebuilt):
  - no 32-bit instruction in a delay slot (v1 had four `bsr frame_send` + `movi20` pairs: slot-illegal on the real processor);
  - stage reports to the host in frame 0x21f3 {u8 stage, u8 a, u16 b, u32 c} (table in README.md);
  - "no picture for this song": frame 0x21f2 with status 2;
  - the phone's music control version and features are read with the cover service search;
  - connect tries: 3 in a row, then one at every 8th start of song detail requests (v1 stopped for good after 3);
  - the module's own music control record gets the cover feature bits (stub in front of the record builder).
Assembled with sh2asm.py (strict delay slot check) into the free flash."""
import sh2asm
from cover_code import expand, W, POOL_SIZE_LIT, HOOK_A_LIT, HOOK_B_LIT

FEAT_CHECK = 0x1808f31e           # record builder FUN_1808f264: cmp/gt r5,r6 (features > 0x4f -> refused)
FEAT_CALL_LIT = 0x18025480        # literal FUN_18025274 uses to call the record builder
FEAT_OR = 0x0380                  # controller cover bits: 7 GetImageProperties, 8 GetImage, 9 GetLinkedThumbnail

SRC = r'''
        .equ W,        0x1c0e1090
        .equ MAGIC,    0x434f5631
        ; ---- RAM at W (offsets; 0..0x1ff cleared at first use) ----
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
        .equ S_LAST,   0x180       ; handle of the picture the host has (7)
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
        .equ S_ERR,    0x1c8       ; last status seen
        .equ S_HCNT,   0x1cc       ; starts of song detail requests seen (hook A)
        .equ S_DROP,   0x1d0       ; 1 = the cover session was closed from outside since the last stage 1 report
        .equ S_SHOWN,  0x1d4       ; 1 = the host was given a picture (start frame sent) and no removal since
        .equ S_A8,     0x1d8       ; 1 = detail 8 of this round of requests was handled
        .equ S_RVER,   0x1dc       ; phone's music control version << 16 | its feature bits
        .equ S_ST1,    0x1e0       ; last stage 1 state reported, + 1
        .equ S_DG,     0x1e8       ; the four numbers of a stage report (16)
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
        ldl     S_HCNT,r0
        add     #1,r0
        stl     r0,S_HCNT
        mov     #0,r0
        stl     r0,S_A8
        bsr     chk_addr
        nop
        ; r11 = state: bit 0 connected, bit 1 session was closed since the last report, bit 2 no connect try this time
        ldl     S_DROP,r11
        shll    r11
        ldl     S_CONN,r0
        tst     r0,r0
        bt      A_notconn
        bra     A_quiet
        add     #1,r11
A_notconn:
        ldl     S_TRIES,r0
        mov     #3,r1
        cmp/hs  r1,r0
        bf      A_try
        ldl     S_HCNT,r0
        tst     #7,r0
        bt      A_try
        add     #4,r11
A_quiet:                                ; reported only when the state is not the one reported last
        ldl     S_ST1,r0
        mov     r11,r1
        add     #1,r1
        cmp/eq  r1,r0
        bt      A_done
        stl     r1,S_ST1
        bsr     A_report
        nop
        bra     A_done
        nop
A_try:  mov     r11,r1
        add     #1,r1
        stl     r1,S_ST1
        bsr     A_report
        nop
        bsr     cov_connect
        nop
A_done:
        mov     r8,r4
        movmu.l @r15+,r8
        mov.l   =0x180250e6,r0
        jmp     @r0
        nop
A_report:
        sts.l   pr,@-r15
        mov     #0,r0
        stl     r0,S_DROP
        mov     #1,r4
        mov     r11,r5
        ldl     S_TRIES,r6
        ldl     S_HCNT,r7
        bsr     diag
        nop
        lds.l   @r15+,pr
        rts
        nop
        .pool

; ===== hook B: in place of FUN_18025140(r4 = attribute id), then goes on into it =====
; Every call with id 8 means: detail 8 of this song is answered (with content when it comes from the parse loop,
; return address 0x180264a4, and the parsed detail is number 8; otherwise the phone gave nothing for it).
hookB:
        mov     r4,r0
        cmp/eq  #8,r0
        bf      B_pass
        movmu.l r8,@-r15
        sts     pr,r11
        mov     r4,r8
        mov.l   =W,r13
        bsr     init
        nop
        ldl     S_A8,r0
        tst     r0,r0
        bf      B_out
        mov     #1,r0
        stl     r0,S_A8
        mov     #0,r12                  ; length of detail 8
        mov.l   =0x180264a4,r1
        cmp/eq  r1,r11
        bf      B_rep
        mov.l   =ATTR,r9
        mov.l   @r9,r0
        cmp/eq  #8,r0
        bf      B_rep
        mov.w   @(6,r9),r0
        extu.w  r0,r12
B_rep:  mov     #0,r10                  ; 1 = a handle (7 characters)
        mov     r12,r0
        cmp/eq  #7,r0
        bf      B_r1
        mov     #1,r10
B_r1:   mov     #4,r4
        mov     r10,r5
        mov     r12,r6
        ldl     S_CONN,r7
        bsr     diag
        nop
        tst     r10,r10
        bt      B_none
        ldl     S_CONN,r0
        tst     r0,r0
        bt      B_none
        bsr     cov_get
        nop
        bra     B_out
        nop
B_none: bsr     no_pic
        nop
B_out:  mov     r8,r4
        movmu.l @r15+,r8
B_pass: mov.l   =0x18025140,r0
        jmp     @r0
        nop
        .pool

; ===== in front of the record builder FUN_1808f264: cover bits into the feature word of our music control record =====
featstub:
        mov.l   @(4,r15),r0
        movi20  #FEAT_OR,r1
        or      r1,r0
        mov.l   r0,@(4,r15)
        mov.l   =0x1808f264,r1
        jmp     @r1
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

; ===== callbacks given to the OBEX layer (other context: flags only, no frame from here) =====
cb_disc:
        mov.l   =W,r1
        mov     #0,r0
        mov.l   r0,@(S_CONN,r1)
        movi20  #S_LAST,r2
        add     r1,r2
        mov.b   r0,@r2
        mov     #1,r0
        mov.l   r0,@(S_DROP,r1)
        rts
        nop
cb_zero:
        rts
        mov     #0,r0
        .pool

; ===== tries are counted per phone address: another phone starts at 0 =====
chk_addr:
        sts.l   pr,@-r15
        mov.l   =PHONE_ADDR,r2
        lea     S_ADDR,r1
        mov     #6,r3
ca_cmp: mov.b   @r1+,r0
        mov.b   @r2+,r4
        cmp/eq  r4,r0
        bf      ca_new
        dt      r3
        bf      ca_cmp
        bra     ca_ret
        nop
ca_new: lea     S_ADDR,r4
        mov.l   =PHONE_ADDR,r5
        mov     #6,r6
        call    0x1808ad78
        mov     #0,r0
        stl     r0,S_TRIES
        stl     r0,S_ST1
ca_ret: lds.l   @r15+,pr
        rts
        nop
        .pool

; ===== stage report to the host: frame 0x21f3 {u8 r4 stage, u8 r5 a, u16 r6 b, u32 r7 c} =====
diag:
        sts.l   pr,@-r15
        stl     r4,S_DG
        stl     r5,S_DG+4
        stl     r6,S_DG+8
        stl     r7,S_DG+12
        bsr     bld_reset
        nop
        ldl     S_DG,r5
        call    0x1804ebb4
        lea     S_BLD,r4
        ldl     S_DG+4,r5
        call    0x1804ebb4
        lea     S_BLD,r4
        ldl     S_DG+8,r5
        call    0x1804ebcc
        lea     S_BLD,r4
        ldl     S_DG+12,r5
        call    0x1804ec3e
        movi20  #0x21f3,r4
        bsr     frame_send
        nop
        lds.l   @r15+,pr
        rts
        nop

; ===== tell the host that this song has no picture: frame 0x21f2 {2, 0} (only when it holds one) =====
no_pic:
        sts.l   pr,@-r15
        ldl     S_SHOWN,r0
        tst     r0,r0
        bt      np_ret
        mov     #0,r0
        stl     r0,S_SHOWN
        lea     S_LAST,r1
        mov.b   r0,@r1
        bsr     bld_reset
        nop
        mov     #2,r5
        call    0x1804ebb4
        lea     S_BLD,r4
        mov     #0,r5
        call    0x1804ec3e
        movi20  #0x21f2,r4
        bsr     frame_send
        nop
np_ret: lds.l   @r15+,pr
        rts
        nop
        .pool

; ===== find the cover service of the phone and connect to it =====
cov_connect:
        sts.l   pr,@-r15
        mov.l   =PHONE_ADDR,r9
        ldl     S_TRIES,r0
        add     #1,r0
        stl     r0,S_TRIES
        mov     #0,r0
        stl     r0,S_RVER
        ; SDP link
        mov     r9,r4
        lea     S_SDPI,r5
        call    0x1804d77c
        extu.w  r0,r10
        tst     r10,r10
        bt      cc_srch
        bra     cc_sdpfail
        mov     #3,r11
cc_srch:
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
        mov     #4,r11
        tst     r10,r10
        bf      cc_close
        lea     S_CNT,r1
        mov.w   @r1,r0
        tst     r0,r0
        bf      cc_attr
        bra     cc_close
        mov     #1,r11
        poolhere
cc_attr:
        ; attributes 0x0009 (profile version), 0x000d (additional protocol lists), 0x0311 (features) of the first record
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
        mov.l   =pat_attrs,r6
        mov     #11,r7
        call    0x180ca3c4
        add     #12,r15
        extu.w  r0,r10
        mov     #5,r11
        tst     r10,r10
        bf      cc_close
        mov     #0,r11
cc_close:
        lea     S_SDPI,r1
        mov.w   @r1,r4
        call    0x1804d7b6
        tst     r11,r11
        bt      cc_parse
cc_sdpfail:
        mov     #2,r4                   ; stage 2, a = r11 (1 no record, 3 link, 4 search, 5 attribute fetch), b = status
        mov     r11,r5
        mov     r10,r6
        mov     #0,r7
        bsr     diag
        nop
        bra     cc_ret
        nop
        poolhere
cc_parse:
        ; phone's version: 19 11 0e 09 vv vv     its features: 09 03 11 09 ff ff
        mov     #0,r5
        mov     #0,r6
        ldl     S_LEN,r2
        add     #-5,r2
        cmp/pl  r2
        bf      cp_end
        lea     S_SDP,r1
cp_loop:
        mov.b   @(3,r1),r0
        cmp/eq  #9,r0
        bf      cp_adv
        mov.b   @r1,r0
        cmp/eq  #0x19,r0
        bf      cp_f
        mov.b   @(1,r1),r0
        cmp/eq  #0x11,r0
        bf      cp_adv
        mov.b   @(2,r1),r0
        cmp/eq  #0x0e,r0
        bf      cp_adv
        bsr     be16
        nop
        bra     cp_adv
        mov     r0,r5
cp_f:   cmp/eq  #9,r0
        bf      cp_adv
        mov.b   @(1,r1),r0
        cmp/eq  #3,r0
        bf      cp_adv
        mov.b   @(2,r1),r0
        cmp/eq  #0x11,r0
        bf      cp_adv
        bsr     be16
        nop
        mov     r0,r6
cp_adv: add     #1,r1
        dt      r2
        bf      cp_loop
cp_end: shll16  r5
        or      r6,r5
        stl     r5,S_RVER
        ; look for: L2CAP (19 01 00) with a PSM (09 pp pp), followed by OBEX (35 03 19 00 08)
        ldl     S_LEN,r2
        add     #-10,r2
        cmp/pl  r2
        bf      cc_nopsm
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
cc_nopsm:
        mov     #2,r4                   ; stage 2, a = 2: record without a cover service entry
        mov     #2,r5
        mov     #0,r6
        ldl     S_RVER,r7
        bsr     diag
        nop
        bra     cc_ret
        nop
cc_found:
        bsr     be16
        nop
        stl     r0,S_PSM
        mov     #2,r4                   ; stage 2, a = 0: cover service found, b = its PSM
        mov     #0,r5
        mov     r0,r6
        ldl     S_RVER,r7
        bsr     diag
        nop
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
        extu.w  r0,r10
        tst     r10,r10
        bt      cc_ctxok
        bra     cc_confail
        mov     #2,r11
cc_ctxok:
        mov     #1,r0
        stl     r0,S_OPEN
        poolhere
cc_opened:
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
        mov     r10,r12                 ; r12 = parameters
        extu.w  r0,r10
        tst     r10,r10
        bt      cc_conok
        mov     #1,r11
cc_confail:
        stl     r10,S_ERR
        mov     #3,r4                   ; stage 3, a = r11 (1 channel / OBEX connect failed, 2 no OBEX context), b = status
        mov     r11,r5
        mov     r10,r6
        ldl     S_PSM,r7
        bsr     diag
        nop
        bra     cc_ret
        nop
cc_conok:
        mov.l   @(0x2c,r12),r0
        stl     r0,S_CID
        mov     #0,r0
        stl     r0,S_TRIES
        stl     r0,S_DROP
        lea     S_LAST,r1
        mov.b   r0,@r1
        mov     #1,r0
        stl     r0,S_CONN
        mov     #3,r4                   ; stage 3, a = 0: cover session connected
        mov     #0,r5
        mov     #0,r6
        ldl     S_PSM,r7
        bsr     diag
        nop
cc_ret:
        lds.l   @r15+,pr
        rts
        nop
; r1 -> r0 = 16-bit number at r1+4 (high byte first); r3 used
be16:   mov.b   @(4,r1),r0
        extu.b  r0,r3
        shll8   r3
        mov.b   @(5,r1),r0
        extu.b  r0,r0
        rts
        or      r3,r0
        .pool

; ===== get the picture of the handle at ATTR+10 and pass it to the host =====
cov_get:
        sts.l   pr,@-r15
        mov.l   =ATTR+10,r9
        ; same handle as the picture the host has: nothing to do
        lea     S_LAST,r1
        mov     r9,r2
        mov     #7,r3
cg_cmp: mov.b   @r1+,r0
        mov.b   @r2+,r4
        cmp/eq  r4,r0
        bf      cg_new
        dt      r3
        bf      cg_cmp
        mov     #5,r4                   ; stage 5, a = 0xfe: same picture as before, nothing fetched
        movi20  #0xfe,r5
        mov     #0,r6
        mov     #0,r7
        bsr     diag
        nop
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
        mov     #0,r0
        lea     S_RESP,r1
        mov.b   r0,@r1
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
        stl     r0,S_SHOWN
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
        movi20  #0x21f0,r4
        bsr     frame_send
        nop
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
        movi20  #0x21f1,r4
        bsr     frame_send
        nop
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
        movi20  #0x21f2,r4
        bsr     frame_send
        nop
        lea     S_LAST,r4
        mov     r9,r5
        mov     #7,r6
        call    0x1808ad78
        mov     #5,r4                   ; stage 5: a = last OBEX answer code, b = status, c = bytes sent
        mov     r10,r5
        mov     #0,r6
        ldl     S_SENT,r7
        bsr     diag
        nop
        bra     cg_ret
        nop
        .pool
cg_fail:
        bsr     bld_reset               ; frame 0x21f2: status 1 (a started picture broke off) or 2 (nothing came), bytes sent
        nop
        mov     #2,r5
        ldl     S_START,r0
        tst     r0,r0
        bt      cg_f1
        mov     #1,r5
cg_f1:  call    0x1804ebb4
        lea     S_BLD,r4
        ldl     S_SENT,r5
        call    0x1804ec3e
        movi20  #0x21f2,r4
        bsr     frame_send
        nop
        mov     #0,r0
        stl     r0,S_SHOWN
        lea     S_LAST,r1
        mov.b   r0,@r1
        mov     #5,r4                   ; stage 5: a = last OBEX answer code (0 = none came), b = status, c = bytes sent
        lea     S_RESP,r1
        mov.b   @r1,r0
        extu.b  r0,r5
        ldl     S_ERR,r6
        ldl     S_SENT,r7
        bsr     diag
        nop
        ; give the session up; a later start of song detail requests connects again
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
pat_attrs: .byte 0x35,0x09,0x09,0x00,0x09,0x09,0x00,0x0d,0x09,0x03,0x11
        .align 4
target:    .byte 0x71,0x63,0xdd,0x54,0x4a,0x7e,0x11,0xe2,0xb4,0x7c,0x00,0x50,0xc2,0x49,0x00,0x48
type_thm:  .asciz "x-bt/img-thm"
        .align 4
'''.replace('FEAT_OR', '0x%x' % FEAT_OR)

NAMES = ('hookA', 'hookB', 'featstub', 'init', 'cb_disc', 'cb_zero', 'chk_addr', 'diag', 'no_pic', 'cov_connect', 'cov_get',
         'rd_hdr', 'bld_reset', 'frame_send', 'pat_110c', 'pat_attrs', 'target', 'type_thm')

def build(base):
    return sh2asm.Asm(base, strict_slots=True).assemble(expand(SRC))

def apply(img, BASE, FREE, patch, log):
    code, labels = build(FREE)
    off = FREE - BASE
    if any(b != 0xff for b in img[off:off + len(code)]): raise SystemExit('free flash is not empty')
    img[off:off + len(code)] = code
    log.append((FREE, 'ff..', code.hex(), 'new code: cover client v2, %d bytes (%08x..%08x)' % (len(code), FREE, FREE + len(code))))
    patch(img, [
        (HOOK_A_LIT, '180250e6', '%08x' % labels['hookA'], 'literal of FUN_1802fa1a: start of song detail requests goes through hookA'),
        (HOOK_B_LIT, '18025140', '%08x' % labels['hookB'], 'literal of FUN_180263c8: after each song detail answer goes through hookB'),
        (POOL_SIZE_LIT, '00086860', '00085860', 'kernel memory pool at 0x1c05b830 made 4 KB smaller: 0x1c0e1090..0x1c0e2090 kept for the cover client'),
        (FEAT_CHECK, '3657', '0008', 'record builder FUN_1808f264: "features above 0x4f refused" taken out (cmp/gt r5,r6 -> clrt)'),
        (FEAT_CALL_LIT, '1808f264', '%08x' % labels['featstub'], 'literal of FUN_18025274: record builder called through featstub (own music control record: features | 0x%04x)' % FEAT_OR),
    ], log)
    txt = '\nnew code layout:\n'
    for n in NAMES: txt += '  %08x  %s\n' % (labels[n], n)
    return txt

if __name__ == '__main__':
    code, labels = build(0x1837c3d8)
    print(len(code), 'bytes'); [print('%08x %s' % (labels[n], n)) for n in NAMES]
