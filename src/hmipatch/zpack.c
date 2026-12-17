/* hmipatch: packs one zip entry with zlib 1.3.1 (raw deflate, level 9, the settings the proven files were made with).
 * Kept apart from hmipatch.c because zlib brings its own type names. */
#include "zlib/zlib.h"
void *malloc(unsigned long); void free(void *);
static voidpf za(voidpf o, uInt n, uInt s) { (void)o; return malloc((unsigned long)n * s); }
static void zf(voidpf o, voidpf p) { (void)o; free(p); }
/* zlib wants these two names for wrappers we do not use (raw data has no check value of its own) */
uLong ZEXPORT adler32(uLong a, const Bytef *b, uInt n) { (void)b; (void)n; return a; }
uLong ZEXPORT crc32(uLong c, const Bytef *b, uInt n) { (void)b; (void)n; return c; }
/* returns the packed length, or -1 */
long btc_pack(const unsigned char *in, unsigned long n, unsigned char *out, unsigned long cap) {
    z_stream s; unsigned i; for (i = 0; i < sizeof s; i++) ((unsigned char *)&s)[i] = 0;
    s.zalloc = za; s.zfree = zf;
    if (deflateInit2(&s, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return -1;
    s.next_in = (Bytef *)in; s.avail_in = (uInt)n; s.next_out = out; s.avail_out = (uInt)cap;
    int r = deflate(&s, Z_FINISH); long t = (long)s.total_out; deflateEnd(&s);
    return r == Z_STREAM_END ? t : -1;
}
