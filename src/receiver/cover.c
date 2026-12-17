/* cover.c - cover picture receiver inside the unit's wireless adapter program (2026-12-16).
 * The cover build of the Bluetooth module firmware sends the song's picture in frames the adapter does not know:
 *   0x21f0 start {u32 total length (big-endian, 0 = not told), 7 characters picture handle}
 *   0x21f1 piece {u16 running number from 0, u16 length, up to 200 bytes}
 *   0x21f2 end   {u8 status (0 = complete, 1 = failed, 2 = no picture for this song), u32 bytes sent}
 *   0x21f3 stage report (ignored here)
 * Hook: first instruction of HifLib::ParseMessage(result, this, buffer, length, direction). Received frames with these
 * opcodes are taken here and never reach the parser (result filled as the parser does for an unknown opcode, without
 * its error line, frame dump and "unknown opcode" event). All other frames go on unchanged; two of them are looked
 * at only: 0x0401 module started, 0x0409 service disconnect -> the picture file is removed.
 * On a good end the picture becomes /tmp/btcover.jpg, the file the patched music screen shows. The file is complete
 * before this returns, and the adapter handles the song title frame after that.
 * Same rules as the receiver in the Wi-Fi stand-in (patch/wifi_oem/standin/src/ugzwifi.c, BT_COVER).
 * Nothing of the picture, no handle, address or name is logged: numbers only. */
#include "wa.h"
#define COVER_FILE "/tmp/btcover.jpg"
#define COVER_TMP  "/tmp/btcover.jpg.new"
#define COVER_MAX  0x40000
static u8 cov_buf[COVER_MAX];
static u32 cov_n, cov_total, cov_seq;
static int cov_active, cov_bad, cov_norename;
static int (*libc_unlink)(const char *);
static int unlink_looked;

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static u32 rd32(u32 a) { return *(const u32 *)a; }
static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static u32 arm_imm(u32 insn) { u32 rot = ((insn >> 8) & 0xf) * 2, v = insn & 0xff; return rot ? (v >> rot) | (v << (32 - rot)) : v; }

/* The adapter does not import unlink(). Find it in the C library the adapter already uses: the address behind the
 * adapter's own open() import lies in that library; its file header is at the start of that mapping; its symbol table
 * names unlink. Every step is checked; if one fails, no pointer is set and the file is emptied instead of removed. */
static void
find_unlink(void *t)
{
	u32 stub = (u32)&wa_open, w0 = rd32(stub), w1 = rd32(stub + 4), w2 = rd32(stub + 8), fn, base, ph, i, n;
	u32 dyn = 0, symtab = 0, strtab = 0, hash = 0, nsym;
	int fd;

	unlink_looked = 1;
	if ((w0 & 0xfffff000) != 0xe28fc000 || (w1 & 0xfffff000) != 0xe28cc000 || (w2 & 0xfffff000) != 0xe5bcf000) return;
	fd = wa_open(COVER_FILE, O_RDONLY);                 /* one call, so that the import is bound to the library */
	if (fd >= 0) wa_close(fd);
	fn = rd32(stub + 8 + arm_imm(w0) + arm_imm(w1) + (w2 & 0xfff));
	if (fn >= 0x100000 && fn < 0x400000) return;        /* still points into the adapter itself: not bound */
	for (base = fn & ~0xfffu, i = 0; i < 0x400 && rd32(base) != 0x464c457f; i++) base -= 0x1000;
	if (i == 0x400 || (rd32(base + 16) & 0xffff) != 3) return;      /* a shared library */
	ph = base + rd32(base + 28); n = rd32(base + 44) & 0xffff;
	for (i = 0; i < n; i++, ph += 32) if (rd32(ph) == 2) dyn = base + rd32(ph + 8);
	if (!dyn) return;
	for (i = 0; i < 64 && rd32(dyn); i++, dyn += 8) {
		u32 tag = rd32(dyn), v = rd32(dyn + 4);
		if (v < base) v += base;                        /* table addresses may be stored with or without the load address */
		if (tag == 4) hash = v; else if (tag == 5) strtab = v; else if (tag == 6) symtab = v;
	}
	if (!hash || !strtab || !symtab) return;
	nsym = rd32(hash + 4);
	if (nsym > 20000) return;
	for (i = 1; i < nsym; i++) {
		u32 s = symtab + 16 * i, info = *(const u8 *)(s + 12), shndx = *(const u16 *)(s + 14);
		if ((info & 0xf) == 2 && shndx != 0 && streq((const char *)(strtab + rd32(s)), "unlink")) {
			libc_unlink = (int (*)(const char *))(base + rd32(s + 4));
			wa_hiflog(t, 2, "cover: receiver ready (file removal found, %u names looked at)\n", i);
			return;
		}
	}
}
static void
cover_remove(void *t, const char *path)
{
	int fd;

	if (!unlink_looked) find_unlink(t);
	if (libc_unlink) { libc_unlink(path); return; }
	fd = wa_open(path, O_WRONLY | O_TRUNC);             /* no removal possible: an empty file is the best left */
	if (fd >= 0) wa_close(fd);
}
static void
cover_drop(void *t)
{
	cover_remove(t, COVER_TMP);
	cover_remove(t, COVER_FILE);
}
static int
cover_put(const char *path)
{
	u32 off = 0;
	int fd = wa_open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644), r;

	if (fd < 0) return -1;
	while (off < cov_n) {
		r = wa_write(fd, cov_buf + off, cov_n - off);
		if (r <= 0) { wa_close(fd); return -1; }
		off += r;
	}
	wa_close(fd);
	return 0;
}
static int
cover_frame(void *t, const u8 *b, u32 len)
{
	u32 op = b[0] | b[1] << 8, pl = b[2] | b[3] << 8;
	const u8 *p = b + 4;

	if (pl > len - 4) pl = len - 4;
	if (op == 0x21f0) {
		cover_drop(t);
		cov_total = pl >= 4 ? be32(p) : 0; cov_n = 0; cov_seq = 0; cov_bad = 0; cov_active = 1;
		return 1;
	}
	if (op == 0x21f1) {
		u32 seq, n;
		if (!cov_active || pl < 4) { cov_bad = 1; return 1; }
		seq = p[0] << 8 | p[1]; n = p[2] << 8 | p[3];
		if (seq != cov_seq || n + 4 > pl || cov_n + n > COVER_MAX) { cov_bad = 1; return 1; }
		wa_memcpy(cov_buf + cov_n, p + 4, n); cov_n += n; cov_seq++;
		return 1;
	}
	if (op == 0x21f2) {
		u32 st = pl >= 1 ? p[0] : 255;
		int ok;
		if (st == 2) { cov_active = 0; cover_drop(t); wa_hiflog(t, 2, "cover: no picture for this song\n"); return 1; }
		ok = cov_active && !cov_bad && st == 0 && cov_n >= 4 && (cov_total == 0 || cov_total == cov_n)
		    && cov_buf[0] == 0xff && cov_buf[1] == 0xd8;                    /* a JPEG picture, whole */
		cov_active = 0;
		if (!ok) { cover_drop(t); wa_hiflog(t, 2, "cover: end, status %u, %u bytes in %u pieces: not usable\n", st, cov_n, cov_seq); return 1; }
		if (!cov_norename) {
			if (cover_put(COVER_TMP) == 0 && wa_rename(COVER_TMP, COVER_FILE) == 0) {
				wa_hiflog(t, 2, "cover: %u bytes in %u pieces, file written (rename)\n", cov_n, cov_seq); return 1;
			}
			cov_norename = 1; cover_remove(t, COVER_TMP);   /* /tmp on the unit: no rename; write in place from now on */
		}
		cover_remove(t, COVER_FILE);
		if (cover_put(COVER_FILE) != 0) { cover_drop(t); wa_hiflog(t, 2, "cover: file not written\n"); return 1; }
		wa_hiflog(t, 2, "cover: %u bytes in %u pieces, file written (in place)\n", cov_n, cov_seq);
		return 1;
	}
	if (op == 0x21f3) return 1;
	if (op == 0x0401) { cov_active = 0; cover_drop(t); }
	else if (op == 0x0409 && len >= 17 && be32(b + 12) != 0x1) { cov_active = 0; cover_drop(t); }
	return 0;
}
/* called by the stub below; return 1 = frame taken, ParseMessage is not run */
int
cover_hook(u16 *result, u8 *t, const u8 *buf, u32 len, int sending)
{
	const u8 *hif = buf;

	if (sending || buf == 0) return 0;
	if (t[0x15]) { if (len < 3) return 0; hif += 3; len -= 3; }       /* link with a 3-byte length header in front */
	if (len < 4) return 0;
	if (!cover_frame(t, hif, len)) return 0;
	result[0] = (u16)(hif[0] | hif[1] << 8); result[1] = 0; result[2] = 0; result[3] = 0; result[4] = 0; result[5] = 0;
	return 1;
}
__asm__(
"	.text\n	.arm\n	.balign 4\n	.global cover_stub\n	.type cover_stub,%function\n"
"cover_stub:\n"
"	push {r0, r1, r2, r3, r4, lr}\n"
"	ldrb r4, [sp, #24]\n"          /* fifth argument of ParseMessage: 0 = received frame */
"	sub sp, sp, #8\n"
"	str r4, [sp]\n"
"	bl cover_hook\n"
"	add sp, sp, #8\n"
"	cmp r0, #0\n"
"	pop {r0, r1, r2, r3, r4, lr}\n"
"	bxne lr\n"                     /* taken: back to the caller of ParseMessage */
"	mov ip, sp\n"                  /* the instruction the jump replaced */
"	ldr pc, =wa_parse_resume\n"
"	.ltorg\n");
#ifndef WA_PARSE
#define WA_PARSE 0x150394          /* 0605; other versions: -DWA_PARSE=... (build.sh) */
#endif
WA_HOOK_JUMP(WA_PARSE, 0xe1a0c00d, cover_stub);
