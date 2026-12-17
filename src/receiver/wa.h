/* wa.h - our code inside the wireless adapter program (QNX 6.5, ARMv7, soft-float, ARM mode). Freestanding: no libc
 * headers. The adapter's own imports are called through its PLT stubs (wa_<name> in wa_imports.ld, checked against
 * the stock file at every build). Hook records: see patch/wireless_aa/salpatch/src/sal.h; kind 4 = jump (mk_wa.py). */
#ifndef WA_H
#define WA_H
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef unsigned int size_t;
typedef int ssize_t;
#define O_RDONLY 0x0000
#define O_WRONLY 0x0001
#define O_CREAT  0x0100
#define O_TRUNC  0x0200
int wa_open(const char *path, int flags, ...);
ssize_t wa_write(int fd, const void *buf, size_t n);
int wa_close(int fd);
int wa_rename(const char *from, const char *to);
void *wa_memcpy(void *d, const void *s, size_t n);
void wa_hiflog(void *hiflib, int level, const char *fmt, ...);
#define WA_HOOK_(kind, site, expected, fn) WA_HOOK__(kind, site, expected, fn)      /* expands site first */
#define WA_HOOK__(kind, site, expected, fn)                                                                        \
    __asm__(".pushsection .salhooks,\"\",%progbits\n\t.balign 4\n\t.word " #kind ", " #site ", " #expected ", " #fn \
            "\n\t.popsection")
#define WA_HOOK_JUMP(site, expected, fn) WA_HOOK_(4, site, expected, fn)     /* exact stock insn -> b fn */
#endif
