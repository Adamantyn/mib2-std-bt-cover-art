/*
 * hmipatch - the Bluetooth cover screen patch, done ON THE UNIT with the unit's own file.  Own code.
 *
 *   hmipatch patch IN.ifs OUT.ifs      IN = the unit's screen image (tsd.mibstd2.hmi.ifs).  Adds the method
 *                                      TrackInfo.btCover and sends the one call of getTrackCover to it (same change
 *                                      as ../hmi_universal/mk_btcover_any.py, layout A).  OUT is read back and
 *                                      compared before the tool says OK.
 *   hmipatch startup IN OUT            adds the "at most 3 starts, then the factory image" block to the start script
 *                                      (the block proven on the 0605 unit).  Only when the one mount line is found.
 *   hmipatch same A B                  compares two files (the unit may have no cmp).
 *   hmipatch probe IN.ifs              reads and checks only; prints what it found.
 *   hmipatch patchmod IN OUT           as "patch", but accepts a class file whose zip checksum is stale because
 *                                      ANOTHER mod changed it; then every other file in the jxe must still check
 *                                      out, and the output gets a correct checksum.  "probemod" = the same for probe.
 *   hmipatch apply IN PATCHFILE OUT    patches another unit file (adapter program, view file) with a patch file that
 *                                      holds own bytes only; IN and the result are checked by sha256.  See "apply" below.
 *   hmipatch check IN PATCHFILE        says whether the patch file fits IN; writes nothing.
 *
 * exit codes: 0 done / same, 1 files differ (same), 2 stopped - nothing written, 3 already patched - nothing written.
 * Prints file sizes, counts and positions only.
 *
 * Everything is found by name, nothing by fixed address.  If anything is not as expected the tool stops, says why and
 * writes nothing.   Builds: build.sh (unit, QNX 6.5 ARM), build_desk.sh (same source on the desk, for comparing with
 * the Mac patcher).
 */
#ifdef DESK
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#else
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
typedef long ssize_t;
#define O_RDONLY 0
#define O_WRONLY 1
#define O_CREAT  0x0100
#define O_TRUNC  0x0200
int   open(const char *, int, ...);
int   close(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int   unlink(const char *);
void  exit(int);
void *malloc(size_t);
void *realloc(void *, size_t);
void  free(void *);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int   memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int   strcmp(const char *, const char *);
int   vsnprintf(char *, size_t, const char *, va_list);
#endif
#include <stdarg.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t i32;

static void say(const char *f, ...) {
    char b[400]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a);
    if (n > (int)sizeof b - 1) n = sizeof b - 1;
    if (n > 0) { ssize_t r = write(1, b, (size_t)n); (void)r; }
}
static void stop(const char *f, ...) {
    char b[300]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    say("STOPPED, nothing written: %s\n", b); exit(2);
}
#define need(c, ...) do { if (!(c)) stop(__VA_ARGS__); } while (0)

static u8 *slurp(const char *path, u32 *len) {
    int f = open(path, O_RDONLY); if (f < 0) stop("cannot open %s", path);
    u32 cap = 1u << 22, n = 0; u8 *b = malloc(cap); need(b, "not enough memory");
    for (;;) {
        if (n == cap) { cap *= 2; b = realloc(b, cap); need(b, "not enough memory (%u MB)", cap >> 20); }
        ssize_t r = read(f, b + n, cap - n); if (r < 0) stop("read error on %s", path);
        if (r == 0) break;
        n += (u32)r;
    }
    close(f); *len = n; return b;
}
static int spit(const char *path, const u8 *b, u32 len, int mode) {
    int f = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode); if (f < 0) return -1;
    u32 n = 0;
    while (n < len) { u32 c = len - n > 65536 ? 65536 : len - n; ssize_t r = write(f, b + n, c); if (r <= 0) { close(f); unlink(path); return -1; } n += (u32)r; }
    if (close(f) != 0) { unlink(path); return -1; }
    return 0;
}

static u32 g16(const u8 *p) { return p[0] | p[1] << 8; }
static u32 g32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static void p16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void p32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static u32 cks(const u8 *b, u32 n) { u32 s = 0; for (u32 i = 0; i + 4 <= n; i += 4) s += g32(b + i); return s; }

static u32 crctab[256];
static u32 crc32z(const u8 *b, u32 n) {
    if (!crctab[1]) for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1; crctab[i] = c; }
    u32 c = 0xffffffffu; for (u32 i = 0; i < n; i++) c = crctab[(c ^ b[i]) & 255] ^ (c >> 8);
    return ~c;
}
static int reads_back(const char *path, const u8 *b, u32 len) {     /* 1 = the file holds exactly these bytes */
    static u8 t[65536]; int f = open(path, O_RDONLY); if (f < 0) return 0;
    u32 n = 0; ssize_t r;
    while ((r = read(f, t, sizeof t)) > 0) { if ((u32)r > len - n || memcmp(t, b + n, (size_t)r) != 0) { close(f); return 0; } n += (u32)r; }
    close(f); return r == 0 && n == len;
}
static const u8 *findb(const u8 *h, u32 hl, const u8 *n, u32 nl, u32 from) {
    if (nl == 0 || hl < nl) return 0;
    for (u32 i = from; i + nl <= hl; i++) if (h[i] == n[0] && memcmp(h + i, n, nl) == 0) return h + i;
    return 0;
}

/* ================= LZO1X: own unpacker and own (simple) packer ================= */
/* returns the unpacked length, or -1 */
static int lzo_unpack(const u8 *in, u32 il, u8 *out, u32 ol) {
    const u8 *ip = in, *ie = in + il; u8 *op = out, *oe = out + ol; u32 t; const u8 *m;
#define NI(n) do { if ((u32)(ie - ip) < (u32)(n)) return -1; } while (0)
#define NO(n) do { if ((u32)(oe - op) < (u32)(n)) return -1; } while (0)
    NI(1);
    if (*ip > 17) {
        t = *ip++ - 17;
        if (t < 4) goto match_next;
        NI(t); NO(t); do *op++ = *ip++; while (--t);
        goto first_literal_run;
    }
    for (;;) {
        NI(1); t = *ip++;
        if (t >= 16) goto match;
        if (t == 0) { for (;;) { NI(1); if (*ip) break; t += 255; ip++; } t += 15 + *ip++; }
        t += 3; NI(t); NO(t); do *op++ = *ip++; while (--t);
first_literal_run:
        NI(1); t = *ip++;
        if (t >= 16) goto match;
        NI(1); m = op - (1 + 0x0800) - (t >> 2) - ((u32)*ip++ << 2);
        if (m < out) return -1;
        NO(3); *op++ = *m++; *op++ = *m++; *op++ = *m;
        goto match_done;
        for (;;) {
match:
            if (t >= 64) {
                NI(1); m = op - 1 - ((t >> 2) & 7) - ((u32)*ip++ << 3); t = (t >> 5) - 1;
            } else if (t >= 32) {
                t &= 31;
                if (t == 0) { for (;;) { NI(1); if (*ip) break; t += 255; ip++; } t += 31 + *ip++; }
                NI(2); m = op - 1 - (g16(ip) >> 2); ip += 2;
            } else if (t >= 16) {
                m = op - ((t & 8) << 11); t &= 7;
                if (t == 0) { for (;;) { NI(1); if (*ip) break; t += 255; ip++; } t += 7 + *ip++; }
                NI(2); m -= g16(ip) >> 2; ip += 2;
                if (m == op) { return ip == ie ? (int)(op - out) : -1; }
                m -= 0x4000;
            } else {
                NI(1); m = op - 1 - (t >> 2) - ((u32)*ip++ << 2);
                if (m < out) return -1;
                NO(2); *op++ = *m++; *op++ = *m;
                goto match_done;
            }
            if (m < out) return -1;
            t += 2; NO(t); do *op++ = *m++; while (--t);
match_done:
            t = ip[-2] & 3;
            if (t == 0) break;
match_next:
            NI(t + 1); NO(t); do *op++ = *ip++; while (--t);
            t = *ip++;
        }
    }
#undef NI
#undef NO
}
/* packer: greedy, hash chains; output always starts with a literal run and uses only the plain match forms */
static u8 *zo, *zbase; static int zprev;       /* zprev: position in zo of the byte holding the 2 "literals follow" bits, -1 if none */
static void z_lits(const u8 *p, u32 n) {
    if (n == 0) return;
    if (zprev >= 0 && n <= 3) zbase[zprev] |= (u8)n;
    else if (zprev < 0 && n <= 3) *zo++ = (u8)(17 + n);         /* only possible at the very start */
    else if (n <= 18) *zo++ = (u8)(n - 3);
    else { u32 v = n - 18; *zo++ = 0; while (v > 255) { *zo++ = 0; v -= 255; } *zo++ = (u8)v; }
    memcpy(zo, p, n); zo += n;
}
static void z_match(u32 len, u32 d) {
    if (len <= 8 && d <= 2048) { zprev = (int)(zo - zbase); *zo++ = (u8)(((len - 1) << 5) | (((d - 1) & 7) << 2)); *zo++ = (u8)((d - 1) >> 3); return; }
    if (d <= 16384) {
        if (len <= 33) *zo++ = (u8)(32 | (len - 2));
        else { u32 v = len - 33; *zo++ = 32; while (v > 255) { *zo++ = 0; v -= 255; } *zo++ = (u8)v; }
        p16(zo, (d - 1) << 2);
    } else {
        u32 e = d - 16384;
        if (len <= 9) *zo++ = (u8)(16 | ((e >> 11) & 8) | (len - 2));
        else { u32 v = len - 9; *zo++ = (u8)(16 | ((e >> 11) & 8)); while (v > 255) { *zo++ = 0; v -= 255; } *zo++ = (u8)v; }
        p16(zo, (e & 0x3fff) << 2);
    }
    zprev = (int)(zo - zbase); zo += 2;
}
static u16 zhead[1 << 14], zchain[65536];
#define ZH(q) ((g32(in + (q)) * 2654435761u) >> 18)
static u32 lzo_pack(const u8 *in, u32 il, u8 *out) {
    zbase = zo = out; zprev = -1; u32 i = 0, lit = 0;
    memset(zhead, 0xff, sizeof zhead);
    while (i < il) {
        u32 best = 0, bd = 0;
        if (i + 4 <= il) {
            u32 c = zhead[ZH(i)], mx = il - i; int tries = 64;
            while (c != 0xffff && tries--) {
                u32 d = i - c, l = 0;
                while (l < mx && in[c + l] == in[i + l]) l++;
                if (l > best && l >= 4 && d <= 49150) { best = l; bd = d; if (l == mx) break; }
                u32 nx = zchain[c]; if (nx == 0xffff || nx >= c) break;
                c = nx;
            }
        }
        if (best) {
            z_lits(in + i - lit, lit); lit = 0;
            z_match(best, bd);
            for (u32 k = 0; k < best; k++, i++) if (i + 4 <= il) { u32 h = ZH(i); zchain[i] = zhead[h]; zhead[h] = (u16)i; }
            continue;
        }
        if (i + 4 <= il) { u32 h = ZH(i); zchain[i] = zhead[h]; zhead[h] = (u16)i; }
        i++; lit++;
    }
    z_lits(in + il - lit, lit);
    *zo++ = 0x11; *zo++ = 0; *zo++ = 0;
    return (u32)(zo - out);
}

/* ================= the class file ================= */
static u8 *rom; static u32 olen, cur, maxlen;          /* class file: start in memory, stock length, length now, limit */
static u32 CLS, CEND; static u8 *oc;                   /* the class: stock copy (reads of the stock class go there) */
static const u8 *O(u32 p, u32 n) {
    need(p <= olen && n <= olen - p, "a pointer in the class file leads outside the file");
    return (oc && p >= CLS && p < CEND) ? oc + (p - CLS) : rom + p;
}
static u32 o16(u32 p) { return g16(O(p, 2)); }
static u32 o32(u32 p) { return g32(O(p, 4)); }
static u32 osrp(u32 p) { return p + o32(p); }
static void wsrp(u32 p, u32 target) { p32(rom + p, target - p); }
static int ueq(u32 p, const char *s, u32 sl) { return o16(p) == sl && memcmp(O(p + 2, sl), s, sl) == 0; }
static int ueqz(u32 p, const char *s) { return ueq(p, s, (u32)strlen(s)); }

#define NAME      "de/vw/mib/asl/internal/media/clients/player/TrackInfo"
#define STATE     "de/vw/mib/asl/internal/media/playback/MediaPlayerState"
#define RL        "org/dsi/ifc/global/ResourceLocator"
#define COLLECTOR "generated/de/vw/mib/asl/internal/avdc/audio/transformer/AVDCAudioCurrentTrackInfoCollector"
#define COVER     "/tmp/btcover.jpg"
#define NEWN 13
enum { INVVIRT = 0xb6, INVSTAT = 0xb8, GETSTATIC = 0xb2, PUTFIELD = 0xb5 };

static int ilen(const u8 *c, u32 n, u32 pc) {          /* length of the instruction at pc (J9 flavour) */
    u32 op = c[pc];
    if (op < 16 || (op >= 26 && op < 54) || (op >= 59 && op < 132) || (op >= 133 && op < 153) || (op >= 172 && op < 178) || op == 190 || op == 191 || op == 194 || op == 195 || op == 228) return 1;
    if (op == 16 || op == 18 || (op >= 21 && op <= 25) || (op >= 54 && op <= 58) || op == 188 || op == 169) return 2;
    if (op == 17 || op == 19 || op == 20 || op == 132 || (op >= 178 && op <= 184) || op == 187 || op == 189 || op == 192 || op == 193 || op == 198 || op == 199 || (op >= 153 && op < 169)) return 3;
    if (op == 0xe7 && pc + 2 < n && c[pc + 1] == 0 && c[pc + 2] == 185) return 5;
    if (op == 197) return 4;
    if (op == 200 || op == 201) return 5;
    if (op == 170) { u32 q = (pc + 4) & ~3u; need(q + 12 <= n, "switch table"); i32 lo = (i32)g32(c + q + 4), hi = (i32)g32(c + q + 8); need(hi >= lo && hi - lo < 4096, "switch table"); return (int)(q + 12 + 4 * (u32)(hi - lo + 1) - pc); }
    if (op == 171) { u32 q = (pc + 4) & ~3u; need(q + 8 <= n, "switch table"); u32 k = g32(c + q + 4); need(k < 4096, "switch table"); return (int)(q + 8 + 8 * k - pc); }
    stop("instruction %#x at %u is not in this tool's table", op, pc); return 0;
}

struct meth { u32 at, name, sig, mods, stack, argc, temps, clen; u8 *code; int isupd; };
static struct meth M[64]; static u32 nmeth;
static u32 CP, RAM, ROM; static u8 kinds[256];        /* 0 none 1 string 2 class 3 reference */
static u32 cpo(u32 i) { return CP + 8 * i; }
static int used[256];
static void used_with(u32 op) {
    memset(used, 0, sizeof used);
    for (u32 k = 0; k < nmeth; k++) for (u32 pc = 0; pc < M[k].clen; ) {
        int n = ilen(M[k].code, M[k].clen, pc);
        if (M[k].code[pc] == op && pc + 2 < M[k].clen) { u32 x = g16(M[k].code + pc + 1); if (x < 256) used[x] = 1; }
        pc += (u32)n;
    }
}
static u32 class_idx(const char *nm) {
    u32 r = 0, c = 0;
    for (u32 i = 0; i < RAM; i++) if (kinds[i] == 2 && ueqz(osrp(cpo(i)), nm)) { r = i; c++; }
    need(c == 1, "class entry found %u times", c); return r;
}
/* reference entry by class name (cls,cl), member name, signature; any of them may be 0; must be used with opcode op */
static u32 ref_idx(const char *cls, u32 cl, const char *nm, const char *sig, u32 op, const char *what) {
    u32 r = 0, c = 0; used_with(op);
    for (u32 i = 0; i < RAM; i++) {
        if (kinds[i] != 3) continue;
        u32 ci = o32(cpo(i)); if (ci >= RAM || kinds[ci] != 2) continue;
        u32 n = osrp(cpo(i) + 4);
        if (cls && !ueq(osrp(cpo(ci)), cls, cl)) continue;
        if (nm && !ueqz(osrp(n), nm)) continue;
        if (sig && !ueqz(osrp(n + 4), sig)) continue;
        if (!used[i]) continue;
        r = i; c++;
    }
    need(c == 1, "entry %s: found %u times", what, c); return r;
}

static u32 pos, lim, inside, outside;
static u32 put(const u8 *b, u32 n, u32 align) {
    u32 p = (pos + align - 1) & ~(align - 1);          /* align is 2 or 4 */
    if (p + n <= lim) { memcpy(rom + p, b, n); pos = p + n; inside += n; return p; }
    u32 al = align > 2 ? align : 2;
    while (cur & (al - 1)) { need(cur < maxlen, "no room behind the class file"); rom[cur++] = 0; }
    need(n <= maxlen - cur, "no room behind the class file");
    p = cur; memcpy(rom + cur, b, n); cur += n; outside += n; return p;
}
static u32 ustr(const char *s) {                        /* an existing string of the file if there is one, else a new one */
    u8 e[300]; u32 sl = (u32)strlen(s); need(sl < 290, "string"); p16(e, sl); memcpy(e + 2, s, sl);
    u32 from = 0;
    for (;;) {
        const u8 *q = findb(rom, olen, e, sl + 2, from); if (!q) break;
        u32 o = (u32)(q - rom);
        if (o % 2 == 0 && !(o >= CLS && o < CEND)) return o;
        from = o + 1;
    }
    return put(e, sl + 2, 2);
}
static u32 nas(u32 n, u32 s) { u8 z[8] = {0}; u32 p = put(z, 8, 4); wsrp(p, n); wsrp(p + 4, s); return p; }
static int printable(u32 p) { u32 l = o16(p); const u8 *b = O(p + 2, l); for (u32 i = 0; i < l; i++) if (b[i] < 0x20 || b[i] > 0x7e) return 0; return 1; }

static u32 find_class(void) {
    u8 e[200]; u32 sl = (u32)strlen(NAME); p16(e, sl); memcpy(e + 2, NAME, sl);
    u32 found = 0, nf = 0, from = 0;
    for (;;) {
        const u8 *q = findb(rom, olen, e, sl + 2, from); if (!q) break;
        u32 s = (u32)(q - rom); from = s + 1;
        if (s % 2) continue;
        for (u32 p = 8; p + 4 <= olen; p += 4) {
            if (p + g32(rom + p) != s) continue;
            u32 c = p - 8; if (c < 0x30 || c + 0x68 > olen) continue;
            u32 sz = g32(rom + c), ra = g32(rom + c + 0x34), ro = g32(rom + c + 0x38);
            if (sz == 0 || sz >= 0x100000 || sz > olen - c || ra == 0 || ra > ro || ro >= 0x10000) continue;
            if (c + 0x28 + g32(rom + c + 0x28) != c + 0x68 + 8 * ro) {
                /* a class we changed before has its field list elsewhere: look for our method name in its methods */
                u32 mo = c + 0x20 + g32(rom + c + 0x20), nm = g32(rom + c + 0x1c);
                for (u32 k = 0; k < nm && k < 60 && mo + 20 <= olen; k++) {
                    u32 nmp = mo + g32(rom + mo);
                    if (nmp + 9 <= olen && g16(rom + nmp) == 7 && memcmp(rom + nmp + 2, "btCover", 7) == 0) { say("already patched: this screen image has the cover method, nothing written\n"); exit(3); }
                    mo += 20 + 4 * (g16(rom + mo + 14) | (u32)rom[mo + 16] << 16);
                }
                continue;
            }
            if (!nf || c != found) { found = c; nf++; }
        }
    }
    need(nf == 1, "class TrackInfo found %u times", nf);
    return found;
}

/* patches the class file in place (rom, olen, room up to maxlen); sets cur = new length */
static void patch_rom(void) {
    need(olen > 0x100 && g32(rom) == 0x4a39394a && g32(rom + 8) == olen - 0x30, "not a class file of the expected kind");
    cur = olen; oc = 0; CLS = CEND = 0;
    u32 c0 = find_class(); u32 SIZE = g32(rom + c0);
    oc = malloc(SIZE); need(oc, "not enough memory"); memcpy(oc, rom + c0, SIZE); CLS = c0; CEND = c0 + SIZE; CP = CLS + 0x68;
    RAM = o32(CLS + 0x34); ROM = o32(CLS + 0x38);
    u32 fields_off = osrp(CLS + 0x28), ifc_off = osrp(CLS + 0x18), meth_off = osrp(CLS + 0x20), kind_off = osrp(CLS + 0x4c), shape_off = osrp(CLS + 0x48);
    u32 nfields = o32(CLS + 0x24); nmeth = o32(CLS + 0x1c);
    need(o32(CLS + 0x14) == 0 && o32(CLS + 0x58) == 0 && osrp(CLS + 0x5c) == ifc_off, "the class has interface or inner-class lists");
    need(nfields < 64 && cpo(ROM) == fields_off && ifc_off == fields_off + 12 * nfields, "field list is not directly behind the constant pool");
    need(CLS < meth_off && meth_off < kind_off && kind_off < shape_off && shape_off < CEND, "parts of the class are not in the expected order");
    need(RAM + NEWN + (ROM - RAM) < 250, "constant pool too big for one-byte numbers");
    need(nmeth > 0 && nmeth < 60, "method count");

    /* ---- methods */
    u32 p = meth_off, nupd = 0;
    for (u32 k = 0; k < nmeth; k++) {
        need(p + 20 <= kind_off, "method list");
        struct meth *m = &M[k]; m->at = p; m->mods = o32(p + 8); need(!(m->mods & 0x00420000), "a method has extra sections");
        u32 words = o16(p + 14) | (u32)O(p + 16, 1)[0] << 16; need(words < 0x4000 && p + 20 + 4 * words <= kind_off, "method list");
        m->name = osrp(p); m->sig = osrp(p + 4); m->stack = o16(p + 12); m->argc = O(p + 17, 1)[0]; m->temps = o16(p + 18);
        m->clen = 4 * words; m->code = malloc(m->clen + 4); need(m->code, "not enough memory"); memcpy(m->code, O(p + 20, m->clen), m->clen);
        if (ueqz(m->name, "btCover")) { say("already patched: this screen image has the cover method, nothing written\n"); exit(3); }
        m->isupd = ueqz(m->name, "updateTrackInfos"); nupd += (u32)m->isupd;
        p += 20 + 4 * words;
    }
    need(p == kind_off, "the methods do not end where the next table starts");
    need(nupd > 0, "updateTrackInfos not found");

    /* ---- constant-pool numbers by name */
    for (u32 i = 0; i < RAM; i++) {
        u32 a = o32(cpo(i)), t = o32(cpo(i) + 4);
        kinds[i] = t == 1 ? 1 : t == 2 ? 2 : (a == 0 && t == 0) ? 0 : 3;
    }
    u32 C_THIS = class_idx(NAME), C_STRING = class_idx("java/lang/String"), C_COLLECTOR = class_idx(COLLECTOR);
    u32 C_GETCOVER = ref_idx(STATE, (u32)strlen(STATE), "getTrackCover", "()L" RL ";", INVVIRT, "getTrackCover");
    u32 C_GETMEDIA = ref_idx(STATE, (u32)strlen(STATE), "getActiveMedia", 0, INVVIRT, "getActiveMedia");
    u32 msig = osrp(osrp(cpo(C_GETMEDIA) + 4) + 4); u32 msl = o16(msig); const u8 *ms = O(msig + 2, msl);
    need(msl > 4 && msl < 200 && memcmp(ms, "()L", 3) == 0 && ms[msl - 1] == ';', "getActiveMedia result");
    char mcls[200]; memcpy(mcls, ms + 3, msl - 4);
    u32 C_ISBT = ref_idx(mcls, msl - 4, "isBT", "()Z", INVVIRT, "isBT");
    u32 C_METAINFOS = ref_idx(NAME, (u32)strlen(NAME), 0, "[L" COLLECTOR ";", GETSTATIC, "the track record list");
    ref_idx(COLLECTOR, (u32)strlen(COLLECTOR), "avdc_audio_current_track_info__cover", 0, PUTFIELD, "the cover column");
    {
        static const char av[] = "avdc_audio_current_track_info__is_cover_available"; u8 e[64]; p16(e, 49); memcpy(e + 2, av, 49);
        need(sizeof av - 1 == 49 && findb(rom, olen, e, 51, 0), "no \"is cover available\" column in this software");
    }
    u32 C_HELPER = RAM, C_FILE = RAM + 1, C_FILEINIT = RAM + 2, C_EXISTS = RAM + 3, C_LASTMOD = RAM + 4, C_RL = RAM + 5, C_RLINIT = RAM + 6,
        C_VALUEOF = RAM + 7, C_CONCAT = RAM + 8, C_SPATH = RAM + 9, C_SSALT = RAM + 10, C_SSUFFIX = RAM + 11, C_AVAIL = RAM + 12;
    u32 NRAM = RAM + NEWN, NROM = ROM + NEWN;

    /* ---- code changes: the call, and every use of a constant that moves up */
    int upd = -1; u32 call_pc = 0, renum = 0;
    for (u32 k = 0; k < nmeth; k++) {
        struct meth *m = &M[k]; u32 calls = 0;
        for (u32 pc = 0; pc < m->clen; ) {
            u32 op = m->code[pc]; int n = ilen(m->code, m->clen, pc);
            if (pc + (u32)n > m->clen) { need(op == 0 && m->clen - pc < 4, "code runs past its end"); break; }
            if (op == 0x14 && g16(m->code + pc + 1) >= RAM) { p16(m->code + pc + 1, g16(m->code + pc + 1) + NEWN); renum++; }
            else if (op == 0x12) need(m->code[pc + 1] < RAM, "one-byte constant in the moved range");
            else if (op == 0x13) need(g16(m->code + pc + 1) < RAM, "two-byte constant in the moved range");
            if (op == INVVIRT && g16(m->code + pc + 1) == C_GETCOVER) { m->code[pc] = INVSTAT; p16(m->code + pc + 1, C_HELPER); calls++; call_pc = pc; }
            pc += (u32)n;
        }
        if (calls) { need(calls == 1 && upd < 0 && m->isupd, "getTrackCover is called in more than one place"); upd = (int)k; }
    }
    need(upd >= 0, "no call of getTrackCover in updateTrackInfos");
    { u32 s = M[upd].sig; u32 l = (u32)strlen("(L" STATE ";"); need(o16(s) >= l && memcmp(O(s + 2, l), "(L" STATE ";", l) == 0, "updateTrackInfos has another shape"); }

    /* ---- the new method (75 bytes) */
    u8 h[76]; u32 n = 0;
#define B(x) h[n++] = (u8)(x)
#define W(o, i) do { B(o); B((i) & 255); B((i) >> 8); } while (0)
    B(0x2a); W(INVVIRT, C_GETCOVER); B(0x4c);
    B(0x2a); W(INVVIRT, C_GETMEDIA); B(0x4d);
    B(0x2c); W(0xc6, 73 - 11);
    B(0x2c); W(INVVIRT, C_ISBT); W(0x99, 73 - 18);
    W(0xbb, C_FILE); B(0x59); B(0x12); B(C_SPATH); W(0xb7, C_FILEINIT); B(0x4e);
    B(0x2d); W(INVVIRT, C_EXISTS); W(0x99, 73 - 35);
    W(GETSTATIC, C_METAINFOS); B(0x03); B(0x32); B(0x04); W(PUTFIELD, C_AVAIL);
    W(0xbb, C_RL); B(0x59); B(0x12); B(C_SSALT); B(0x2d); W(INVVIRT, C_LASTMOD); B(0x88); W(INVSTAT, C_VALUEOF);
    W(INVVIRT, C_CONCAT); B(0x12); B(C_SSUFFIX); W(INVVIRT, C_CONCAT); W(0xb7, C_RLINIT); B(0xad);
    need(n == 73, "helper layout"); B(0x2b); B(0xad); B(0);
#undef B
#undef W
    struct meth *H = &M[nmeth]; H->mods = 9; H->stack = 6; H->argc = 1; H->temps = 3; H->clen = 76; H->code = h;

    /* ---- room for the small parts: the place the methods had (layout A) */
    memset(rom + meth_off, 0, kind_off - meth_off); pos = meth_off; lim = kind_off; inside = outside = 0;
    u32 S_HELPER = ustr("btCover"), S_HELPERSIG = ustr("(L" STATE ";)L" RL ";");
    u32 S_FILE = ustr("java/io/File"), S_RL = ustr(RL), S_INIT = ustr("<init>"), S_STRV = ustr("(Ljava/lang/String;)V");
    u32 S_EXISTS = ustr("exists"), S_Z = ustr("()Z"), S_LASTMOD = ustr("lastModified"), S_J = ustr("()J");
    u32 S_VALUEOF = ustr("valueOf"), S_VALUEOFSIG = ustr("(I)Ljava/lang/String;"), S_CONCAT = ustr("concat"), S_CONCATSIG = ustr("(Ljava/lang/String;)Ljava/lang/String;");
    u32 S_PATH = ustr(COVER), S_SALT = ustr("SALT#"), S_SUFFIX = ustr("#" COVER);
    H->name = S_HELPER; H->sig = S_HELPERSIG;
    /* the name/signature records that make room for the longer constant pool move */
    u32 NAS0 = ifc_off; i32 nm_ = (i32)(8 * NEWN) - (i32)(12 * nfields); u32 NMOVE = nm_ > 0 ? (u32)(nm_ + 7) / 8 : 0;
    need(cpo(NROM) <= NAS0 + 8 * NMOVE && NMOVE <= 16 && NAS0 + 8 * NMOVE <= meth_off, "room sum");
    u32 moved[16];
    for (u32 k = 0; k < NMOVE; k++) {
        u32 o = NAS0 + 8 * k, n_ = osrp(o), s_ = osrp(o + 4);
        need(n_ > 0 && n_ < olen && s_ > 0 && s_ < olen && o16(n_) > 0 && o16(n_) < 200 && o16(s_) < 600 && printable(n_) && printable(s_),
             "what lies behind the field list is not name/signature records");
        moved[k] = nas(n_, s_);
    }
    u32 users = 0;
    for (u32 i = 0; i < RAM; i++) {
        if (kinds[i] != 3) continue;
        u32 q = osrp(cpo(i) + 4);
        need(q >= NAS0 && (q - NAS0) % 8 == 0 && q < meth_off, "entry %u points outside the name/signature records", i);
        if ((q - NAS0) / 8 < NMOVE) { wsrp(cpo(i) + 4, moved[(q - NAS0) / 8]); users++; }
    }
    u32 N_HELPER = nas(S_HELPER, S_HELPERSIG), N_FILEINIT = nas(S_INIT, S_STRV), N_EXISTS = nas(S_EXISTS, S_Z), N_LASTMOD = nas(S_LASTMOD, S_J);
    u32 N_VALUEOF = nas(S_VALUEOF, S_VALUEOFSIG), N_CONCAT = nas(S_CONCAT, S_CONCATSIG);
    u32 sa = ustr("avdc_audio_current_track_info__is_cover_available"), sz_ = ustr("Z"); u32 N_AVAIL = nas(sa, sz_);
    u32 nf = put(O(fields_off, 12 * nfields), 12 * nfields, 4);
    for (u32 k = 0; k < 12 * nfields; k += 12) { wsrp(nf + k, osrp(fields_off + k)); wsrp(nf + k + 4, osrp(fields_off + k + 4)); }
    u8 z4[4] = {0}; u32 ni = put(z4, 4, 4);
    /* kind table: groups (kind, count, numbers...) up to ff; constants that moved get their new numbers, ours are added */
    u32 kl = shape_off - kind_off; const u8 *kind = O(kind_off, kl); u8 nk_[600]; u32 nkl = 0, e = 0; u8 seen[256]; memset(seen, 0, sizeof seen);
    need(kl < 400, "kind table");
    while (e < kl && kind[e] != 0xff) {
        u32 c_ = kind[e + 1]; need(e + 2 + c_ < kl, "kind table");
        nk_[nkl++] = kind[e]; nk_[nkl++] = (u8)c_;
        for (u32 k = 0; k < c_; k++) { u32 x = kind[e + 2 + k]; need(x < ROM, "kind table numbers"); if (x >= RAM) { need(!seen[x], "kind table numbers"); seen[x] = 1; x += NEWN; } nk_[nkl++] = (u8)x; }
        e += 2 + c_;
    }
    need(e < kl && kl - e <= 4, "kind table does not end where expected");
    for (u32 k = e + 1; k < kl; k++) need(kind[k] == 0, "kind table does not end where expected");
    for (u32 x = RAM; x < ROM; x++) need(seen[x], "the constants behind the pool are not all in the kind table");
    { u8 add[] = { 0x01, 2, (u8)C_HELPER, (u8)C_VALUEOF, 0x09, 2, (u8)C_FILEINIT, (u8)C_RLINIT, 0x07, 3, (u8)C_EXISTS, (u8)C_LASTMOD, (u8)C_CONCAT, 0xff }; memcpy(nk_ + nkl, add, sizeof add); nkl += sizeof add; }
    while (nkl % 4) nk_[nkl++] = 0;
    u32 nk = put(nk_, nkl, 4);
    /* shape table: 4 bits per constant (1 string, 2 class) */
    u32 nw0 = (ROM + 7) / 8, nw1 = (NROM + 7) / 8; need(shape_off + 4 * nw0 <= CEND, "shape table"); u32 tl = CEND - (shape_off + 4 * nw0); need(tl <= 8, "more than expected behind the shape table");
    u32 sh[40]; need(nw1 <= 36, "shape table"); memset(sh, 0, sizeof sh);
    for (u32 k = 0; k < nw0; k++) sh[k] = o32(shape_off + 4 * k);
#define SHP(i) ((sh[(i) / 8] >> (4 * ((i) % 8))) & 15)
    for (u32 i = 0; i < RAM; i++) need((SHP(i) == 1) == (kinds[i] == 1) && (SHP(i) == 2) == (kinds[i] == 2), "shape table does not match the constant pool at %u", i);
    for (u32 i = RAM; i < 8 * nw0; i++) need(SHP(i) == 0, "shape table has marks behind the pool");
    sh[C_FILE / 8] |= 2u << (4 * (C_FILE % 8)); sh[C_RL / 8] |= 2u << (4 * (C_RL % 8));
    sh[C_SPATH / 8] |= 1u << (4 * (C_SPATH % 8)); sh[C_SSALT / 8] |= 1u << (4 * (C_SSALT % 8)); sh[C_SSUFFIX / 8] |= 1u << (4 * (C_SSUFFIX % 8));
    u8 shb[40 * 4 + 8]; for (u32 k = 0; k < nw1; k++) p32(shb + 4 * k, sh[k]);
    memcpy(shb + 4 * nw1, O(shape_off + 4 * nw0, tl), tl);
    u32 ns = put(shb, 4 * nw1 + tl, 4);

    /* ---- constant pool */
    u8 longs[8 * 64]; u32 ll = 8 * (ROM - RAM); need(ll <= sizeof longs, "pool"); memcpy(longs, O(cpo(RAM), ll), ll);
    memset(rom + cpo(RAM), 0, NAS0 + 8 * NMOVE - cpo(RAM));
#define REF(i, c, nn) do { p32(rom + cpo(i), c); wsrp(cpo(i) + 4, nn); } while (0)
#define CLS_(i, s) do { wsrp(cpo(i), s); p32(rom + cpo(i) + 4, 2); } while (0)
#define STR_(i, s) do { wsrp(cpo(i), s); p32(rom + cpo(i) + 4, 1); } while (0)
    REF(C_HELPER, C_THIS, N_HELPER); CLS_(C_FILE, S_FILE); REF(C_FILEINIT, C_FILE, N_FILEINIT); REF(C_EXISTS, C_FILE, N_EXISTS);
    REF(C_LASTMOD, C_FILE, N_LASTMOD); CLS_(C_RL, S_RL); REF(C_RLINIT, C_RL, N_FILEINIT);
    REF(C_VALUEOF, C_STRING, N_VALUEOF); REF(C_CONCAT, C_STRING, N_CONCAT);
    STR_(C_SPATH, S_PATH); STR_(C_SSALT, S_SALT); STR_(C_SSUFFIX, S_SUFFIX);
    REF(C_AVAIL, C_COLLECTOR, N_AVAIL);
    memcpy(rom + cpo(NRAM), longs, ll);
    p32(rom + CLS + 0x34, NRAM); p32(rom + CLS + 0x38, NROM);

    /* ---- methods: all of them + the new one at the end of the file */
    while (cur % 4) { need(cur < maxlen, "no room behind the class file"); rom[cur++] = 0; }
    u32 nmo = cur;
    for (u32 k = 0; k <= nmeth; k++) {
        struct meth *m = &M[k]; u32 words = m->clen / 4; need(20 + m->clen <= maxlen - cur, "no room behind the class file (the padding behind MIBHMI.jxe is too small)");
        u8 *d = rom + cur; p32(d, m->name - cur); p32(d + 4, m->sig - (cur + 4)); p32(d + 8, m->mods);
        p16(d + 12, m->stack); p16(d + 14, words & 0xffff); d[16] = (u8)(words >> 16); d[17] = (u8)m->argc; p16(d + 18, m->temps);
        memcpy(d + 20, m->code, m->clen); cur += 20 + m->clen;
    }
    p32(rom + CLS + 0x1c, nmeth + 1);
    wsrp(CLS + 0x28, nf); wsrp(CLS + 0x18, ni); wsrp(CLS + 0x5c, ni); wsrp(CLS + 0x4c, nk); wsrp(CLS + 0x48, ns); wsrp(CLS + 0x20, nmo);

    /* ---- the last class of the file reaches the new end; file header (stock values: the class sizes did not change) */
    u32 w = 0x18 + o32(0x18), last = 0; int seenc = 0; u32 ncls = o32(0xc);
    for (u32 k = 0; k < ncls; k++) {
        need(w >= 0x30 && w < olen && o32(w) >= 0x68 && o32(w) <= olen - w, "class walk left the file");
        last = w; if (w == CLS) seenc = 1; w += o32(w);
    }
    need(w == olen && seenc && last != CLS, "class walk does not end at the file end or misses the class");
    p32(rom + last, cur - last); p32(rom + 8, cur - 0x30);
    say("class at %#x size %#x, pool %u/%u, methods %u, fields %u\n", CLS, SIZE, RAM, ROM, nmeth, nfields);
    say("call changed at +%u; long-constant uses renumbered %u; name records moved %u (used by %u entries)\n", call_pc, renum, NMOVE, users);
    say("class file %u -> %u bytes (+%u); small parts inside the class %u bytes, at the file end %u\n", olen, cur, cur - olen, inside, outside);
}

/* ================= the image ================= */
#define BLKSZ 65536u
#define SLACK 8192u     /* most the class file may grow */
static int force_move;     /* test switch "patchmove": move the files behind even when there is room */
static int allow_mod;      /* "patchmod": the class file was changed by another mod, its zip checksum is stale */
static int do_patch(const char *inp, const char *outp, int probe) {
    u32 dl; u8 *d = slurp(inp, &dl);
    need(dl > 0x200 && g32(d + 0x20) == 0x104 && cks(d, 0x104) == 0, "not a screen image file (header)");
    need(g32(d + 0x24) == dl && cks(d + 0x104, dl - 0x104) == 0 && (dl - 0x104) % 4 == 0, "screen image file is damaged (length or checksum)");
    u32 isz = g32(d + 0x2c); need(isz > 0x1000 && isz < 0x8000000, "image size");
    u32 nblk = (isz + BLKSZ - 1) / BLKSZ;
    u8 *img = malloc(isz + 16); u32 *boff = malloc(4 * (nblk + 1)), *blen = malloc(4 * (nblk + 1)), *bsum = malloc(4 * (nblk + 1));
    need(img && boff && blen && bsum, "not enough memory (%u MB needed)", isz >> 20);
    u32 p = 0x104, o = 0, nb = 0;
    for (;;) {
        need(p + 2 <= dl, "packed data ends early"); u32 ln = d[p] << 8 | d[p + 1]; p += 2;
        if (ln == 0) break;
        need(nb < nblk && p + ln <= dl, "more packed blocks than expected");
        int r = lzo_unpack(d + p, ln, img + o, isz - o); need(r > 0 && ((u32)r == BLKSZ || o + (u32)r == isz), "a packed block does not unpack");
        boff[nb] = p; blen[nb] = ln; bsum[nb] = crc32z(img + o, (u32)r); nb++; o += (u32)r; p += ln;
    }
    need(o == isz && nb == nblk && memcmp(img, "imagefs", 7) == 0, "not a packed image file system");
    u32 image_size = g32(img + 8), dir = g32(img + 16);
    need(image_size == isz && cks(img, image_size) == 0, "image checksum");
    /* directory: MIBHMI.jxe and the file behind it */
    u32 q = dir, jq = 0, joff = 0, jsz = 0, nxt = image_size - 4, nfiles = 0;
    for (;;) {
        need(q + 32 <= isz, "directory"); u32 sz = g16(img + q); if (sz == 0) break;
        need(sz >= 24 && q + sz <= isz, "directory");
        if ((g32(img + q + 8) & 0xf000) == 0x8000 && sz > 32) {
            u32 nl = 0; while (32 + nl < sz && img[q + 32 + nl]) nl++;
            if (nl >= 10 && memcmp(img + q + 32 + nl - 10, "MIBHMI.jxe", 10) == 0) { need(!jq, "two MIBHMI.jxe"); jq = q; joff = g32(img + q + 24); jsz = g32(img + q + 28); }
            nfiles++;
        }
        q += sz;
    }
    need(jq && joff < isz && jsz > 1000 && jsz <= isz - joff, "MIBHMI.jxe not found in the image");
    for (q = dir; g16(img + q); q += g16(img + q))
        if ((g32(img + q + 8) & 0xf000) == 0x8000) { u32 fo = g32(img + q + 24); if (fo > joff && fo < nxt) nxt = fo; }
    need(nxt >= joff + jsz, "files overlap");
    u32 room = nxt - joff - jsz, padok = 1, behind = nxt != image_size - 4; for (u32 k = joff + jsz; k < nxt; k++) if (img[k]) { room = 0; padok = 0; break; }
    /* the zip */
    u8 *jx = img + joff; need(jx[0] == 'P' && jx[1] == 'K', "MIBHMI.jxe is not a zip");
    u32 eo = jsz - 22; while (eo > 0 && g32(jx + eo) != 0x06054b50) eo--;
    need(eo > 0, "zip end record");
    u32 zn = g16(jx + eo + 10), cdoff = g32(jx + eo + 16); need(cdoff < eo && zn > 0 && zn < 5000, "zip directory");
    u32 c = cdoff, rcd = 0, rlo = 0, rcs = 0, after = cdoff;
    for (u32 k = 0; k < zn; k++) {
        need(c + 46 <= eo && g32(jx + c) == 0x02014b50, "zip directory entry");
        u32 nl = g16(jx + c + 28), el = g16(jx + c + 30), cl = g16(jx + c + 32);
        if (nl == 11 && memcmp(jx + c + 46, "rom.classes", 11) == 0) { need(!rcd, "two rom.classes"); rcd = c; rlo = g32(jx + c + 42); rcs = g32(jx + c + 20); need(rcs == g32(jx + c + 24), "class file is not stored plain"); }
        c += 46 + nl + el + cl;
    }
    need(rcd && c == eo, "rom.classes not found in MIBHMI.jxe");
    for (c = cdoff; c < eo; c += 46 + g16(jx + c + 28) + g16(jx + c + 30) + g16(jx + c + 32)) { u32 lo = g32(jx + c + 42); if (lo > rlo && lo < after) after = lo; }
    need(rlo + 30 < jsz && g32(jx + rlo) == 0x04034b50 && g16(jx + rlo + 8) == 0, "class file is not stored plain");
    u32 data_at = rlo + 30 + g16(jx + rlo + 26) + g16(jx + rlo + 28);
    need(data_at + rcs <= after && (joff + data_at) % 4 == 0, "class file place in the zip");
    u32 desc = after - (data_at + rcs); need(desc == 0 || desc == 12 || (desc == 16 && g32(jx + data_at + rcs) == 0x08074b50), "zip entry trailer");
    if (crc32z(jx + data_at, rcs) != g32(jx + rcd + 16)) {
        /* Some units carry another mod that changed the class file and left the zip checksum at the factory value.
           Nothing on the unit reads that checksum, so such a unit runs; our tool refuses it, because a wrong checksum
           alone does not say whether the file was changed on purpose or damaged.  With "patchmod" the user says the
           file was changed on purpose, and we then ask the file itself: every OTHER entry of the jxe must still check
           out.  Damage does not land in one entry and leave 4572 of them right.  The image checksum (above) has
           already been verified as well, so the bytes are the ones the unit was running.  Our own output gets a
           correct checksum written in either case. */
        if (!allow_mod) {
            /* Distinct exit 4 (not the usual 2): this is the ONE refusal a caller may safely auto-retry with
               patchmod, because patchmod re-checks every other jxe entry and the image checksum above. */
            say("STOPPED, nothing written: class file checksum in the zip is wrong before the change\n");
            exit(4);
        }
        u32 others = 0;
        for (u32 cc = cdoff; cc < eo; cc += 46 + g16(jx + cc + 28) + g16(jx + cc + 30) + g16(jx + cc + 32)) {
            if (cc == rcd) continue;
            u32 lo2 = g32(jx + cc + 42), cs2 = g32(jx + cc + 20);
            need(g16(jx + cc + 10) == 0, "a file in the jxe is not stored plain");
            need(lo2 + 30 < jsz && g32(jx + lo2) == 0x04034b50, "zip entry header");
            u32 d2 = lo2 + 30 + g16(jx + lo2 + 26) + g16(jx + lo2 + 28);
            need(d2 + cs2 <= jsz, "zip entry place");
            need(crc32z(jx + d2, cs2) == g32(jx + cc + 16), "another file in the jxe has a wrong checksum too");
            others++;
        }
        say("NOTE: the class file was changed by another patch (its zip checksum is the factory one, the data is not).\n"
            "      The other %u files in the jxe all check out and the image checksum is good, so this is a deliberate\n"
            "      change, not damage. Going on; the output gets a correct checksum.\n", others);
    }
    say("screen image %u bytes, unpacked %u, %u files; MIBHMI.jxe %u bytes, free behind it %u; class file %u bytes\n", dl, isz, nfiles, jsz, room, rcs);
    /* the patch: the zip's tail is taken out of the way first */
    u32 tail_at = data_at + rcs, tail_len = jsz - tail_at; u8 *tail = malloc(tail_len + 1); need(tail, "not enough memory"); memcpy(tail, jx + tail_at, tail_len);
    /* the class file is changed in a work copy, so that its new length is known before anything in the image moves */
    u8 *work = malloc(rcs + SLACK + 16); need(work, "not enough memory"); memcpy(work, jx + data_at, rcs); memset(work + rcs, 0, SLACK + 16);
    rom = work; olen = rcs; maxlen = rcs + SLACK;
    patch_rom();
    u32 grow = cur - olen, sh = 0;
    if (force_move && padok && behind) room = 0;
    if (grow > room) {      /* too little padding behind MIBHMI.jxe: the files behind it move up by whole 64 KB blocks,
                               so every packed block behind the gap stays byte for byte what the factory file has */
        need(padok && behind, "no room behind MIBHMI.jxe and the bytes behind it are not plain padding");
        sh = (grow - room + BLKSZ - 1) / BLKSZ * BLKSZ;
    }
    if (probe) { say("probe only: this image can be patched (+%u bytes, %u free%s)\n", grow, room, sh ? "; the files behind move up by 64 KB" : ""); return 0; }
    if (sh) {
        u8 *ni = realloc(img, isz + sh + 16); need(ni, "not enough memory"); img = ni; jx = img + joff;
        memmove(img + nxt + sh, img + nxt, isz - nxt); memset(img + nxt, 0, sh);
        u32 moved = 0;
        for (q = dir; g16(img + q); q += g16(img + q))
            if ((g32(img + q + 8) & 0xf000) == 0x8000) { u32 fo = g32(img + q + 24); if (fo >= nxt) { p32(img + q + 24, fo + sh); moved++; } }
        isz += sh; image_size += sh; p32(img + 8, image_size); nblk = (isz + BLKSZ - 1) / BLKSZ;
        say("no room behind MIBHMI.jxe (%u free, %u needed): %u files behind it moved up by %u bytes, image now %u\n", room, grow, moved, sh, isz);
    }
    memcpy(jx + data_at, work, cur); rom = jx + data_at;
    memcpy(jx + data_at + cur, tail, tail_len);
    u32 crc = crc32z(rom, cur); u8 body[12]; p32(body, crc); p32(body + 4, cur); p32(body + 8, cur);
    if (desc == 16) memcpy(jx + data_at + cur + 4, body, 12); else if (desc == 12) memcpy(jx + data_at + cur, body, 12); else memcpy(jx + rlo + 14, body, 12);
    u32 ncd = cdoff + grow, neo = eo + grow;
    for (c = ncd; c < neo; c += 46 + g16(jx + c + 28) + g16(jx + c + 30) + g16(jx + c + 32)) {
        need(g32(jx + c) == 0x02014b50, "zip directory after the move");
        u32 lo = g32(jx + c + 42); if (lo > rlo) p32(jx + c + 42, lo + grow);
        if (c == rcd + grow) memcpy(jx + c + 16, body, 12);
    }
    need(c == neo && g32(jx + neo) == 0x06054b50, "zip end record after the move");
    p32(jx + neo + 16, ncd);
    p32(img + jq + 28, jsz + grow);
    { u32 s1 = cks(img, image_size); p32(img + image_size - 4, g32(img + image_size - 4) - s1); need(cks(img, image_size) == 0, "image checksum after the change"); }
    /* repack: unchanged blocks keep their packed bytes */
    u32 ocap = dl + (sh ? dl / 4 + 0x200000 : 0x80000); u8 *out = malloc(ocap); u8 *tmp = malloc(BLKSZ + BLKSZ / 4 + 1024), *chk = malloc(BLKSZ + 16); need(out && tmp && chk, "not enough memory");
    u32 on = 0x104, changed = 0; memcpy(out, d, 0x100); memset(out + 0x100, 0, 4); p32(out + 0x2c, isz);
    for (u32 b = 0; b < nblk; b++) {
        u32 bo = b * BLKSZ, bl = isz - bo < BLKSZ ? isz - bo : BLKSZ; const u8 *src; u32 sl;
        u32 bc = crc32z(img + bo, bl), ks = sh / BLKSZ;
        if (b < nb && bc == bsum[b]) { src = d + boff[b]; sl = blen[b]; }
        else if (ks && b >= ks && b - ks < nb && bc == bsum[b - ks]) { src = d + boff[b - ks]; sl = blen[b - ks]; }
        else {
            sl = lzo_pack(img + bo, bl, tmp); src = tmp; changed++;
            need(sl < 65536, "a changed block does not pack small enough");
        }
        int r = lzo_unpack(src, sl, chk, BLKSZ); need(r == (int)bl && memcmp(chk, img + bo, bl) == 0, "block %u does not read back", b);
        need(on + 2 + sl + 16 <= ocap, "output larger than expected");
        out[on] = (u8)(sl >> 8); out[on + 1] = (u8)sl; memcpy(out + on + 2, src, sl); on += 2 + sl;
    }
    out[on++] = 0; out[on++] = 0; while ((on - 0x104) % 4) out[on++] = 0;
    p32(out + on, 0 - cks(out + 0x104, on - 0x104)); on += 4;
    p32(out + 0x24, on); p32(out + 0x100, 0 - cks(out, 0x100));
    need(cks(out, 0x104) == 0 && cks(out + 0x104, on - 0x104) == 0, "output checksums");
    if (spit(outp, out, on, 0644) != 0) stop("cannot write %s (no room?)", outp);
    /* read the written file back and compare */
    if (!reads_back(outp, out, on)) { unlink(outp); stop("the written file does not read back the same"); }
    say("blocks repacked %u of %u; written %u bytes; read back OK\n", changed, nblk, on);
    say("OK\n");
    return 0;
}

/* ================= start script ================= */
static const char BLOCK[] =
"# btcover: use the patched HMI image for at most 3 boots until confirmed (carifs.try = ok)\n"
"HMIIFS=/tsd/hmi/tsd.mibstd2.hmi.ifs\n"
"CARTRY=\n"
"if [ -f /tsd/hmi/tsd.mibstd2.hmi.car.ifs -a -f /tsd/var/carifs.try ] ; then\n"
"   read CARTRY < /tsd/var/carifs.try\n"
"fi\n"
"case \"$CARTRY\" in\n"
"   ok) HMIIFS=/tsd/hmi/tsd.mibstd2.hmi.car.ifs ;;\n"
"   0) HMIIFS=/tsd/hmi/tsd.mibstd2.hmi.car.ifs ; echo 1 > /tsd/var/carifs.try ;;\n"
"   1) HMIIFS=/tsd/hmi/tsd.mibstd2.hmi.car.ifs ; echo 2 > /tsd/var/carifs.try ;;\n"
"   2) HMIIFS=/tsd/hmi/tsd.mibstd2.hmi.car.ifs ; echo 3 > /tsd/var/carifs.try ;;\n"
"esac\n";
/* Second part of the block (added 2026-12-17): the receiver program and the view files are under the same counter.
 * The files tool lists them in /tsd/var/btcover.back while the install is on trial and keeps each old file beside
 * the new one (.before_btcover).  At the 4th start without a confirm the old files are renamed back, with the same
 * remount lines the factory start script uses at its top.  The list is removed, so this runs once. */
static const char EXTRA[] =
"# btcover: 4th start without confirm = the saved receiver and view files come back too\n"
"if [ \"$CARTRY\" = 3 -a -f /tsd/var/btcover.back ] ; then\n"
"   mount -t qnx6 -o remount,rw /dev/hd0t177 /\n"
"   while read BTCF ; do\n"
"      if [ -s \"${BTCF}.before_btcover\" ] ; then\n"
"         mv -f \"${BTCF}.before_btcover\" \"${BTCF}\"\n"
"      fi\n"
"   done < /tsd/var/btcover.back\n"
"   rm -f /tsd/var/btcover.back\n"
"   mount -t qnx6 -o remount,ro /dev/hd0t177 /\n"
"fi\n";
static int do_startup(const char *inp, const char *outp, int probe) {
    u32 n; u8 *s = slurp(inp, &n);
    static const char KEY[] = "mount_ifs -d -T -f /tsd/hmi/tsd.mibstd2.hmi.ifs -m /\" &";
    static const char FILEN[] = "/tsd/hmi/tsd.mibstd2.hmi.ifs";
    need(n > 200 && n < 60000, "start script size");
    if (findb(s, n, (const u8 *)"HMIIFS", 6, 0)) {
        need(findb(s, n, (const u8 *)"/tsd/var/carifs.try", 19, 0) && findb(s, n, (const u8 *)"-f ${HMIIFS} -m /", 17, 0), "start script has an unknown HMIIFS part");
        if (findb(s, n, (const u8 *)"/tsd/var/btcover.back", 21, 0)) {
            need(findb(s, n, (const u8 *)EXTRA, sizeof EXTRA - 1, 0) != 0, "start script has an unknown files fall back part");
            say("start script already has the fall back (screen and files)\n"); return 3;
        }
        /* older block (screen only): its lines from "HMIIFS=" to "esac" must be there exactly, once */
        const char *body = BLOCK; while (*body != '\n') body++; body++; u32 bn = (u32)(sizeof BLOCK - 1 - (body - BLOCK));
        const u8 *b = findb(s, n, (const u8 *)body, bn, 0);
        need(b && !findb(s, n, (const u8 *)body, bn, (u32)(b - s) + 1), "start script has an unknown HMIIFS part");
        if (probe) { say("start script has the older fall back (screen only), the files part can be added\n"); return 5; }
        u32 at = (u32)(b - s) + bn, el = sizeof EXTRA - 1; u8 *o = malloc(n + el + 64); need(o, "not enough memory");
        memcpy(o, s, at); memcpy(o + at, EXTRA, el); memcpy(o + at + el, s + at, n - at);
        if (spit(outp, o, n + el, 0777) != 0) stop("cannot write %s", outp);
        if (!reads_back(outp, o, n + el)) { unlink(outp); stop("the written file does not read back the same"); }
        say("start script %u -> %u bytes (files part added); read back OK\nOK\n", n, n + el);
        return 0;
    }
    const u8 *k = findb(s, n, (const u8 *)KEY, sizeof KEY - 1, 0);
    need(k && !findb(s, n, (const u8 *)KEY, sizeof KEY - 1, (u32)(k - s) + 1), "the screen image mount line was not found exactly once");
    need(!findb(s, n, (const u8 *)FILEN, sizeof FILEN - 1, (u32)(k - s) + 30), "the screen image is named a second time in the start script");
    u32 ls = (u32)(k - s); while (ls > 0 && s[ls - 1] != '\n') ls--;
    const u8 *first = findb(s, n, (const u8 *)FILEN, sizeof FILEN - 1, 0);
    need(first && (u32)(first - s) > ls && first > k - 1 && n - ls > 6 && memcmp(s + ls, "on -p ", 6) == 0 && findb(s + ls, (u32)(k - s) - ls, (const u8 *)"/j9/j9.ifs", 10, 0), "the mount line has another shape");
    need(k[sizeof KEY - 1] == '\n' && s[0] == '#', "the mount line has another shape");
    if (probe) { say("start script: mount line found, fall back can be added\n"); return 0; }
    u32 fo = (u32)(first - s), bl = sizeof BLOCK - 1, on = 0; u8 *o = malloc(n + bl + sizeof EXTRA + 64); need(o, "not enough memory");
    memcpy(o, s, ls); on = ls; memcpy(o + on, BLOCK, bl); on += bl; memcpy(o + on, EXTRA, sizeof EXTRA - 1); on += sizeof EXTRA - 1;
    memcpy(o + on, s + ls, fo - ls); on += fo - ls; memcpy(o + on, "${HMIIFS}", 9); on += 9;
    memcpy(o + on, s + fo + sizeof FILEN - 1, n - fo - (sizeof FILEN - 1)); on += n - fo - (sizeof FILEN - 1);
    if (spit(outp, o, on, 0777) != 0) stop("cannot write %s", outp);
    if (!reads_back(outp, o, on)) { unlink(outp); stop("the written file does not read back the same"); }
    say("start script %u -> %u bytes; read back OK\nOK\n", n, on);
    return 0;
}

/* ================= apply: patch files for the unit's OTHER two files (adapter program, view file) =================
 * The patch files hold own bytes only, never the unit's files.  Both kinds start with the same head (little-endian):
 *   magic(8) | length of the file it is for(4) sha256(32) | length of the result(4) sha256(32) | count(4)
 * and end with a sha256(32) over everything before.
 *   "BTCDELT1"  chunks: offset(4) length(4) bytes.  Result = the file (cut or zero-filled to the result length) with
 *               the chunks written over it.
 *   "BTCZIPF1"  entries of a zip file: name length(2) name | crc before(4) crc after(4) size(4) | change count(4) |
 *               changes: offset(4) length(4) bytes.  Each named entry is unpacked, checked, changed, checked and put
 *               back unpacked ("stored"); every other entry is copied as it is.
 *   "BTCZIPF2"  the same layout, but each named entry is put back PACKED (zlib 1.3.1, raw deflate, level 9) in the
 *               form the entry had: same header, same flags, the sizes in the record behind the data when the entry
 *               has one.  This is the form of the unit's own file.  (A US PQ 0478 unit did not start with a view
 *               file whose three changed entries were stored, so the view patch files are of this kind now.)
 * exit codes of apply/check: 0 done (check: this patch fits), 3 the file already is the result, 4 the patch file is not
 * for this file, 2 stopped. */
/* ---- SHA-256 (own code) ---- */
static uint32_t be4(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void wbe4(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }
static void sha256(const uint8_t *d, uint32_t n, uint8_t out[32]) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
    uint32_t h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    uint32_t total = n + 1 + 8, blocks = (total + 63) / 64;
    for (uint32_t bi = 0; bi < blocks; bi++) {
        uint8_t b[64]; uint32_t w[64], o = bi * 64;
        for (int i = 0; i < 64; i++) { uint32_t q = o + (uint32_t)i; b[i] = q < n ? d[q] : q == n ? 0x80 : 0; }
        if (bi == blocks - 1) { b[59] = (uint8_t)(n >> 29); wbe4(b + 60, n << 3); }
        for (int i = 0; i < 16; i++) w[i] = be4(b + 4 * i);
        for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
        uint32_t a = h[0], bb = h[1], c = h[2], dd = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t t1 = hh + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
            uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & bb) ^ (a & c) ^ (bb & c));
            hh = g; g = f; f = e; e = dd + t1; dd = c; c = bb; bb = a; a = t1 + t2;
        }
        h[0] += a; h[1] += bb; h[2] += c; h[3] += dd; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    for (int i = 0; i < 8; i++) wbe4(out + 4 * i, h[i]);
}

/* ---- inflate (own code): raw deflate data -> out[0..ol); returns the length or -1 ---- */
struct bitrd { const u8 *p; u32 n, pos, bb; int bc; };
static int gb(struct bitrd *s, int n) {
    while (s->bc < n) { if (s->pos >= s->n) return -1; s->bb |= (u32)s->p[s->pos++] << s->bc; s->bc += 8; }
    int v = (int)(s->bb & ((1u << n) - 1)); s->bb >>= n; s->bc -= n; return v;
}
struct huf { u16 cnt[16], sym[288]; };
static int hbuild(struct huf *h, const u8 *len, int n) {
    u16 offs[16]; int left = 1;
    for (int l = 0; l < 16; l++) h->cnt[l] = 0;
    for (int i = 0; i < n; i++) h->cnt[len[i]]++;
    for (int l = 1; l < 16; l++) { left <<= 1; left -= h->cnt[l]; if (left < 0) return -1; }
    offs[1] = 0; for (int l = 1; l < 15; l++) offs[l + 1] = (u16)(offs[l] + h->cnt[l]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (u16)i;
    return left;
}
static int hdec(struct bitrd *s, const struct huf *h) {
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        int b = gb(s, 1); if (b < 0) return -1;
        code |= b; int c = h->cnt[l];
        if (code - c < first) return h->sym[index + (code - first)];
        index += c; first += c; first <<= 1; code <<= 1;
    }
    return -1;
}
static i32 inflate_raw(const u8 *in, u32 il, u8 *out, u32 ol) {
    static const u16 lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const u8  lext[29]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const u16 dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const u8  dext[30]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static const u8  order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    static struct huf hl, hd; static u8 len[320];
    struct bitrd s = { in, il, 0, 0, 0 }; u32 on = 0; int last;
    do {
        last = gb(&s, 1); int type = gb(&s, 2); if (last < 0 || type < 0) return -1;
        if (type == 0) {
            s.bb = 0; s.bc = 0; if (s.pos + 4 > il) return -1;
            u32 n = g16(in + s.pos); if ((n ^ g16(in + s.pos + 2)) != 0xffff) return -1; s.pos += 4;
            if (s.pos + n > il || on + n > ol) return -1;
            memcpy(out + on, in + s.pos, n); on += n; s.pos += n; continue;
        }
        if (type == 3) return -1;
        if (type == 1) {
            int i = 0; for (; i < 144; i++) len[i] = 8; for (; i < 256; i++) len[i] = 9; for (; i < 280; i++) len[i] = 7; for (; i < 288; i++) len[i] = 8;
            hbuild(&hl, len, 288); for (i = 0; i < 30; i++) len[i] = 5; hbuild(&hd, len, 30);
        } else {
            int nl = gb(&s, 5), nd = gb(&s, 5), nc = gb(&s, 4); if (nl < 0 || nd < 0 || nc < 0) return -1;
            nl += 257; nd += 1; nc += 4; if (nl > 286 || nd > 30) return -1;
            int i; for (i = 0; i < nc; i++) { int v = gb(&s, 3); if (v < 0) return -1; len[order[i]] = (u8)v; }
            for (; i < 19; i++) len[order[i]] = 0;
            if (hbuild(&hl, len, 19) != 0) return -1;
            for (i = 0; i < nl + nd;) {
                int sym = hdec(&s, &hl); if (sym < 0) return -1;
                if (sym < 16) { len[i++] = (u8)sym; continue; }
                int prev = 0, rep;
                if (sym == 16) { if (i == 0) return -1; prev = len[i - 1]; rep = gb(&s, 2); if (rep < 0) return -1; rep += 3; }
                else if (sym == 17) { rep = gb(&s, 3); if (rep < 0) return -1; rep += 3; }
                else { rep = gb(&s, 7); if (rep < 0) return -1; rep += 11; }
                if (i + rep > nl + nd) return -1;
                while (rep--) len[i++] = (u8)prev;
            }
            if (len[256] == 0) return -1;
            static u8 dl[32]; memcpy(dl, len + nl, (size_t)nd);
            int e = hbuild(&hl, len, nl); if (e < 0 || (e > 0 && nl - hl.cnt[0] != 1)) return -1;
            e = hbuild(&hd, dl, nd); if (e < 0 || (e > 0 && nd - hd.cnt[0] != 1)) return -1;
        }
        for (;;) {
            int sym = hdec(&s, &hl); if (sym < 0) return -1;
            if (sym < 256) { if (on >= ol) return -1; out[on++] = (u8)sym; continue; }
            if (sym == 256) break;
            sym -= 257; if (sym >= 29) return -1;
            int e = gb(&s, lext[sym]); if (e < 0) return -1; u32 l = lbase[sym] + (u32)e;
            int ds = hdec(&s, &hd); if (ds < 0 || ds >= 30) return -1;
            e = gb(&s, dext[ds]); if (e < 0) return -1; u32 d = dbase[ds] + (u32)e;
            if (d > on || on + l > ol) return -1;
            while (l--) { out[on] = out[on - d]; on++; }
        }
    } while (!last);
    return (i32)on;
}

static const u8 *PT; static u32 PTL;                   /* the patch file */
static u32 ptake(u32 *o, u32 n) { need(*o + n <= PTL - 32 && *o + n >= *o, "patch file: broken (runs past its end)"); u32 r = *o; *o += n; return r; }
/* the zip kind: builds the result in memory */
long btc_pack(const unsigned char *in, unsigned long n, unsigned char *out, unsigned long cap);   /* zpack.c */
static u8 *zip_apply(const u8 *z, u32 zl, u32 o, u32 count, u32 want, u32 *outl, int pack) {
    need(zl > 22, "not a zip file");
    u32 e = zl - 22; while (e > 0 && g32(z + e) != 0x06054b50u) e--;
    need(g32(z + e) == 0x06054b50u, "zip: end record not found");
    u32 n = g16(z + e + 10), cdl = g32(z + e + 12), cdo = g32(z + e + 16);
    need(cdo < zl && cdl <= zl - cdo && cdo + cdl <= e, "zip: directory outside the file");
    u8 *out = malloc(want + 16); need(out, "not enough memory");
    u8 *cd = malloc(cdl); need(cd, "not enough memory"); memcpy(cd, z + cdo, cdl);
    u32 on = 0, c = 0, done = 0;
    for (u32 i = 0; i < n; i++) {
        need(c + 46 <= cdl && g32(cd + c) == 0x02014b50u, "zip: directory entry %u broken", i);
        u32 nl = g16(cd + c + 28), xl = g16(cd + c + 30), cl = g16(cd + c + 32), lo = g32(cd + c + 42);
        need(c + 46 + nl + xl + cl <= cdl, "zip: directory entry %u broken", i);
        u32 nx = c + 46 + nl + xl + cl, end = cdo;       /* this entry's bytes run up to the next entry's start */
        if (i + 1 < n) { need(nx + 46 <= cdl, "zip: directory broken"); end = g32(cd + nx + 42); }
        need(lo < end && end <= cdo && lo + 30 <= end && g32(z + lo) == 0x04034b50u, "zip: entry %u is not where the directory says", i);
        u32 hl = 30 + g16(z + lo + 26) + g16(z + lo + 28);
        need(lo + hl <= end && g16(z + lo + 26) == nl && memcmp(z + lo + 30, cd + c + 46, nl) == 0, "zip: entry %u header does not fit", i);
        u32 q = o, hit = 0, pc = 0, ps = 0, pn = 0, pch = 0;
        for (u32 k = 0; k < count && !hit; k++) {          /* is this one of the named entries? */
            u32 l = g16(PT + ptake(&q, 2)), nm = ptake(&q, l); pc = g32(PT + ptake(&q, 4)); pn = g32(PT + ptake(&q, 4)); ps = g32(PT + ptake(&q, 4));
            u32 nc = g32(PT + ptake(&q, 4)); pch = q;
            if (l == nl && memcmp(PT + nm, cd + c + 46, nl) == 0) { hit = nc + 1; break; }
            for (u32 j = 0; j < nc; j++) { ptake(&q, 4); u32 ll = g32(PT + ptake(&q, 4)); ptake(&q, ll); }
        }
        need(on + (pack && hit ? 0 : end - lo) + (hit && !pack ? ps : 0) <= want, "zip: result would be longer than the patch file says");
        p32(cd + c + 42, on);
        if (!hit) { memcpy(out + on, z + lo, end - lo); on += end - lo; c = nx; continue; }
        u32 meth = g16(cd + c + 10), cs = g32(cd + c + 20), us = g32(cd + c + 24);
        need(us == ps && g32(cd + c + 16) == pc && lo + hl + cs <= end, "zip: a named entry is not the one the patch file is for");
        u8 *d = malloc(ps + 1); need(d, "not enough memory");
        if (meth == 8) need(inflate_raw(z + lo + hl, cs, d, ps) == (i32)ps, "zip: a named entry does not unpack");
        else { need(meth == 0 && cs == ps, "zip: packing method %u not handled", meth); memcpy(d, z + lo + hl, ps); }
        need(crc32z(d, ps) == pc, "zip: a named entry's check value is wrong before the change");
        q = pch;
        for (u32 j = 0; j < hit - 1; j++) { u32 a = g32(PT + ptake(&q, 4)), ll = g32(PT + ptake(&q, 4)), b = ptake(&q, ll); need(a <= ps && ll <= ps - a, "patch file: change outside the entry"); memcpy(d + a, PT + b, ll); }
        need(crc32z(d, ps) == pn, "zip: a named entry's check value is wrong after the change");
        if (pack) {                                       /* packed again, in the entry's own form */
            need(meth == 8, "zip: a named entry is not packed in the unit's file");
            u32 tl = end - (lo + hl + cs);                  /* the record behind the data: 16 with mark, 12 without, or none */
            need(tl == 16 ? g32(z + lo + hl + cs) == 0x08074b50u : tl == 12 || tl == 0, "zip: a named entry does not end as expected");
            u8 *pk = malloc(ps + ps / 8 + 1024); need(pk, "not enough memory");
            long pl = btc_pack(d, ps, pk, ps + ps / 8 + 1024); need(pl > 0, "zip: packing failed");
            need(on + hl + (u32)pl + tl <= want, "zip: result would be longer than the patch file says");
            memcpy(out + on, z + lo, hl);
            if (tl == 0) { p32(out + on + 14, pn); p32(out + on + 18, (u32)pl); p32(out + on + 22, ps); }
            memcpy(out + on + hl, pk, (u32)pl); on += hl + (u32)pl; free(pk); free(d);
            if (tl == 16) { p32(out + on, 0x08074b50u); on += 4; }
            if (tl) { p32(out + on, pn); p32(out + on + 4, (u32)pl); p32(out + on + 8, ps); on += 12; }
            p32(cd + c + 16, pn); p32(cd + c + 20, (u32)pl);
            done++; c = nx; continue;
        }
        memcpy(out + on, z + lo, hl);
        p16(out + on + 6, g16(z + lo + 6) & ~8u); p16(out + on + 8, 0); p32(out + on + 14, pn); p32(out + on + 18, ps); p32(out + on + 22, ps);
        memcpy(out + on + hl, d, ps); on += hl + ps; free(d);
        p16(cd + c + 8, g16(cd + c + 8) & ~8u); p16(cd + c + 10, 0); p32(cd + c + 16, pn); p32(cd + c + 20, ps);
        done++; c = nx;
    }
    need(c == cdl && done == count, "zip: %u of %u named entries found", done, count);
    need(on + cdl + (zl - e) <= want + 16, "zip: result would be longer than the patch file says");
    u32 ncd = on; memcpy(out + on, cd, cdl); on += cdl;
    memcpy(out + on, z + e, zl - e); p32(out + on + 16, ncd); on += zl - e;
    *outl = on; return out;
}
static int do_apply(const char *inp, const char *patchp, const char *outp) {
    u8 dg[32]; u32 il; u8 *in = slurp(inp, &il);
    PT = slurp(patchp, &PTL);
    int kind = PTL >= 8 && memcmp(PT, "BTCDELT1", 8) == 0 ? 1 : PTL >= 8 && memcmp(PT, "BTCZIPF1", 8) == 0 ? 2 : PTL >= 8 && memcmp(PT, "BTCZIPF2", 8) == 0 ? 3 : 0;
    need(kind && PTL >= 8 + 36 + 36 + 4 + 32, "patch file: not one of this tool's patch files");
    sha256(PT, PTL - 32, dg); need(memcmp(dg, PT + PTL - 32, 32) == 0, "patch file: damaged (its own check value is wrong)");
    u32 fl = g32(PT + 8), tl = g32(PT + 44), count = g32(PT + 80), o = 84, on = 0; u8 *out;
    sha256(in, il, dg);
    if (il == tl && memcmp(dg, PT + 48, 32) == 0) { say("the file already is the patched one (%u bytes): nothing to do\n", il); return 3; }
    if (il != fl || memcmp(dg, PT + 12, 32) != 0) { say("this patch file is for another file (it wants %u bytes, the file has %u, or the content differs)\n", fl, il); return 4; }
    if (!outp) { say("the patch file fits this file (%u bytes)\n", il); return 0; }
    if (kind == 1) {
        out = malloc(tl + 1); need(out, "not enough memory"); memset(out, 0, tl); memcpy(out, in, il < tl ? il : tl); on = tl;
        for (u32 k = 0; k < count; k++) { u32 a = g32(PT + ptake(&o, 4)), l = g32(PT + ptake(&o, 4)), b = ptake(&o, l); need(a <= tl && l <= tl - a, "patch file: chunk outside the result"); memcpy(out + a, PT + b, l); }
        need(o == PTL - 32, "patch file: length does not fit");
    } else out = zip_apply(in, il, o, count, tl, &on, kind == 3);
    sha256(out, on, dg);
    need(on == tl && memcmp(dg, PT + 48, 32) == 0, "the result is not the expected file (%u bytes, expected %u)", on, tl);
    if (spit(outp, out, on, 0644) != 0) stop("cannot write %s", outp);
    if (!reads_back(outp, out, on)) { unlink(outp); stop("the written file does not read back the same"); }
    say("%u -> %u bytes, result checked, read back OK\nOK\n", il, on);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 5 && strcmp(argv[1], "apply") == 0) return do_apply(argv[2], argv[3], argv[4]);
    if (argc == 4 && strcmp(argv[1], "check") == 0) return do_apply(argv[2], argv[3], 0);
    if (argc == 4 && strcmp(argv[1], "patch") == 0) return do_patch(argv[2], argv[3], 0);
    if (argc == 4 && strcmp(argv[1], "patchmove") == 0) { force_move = 1; return do_patch(argv[2], argv[3], 0); }
    if (argc == 4 && strcmp(argv[1], "patchmod") == 0) { allow_mod = 1; return do_patch(argv[2], argv[3], 0); }
    if (argc == 3 && strcmp(argv[1], "probemod") == 0) { allow_mod = 1; return do_patch(argv[2], 0, 1); }
    if (argc == 3 && strcmp(argv[1], "probe") == 0) return do_patch(argv[2], 0, 1);
    if (argc == 4 && strcmp(argv[1], "startup") == 0) return do_startup(argv[2], argv[3], 0);
    if (argc == 3 && strcmp(argv[1], "startupprobe") == 0) return do_startup(argv[2], 0, 1);
    if (argc == 4 && strcmp(argv[1], "same") == 0) {
        u32 a, b; u8 *x = slurp(argv[2], &a), *y = slurp(argv[3], &b);
        if (a == b && memcmp(x, y, a) == 0) { say("same (%u bytes)\n", a); return 0; }
        say("DIFFERENT (%u / %u bytes)\n", a, b); return 1;
    }
    if (argc == 3 && strcmp(argv[1], "cksum") == 0) {   /* for units with no cksum: a self-consistent CRC + size */
        u32 n; u8 *x = slurp(argv[2], &n);
        say("%u %u %s\n", crc32z(x, n), n, argv[2]); return 0;
    }
    say("hmipatch patch IN.ifs OUT.ifs | patchmod IN OUT | probe IN.ifs | probemod IN.ifs | startup IN OUT | startupprobe IN | same A B | cksum FILE | apply IN PATCHFILE OUT | check IN PATCHFILE\n");
    return 2;
}
