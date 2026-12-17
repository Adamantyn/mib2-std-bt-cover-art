/*
 * btmodtool - talks to the update routine of the unit's Bluetooth module (Alps UGZZF) directly. Own code.
 *
 *   btmodtool [options] info            module numbers: first stage / updater versions, flash id, application header
 *                                       (type, version, date), checksum of the program area
 *   btmodtool [options] dump FILE       reads ONLY the program area into FILE: 0x10000..0x380000 (hardware 1A1A/2A1A)
 *                                       or 0x10000..0x3a5000 (hardware 101A/201A, firmware D366/D408)
 *   btmodtool [options] backup FILE     PRIVATE full read of the 8 MB chip into FILE (holds the module's own address,
 *                                       keys and paired names: keep the file on your own card, show it to nobody)
 *   btmodtool [options] write FILE.mot  erase + write + checks of the program area; only when the module's current
 *                                       program is one this tool knows (table below)
 * options: -p PORT    serial port to the module (unit default /dev/ser2)
 *          -slow      stay at 19200 baud (no rate change)
 *          -hold      hold the unit's Bluetooth programs (slay -h) while the tool works, release them at the end
 *          -recover   allow "write" although the current program is not known (use ONLY after a write by this tool
 *                     was cut off and the state file next to the .mot is gone)
 *
 * How it reaches the module (read from the unit's own program tsd.mibstd2.system.wirelessadapter.main, see README.md):
 *   lines:  the unit's GPIO service "tsd.mibstd2.cpu.gpio", message = three numbers 1, pin, value;
 *           pin 2 = start mode (1 application, 0 update), pin 1 = reset (0 held in reset, 1 released);
 *   update mode: reset held, pin 2 := 0, 50 ms, reset released, 400 ms, SYNC;
 *   link:   serial port, 19200 baud 8N1 raw at first, then SET_BAUDRATE 921600;
 *   frames: big-endian u16 opcode, u16 data length, data; reply u16 opcode, u16 length, u8 status, data.
 * The tool never erases or writes outside 0x10000..0x380000 and never reads outside it except in "backup".
 * It prints numbers, sizes, checksums and status codes only.
 *
 * Builds: build.sh = for the unit (QNX 6.5 ARM); build_desk.sh = -DDESK_EMU, same source, the three low-level parts
 * (serial bytes, the two lines, holding programs) go to the module emulator emu/lab/bin/ugzzf_updsrv over a Unix
 * socket instead. The desk build is never for the unit.
 */
#ifdef DESK_EMU
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/un.h>
#else
#include "qnx_rm.h"
void *realloc(void *, size_t);
char *getenv(const char *);
#define SIGINT 2
#endif

#define PROG_LO   0x010000u            /* program area: the only part this tool erases, writes, or reads in "dump" */
#define PROG_HI_A1A 0x380000u         /* hardware 1A1A / 2A1A (firmware C194, C300): the module's own data follows at 0x380000 */
#define PROG_HI_01A 0x3a5000u         /* hardware 101A / 201A (firmware D366, D408): the program itself runs past 0x380000 */
#define PROG_MAX  PROG_HI_01A
static uint32_t PROG_HI = PROG_HI_A1A;   /* end of the program area for the module / file in hand (set_area) */
static void set_area(unsigned type) { PROG_HI = (type & 0x0f00u) ? PROG_HI_A1A : PROG_HI_01A; }
#define CHIP_SIZE 0x800000u
#define BLK       0x100u

/* timeouts and waits as the unit's own update program uses them (UpdateStm, see README.md), in ms */
#define T_BOOT_DELAY  400
#define T_RESET_PULSE 50
#define T_APP_DELAY   200
#define T_BAUD_DELAY  1000
#define T_SYNC        1000
#define T_CMD         1000
#define T_READ        2000
#define T_WRITE       2000
#define T_ERASE       300000
#define T_SUM         30000
#define BAUD_INIT     19200
#define BAUD_FAST     921600

/* programs this tool knows: end of the program (from the application header) and CALC_CHECKSUM over 0x10000..end */
static struct { uint32_t end, sum; const char *name; } known[8] = {
    { 0x37c3d8, 0x75f267a5, "stock C300" },
    { 0x37cc5c, 0x26999bce, "cover v3 (C300 + cover picture)" },
    { 0x37c3d8, 0x7556f540, "cover v3 written by clip (header end word not raised)" },
    { 0x3a3e70, 0x274de8ab, "stock D408" },
    { 0x3a46f4, 0xd7b62400, "cover v3 (D408 + cover picture)" },
};
static int NKNOWN = 5;
static void known_add(uint32_t end, uint32_t sum, const char *name) {
    for (int i = 0; i < NKNOWN; i++) if (known[i].end == end && known[i].sum == sum) return;
    if (NKNOWN < 8) { known[NKNOWN].end = end; known[NKNOWN].sum = sum; known[NKNOWN].name = name; NKNOWN++; }
}

static volatile int stop_req;
static int in_update, lines_ok = 1, prog_state = -1;      /* prog_state: -1 not looked at, 0 valid, 1 INVALID (write cut off) */
static int opt_slow, opt_hold, opt_recover, held, wrote;
static const char *port = "/dev/ser2";

static void say(const char *fmt, ...) {
    char b[400]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b - 1, fmt, ap); va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
    b[n++] = '\n';
    if (write(1, b, (size_t)n) < 0) { }
}
static uint32_t be4(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void wbe4(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)t.tv_sec * 1000u + (uint32_t)(t.tv_nsec / 1000000); }
static void msleep(unsigned ms) { while (ms) { unsigned k = ms > 200 ? 200 : ms; usleep(k * 1000); ms -= k; } }
static void on_sig(int s) { (void)s; stop_req = 1; }

/* ================================================================ low level: serial bytes, the two lines, hold */
static int fd = -1;
#ifdef DESK_EMU
/* ---- desk: everything goes to the module emulator ---- */
static uint8_t rxq[1 << 17]; static int rxh, rxt;
static int emu_send(const void *p, int n) { const uint8_t *b = p; while (n > 0) { ssize_t k = write(fd, b, (size_t)n); if (k <= 0) { if (k < 0 && errno == EINTR) continue; return -1; } b += k; n -= (int)k; } return 0; }
static int link_open(void) {
    const char *path = getenv("BTMOD_SOCK"); struct sockaddr_un sa;
    if (!path) { say("desk build: set BTMOD_SOCK to the emulator's socket"); return -1; }
    memset(&sa, 0, sizeof sa); sa.sun_family = AF_UNIX; strncpy(sa.sun_path, path, sizeof sa.sun_path - 1);
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa)) { say("desk build: cannot reach the emulator, error %d", errno); return -1; }
    return 0;
}
static int link_baud(uint32_t baud) { uint8_t m[5] = { 'B', (uint8_t)baud, (uint8_t)(baud >> 8), (uint8_t)(baud >> 16), (uint8_t)(baud >> 24) }; return emu_send(m, 5); }
static int link_write(const uint8_t *p, int n) { uint8_t h[3] = { 'D', (uint8_t)n, (uint8_t)(n >> 8) }; return emu_send(h, 3) || emu_send(p, n) ? -1 : 0; }
static uint8_t emu_in[1 << 16]; static int emu_n, emu_state = -1;
static int link_wait(unsigned ms) {           /* waits until at least one more serial byte is there; 1 = yes, 0 = time out, -1 = link lost */
    uint32_t t0 = now_ms();
    for (;;) {
        int p = 0, gotd = 0;
        while (emu_n - p >= 1) {
            if (emu_in[p] == 'D') { if (emu_n - p < 3) break; int n = emu_in[p + 1] | emu_in[p + 2] << 8; if (emu_n - p < 3 + n) break; for (int i = 0; i < n; i++) { rxq[rxt] = emu_in[p + 3 + i]; rxt = (rxt + 1) & 0x1ffff; } p += 3 + n; gotd = 1; }
            else if (emu_in[p] == 'S') { if (emu_n - p < 4) break; emu_state = emu_in[p + 1]; p += 4; }
            else p++;
        }
        memmove(emu_in, emu_in + p, (size_t)(emu_n - p)); emu_n -= p;
        if (gotd || rxh != rxt) return 1;
        uint32_t el = now_ms() - t0; if (el >= ms) return 0;
        fd_set r; FD_ZERO(&r); FD_SET(fd, &r); struct timeval tv = { (ms - el) / 1000, ((ms - el) % 1000) * 1000 };
        int k = select(fd + 1, &r, 0, 0, &tv);
        if (k < 0 && errno != EINTR) return -1;
        if (k > 0) { ssize_t g = read(fd, emu_in + emu_n, sizeof emu_in - (size_t)emu_n); if (g <= 0) return -1; emu_n += (int)g; }
        if (stop_req) return 0;
    }
}
static int link_getc(void) { if (rxh == rxt) return -1; int c = rxq[rxh]; rxh = (rxh + 1) & 0x1ffff; return c; }
static void link_flush(void) { while (link_wait(30) == 1) rxh = rxt; rxh = rxt; }
static int line_set(int pin, int value) {     /* pin 2 = start mode, pin 1 = reset (value 0 = held in reset) */
    uint8_t m[2] = { pin == 2 ? 'P' : 'R', (uint8_t)(pin == 2 ? value : !value) };
    return emu_send(m, 2);
}
static int lines_open(void) { return 0; }
static void hold_programs(int on) { say("desk build: -hold does nothing here (%s)", on ? "hold" : "release"); }
#else
/* ---- unit: serial port, GPIO service, slay ---- */
struct termios_q {                     /* [Q] QNX 6.5 <termios.h>; flag values [V] as wirelessadapter QnxUart sets them */
    uint32_t c_iflag, c_oflag, c_cflag, c_lflag; uint8_t c_cc[40]; uint32_t reserved[3]; uint32_t c_ispeed, c_ospeed;
    uint32_t spare[16];                /* room in case the unit's structure is longer than the public one */
};
int tcgetattr(int, struct termios_q *);
int tcsetattr(int, int, const struct termios_q *);
int cfsetispeed(struct termios_q *, uint32_t);
int cfsetospeed(struct termios_q *, uint32_t);
int tcflush(int, int);
static uint8_t rxq[1 << 12]; static int rxh, rxt;
static int link_baud(uint32_t baud) {
    struct termios_q t; memset(&t, 0, sizeof t);
    if (tcgetattr(fd, &t) == -1) { say("serial port: settings cannot be read, error %d", errno); return -1; }
    t.c_iflag = 4; t.c_oflag = 0; t.c_cflag = 0x8b0; t.c_lflag = 0; t.c_cc[16] = 1; t.c_cc[17] = 0;   /* [V] the unit's own values: 8 data bits, no parity, raw */
    if (cfsetispeed(&t, baud) || cfsetospeed(&t, baud)) { say("serial port: rate %u not accepted, error %d", (unsigned)baud, errno); return -1; }
    if (tcsetattr(fd, 1, &t) == -1) { say("serial port: settings not accepted, error %d", errno); return -1; }
    tcflush(fd, 0);
    return 0;
}
static int link_open(void) {
    fd = open(port, O_RDWR);
    if (fd < 0) { say("serial port %s cannot be opened, error %d", port, errno); return -1; }
    return 0;
}
static int link_write(const uint8_t *p, int n) { while (n > 0) { ssize_t k = write(fd, p, (size_t)n); if (k <= 0) { if (k < 0 && errno == EINTR) continue; return -1; } p += k; n -= (int)k; } return 0; }
static int link_wait(unsigned ms) {
    if (rxh != rxt) return 1;
    uint32_t r[8]; memset(r, 0, sizeof r); r[fd >> 5] |= 1u << (fd & 31);                     /* [Q] fd_set = 256 bits */
    struct timeval_q tv = { (long)(ms / 1000), (long)(ms % 1000) * 1000 };
    int k = select(fd + 1, r, 0, 0, &tv);
    if (k < 0) return errno == EINTR ? 0 : -1;
    if (k == 0) return 0;
    ssize_t g = read(fd, rxq, sizeof rxq); if (g <= 0) return -1;
    rxh = 0; rxt = (int)g; return 1;
}
static int link_getc(void) { if (rxh == rxt) return -1; return rxq[rxh++]; }
static void link_flush(void) { rxh = rxt = 0; tcflush(fd, 0); while (link_wait(30) == 1) rxh = rxt = 0; }

/* the unit's own message library libtsd.common.so (C++ names), used the way wirelessadapter uses it [V 0x1aadd8] */
struct rpcbuf { uint32_t w[4]; };
void *tsd_getNamedObject(const char *) __asm__("_ZN3tsd6common3ipc14getNamedObjectEPKc");
void  tsd_unlinkObject(void *) __asm__("_ZN3tsd6common3ipc12unlinkObjectEPNS1_6ObjectE");
void  tsd_rpc_ctor(struct rpcbuf *) __asm__("_ZN3tsd6common3ipc9RpcBufferC1Ev");
void  tsd_rpc_init(struct rpcbuf *, char *, unsigned) __asm__("_ZN3tsd6common3ipc9RpcBuffer4initEPcj");
void  tsd_rpc_storeInt(struct rpcbuf *, int) __asm__("_ZN3tsd6common3ipc9RpcBuffer8storeIntEi");
int   tsd_send(void *, struct rpcbuf *) __asm__("_ZN3tsd6common3ipc4sendEPNS1_6ObjectERNS1_9RpcBufferE");
void *tsd_createConnectServer(const char *, unsigned) __asm__("_ZN3tsd6common3ipc19createConnectServerEPKcj");
static void *gpio;
static int lines_open(void) {
    /* [V wirelessadapter 0x1afe84] a program first joins the unit's name service "qnx:root" (port 0), then looks names up */
    void *ns = tsd_createConnectServer("qnx:root", 0);
    say("name service qnx:root: %s", ns ? "joined" : "call returned 0");
    gpio = tsd_getNamedObject("tsd.mibstd2.cpu.gpio");
    if (!gpio) { say("the unit's GPIO service was not found: nothing was changed"); return -1; }
    return 0;
}
static int line_set(int pin, int value) {
    struct rpcbuf b; char store[0x20];
    tsd_rpc_ctor(&b); tsd_rpc_init(&b, store, sizeof store);
    tsd_rpc_storeInt(&b, 1); tsd_rpc_storeInt(&b, pin); tsd_rpc_storeInt(&b, value);
    int r = tsd_send(gpio, &b);                 /* the unit's own program does not look at this result [V 0x1aadd8]; shown as a number only */
    say("line %d := %d (send result %d)", pin, value, r);
    return 0;
}
static void hold_programs(int on) {
    static const char *names[] = { "tsd.mibstd2.system.wirelessadapter.main", "ugzwifi" };
    for (int i = 0; i < 2; i++) { char c[120]; snprintf(c, sizeof c, "slay -f %s %s", on ? "-h" : "-u", names[i]); int rc = system(c); say("%s %s: slay returned %d", on ? "hold" : "release", names[i], rc); }
}
#endif

/* ================================================================ update protocol */
static uint8_t rep[0x200]; static int rep_len;          /* data of the last reply (status byte first) */
static uint32_t n_skipped;

static int rd_byte(uint32_t deadline) {
    for (;;) {
        int c = link_getc(); if (c >= 0) return c;
        uint32_t t = now_ms(); if ((int32_t)(deadline - t) <= 0 || stop_req) return -1;
        int k = link_wait(deadline - t); if (k < 0) return -2;
    }
}
/* one request, one reply. Returns the status byte (0..255), 0x100 for a reply without data (SYNC), -1 = no reply in
 * time, -2 = link lost, -3 = reply not usable. */
static int cmd(unsigned op, const uint8_t *d, int n, unsigned tmo) {
    uint8_t f[4 + 0x110], h[4]; int have = 0;
    if (n > 0x110) return -3;
    f[0] = (uint8_t)(op >> 8); f[1] = (uint8_t)op; f[2] = (uint8_t)(n >> 8); f[3] = (uint8_t)n; if (n) memcpy(f + 4, d, (size_t)n);
    if (link_write(f, n + 4)) return -2;
    uint32_t dl = now_ms() + tmo;
    for (;;) {                                           /* find the reply header: the opcode we sent, a sane length */
        int c = rd_byte(dl); if (c < 0) return c;
        if (have == 4) { memmove(h, h + 1, 3); have = 3; n_skipped++; }
        h[have++] = (uint8_t)c;
        if (have < 4) continue;
        if ((unsigned)(h[0] << 8 | h[1]) == op && (h[2] << 8 | h[3]) <= 0x110) break;
    }
    rep_len = h[2] << 8 | h[3];
    for (int i = 0; i < rep_len; i++) { int c = rd_byte(dl); if (c < 0) return c; rep[i] = (uint8_t)c; }
    return rep_len ? rep[0] : 0x100;
}
static int cmd2(unsigned op, uint32_t a, uint32_t b, unsigned tmo) { uint8_t d[8]; wbe4(d, a); wbe4(d + 4, b); return cmd(op, d, 8, tmo); }
/* a request that may be repeated without harm (reads, SYNC): up to "tries" times */
static int cmd_again(unsigned op, const uint8_t *d, int n, unsigned tmo, int tries) {
    int r = -1;
    for (int i = 0; i < tries && !stop_req; i++) { r = cmd(op, d, n, tmo); if (r >= 0 || r == -2) return r; link_flush(); }
    return r;
}
static int sync_module(void) { return cmd_again(0x0000, 0, 0, T_SYNC, 3) == 0x100 ? 0 : -1; }

static int enter_update(int fast) {
    if (line_set(1, 0) || line_set(2, 0)) { lines_ok = 0; return -1; }       /* reset held, start mode := update */
    in_update = 1;
    msleep(T_RESET_PULSE);
    if (line_set(1, 1)) { lines_ok = 0; return -1; }                         /* reset released */
    if (link_baud(BAUD_INIT)) return -1;
    msleep(T_BOOT_DELAY);
    link_flush();
    if (sync_module()) { say("update mode: no answer to SYNC at %d baud (3 tries)", BAUD_INIT); return -1; }
    say("update mode: SYNC answered at %d baud", BAUD_INIT);
    if (!fast) return 0;
    uint8_t d[4]; wbe4(d, BAUD_FAST);
    int st = cmd(0x0201, d, 4, T_CMD);
    if (st != 0) { say("SET_BAUDRATE %d: status %d; staying at %d", BAUD_FAST, st, BAUD_INIT); return st < 0 ? 1 : 0; }
    if (link_baud(BAUD_FAST)) return 1;
    msleep(T_BAUD_DELAY);
    link_flush();
    if (sync_module()) { say("no answer to SYNC at %d baud", BAUD_FAST); return 1; }
    say("update mode: SYNC answered at %d baud", BAUD_FAST);
    return 0;
}
/* update mode with the rate change; if the fast rate does not work: start again and stay slow */
static int start_update(void) {
    int r = enter_update(!opt_slow);
    if (r == 1) { say("starting update mode again, slow"); r = enter_update(0); }
    return r ? -1 : 0;
}
static void leave_update(void) {
    if (!in_update) return;
    int bad = 0;
    bad |= line_set(1, 0);                                   /* reset held */
    bad |= line_set(2, 1);                                   /* start mode := application */
    msleep(T_RESET_PULSE);
    if (prog_state != 1) { bad |= line_set(1, 1); msleep(T_APP_DELAY); }
    if (bad) lines_ok = 0;
    in_update = 0;
}

static int flash_read(uint32_t off, uint32_t n, uint8_t *out) {
    for (int t = 0; t < 3 && !stop_req; t++) {
        int st = cmd2(0x0501, off, n, T_READ);
        if (st == -2) return -2;
        if (st == 0 && rep_len == (int)n + 2) {
            unsigned s = 0; for (uint32_t i = 1; i <= n + 1; i++) s += rep[i];
            if ((~s & 0xff) == 0) { memcpy(out, rep + 1, n); return 0; }
            say("FLASH_READ at %06x: block checksum wrong, try %d", (unsigned)off, t + 1);
        } else say("FLASH_READ at %06x: status %d length %d, try %d", (unsigned)off, st, rep_len, t + 1);
        link_flush();
    }
    return -1;
}
static uint32_t sum32(const uint8_t *p, uint32_t n) { uint32_t s = 0; for (uint32_t i = 0; i + 4 <= n; i += 4) s += be4(p + i); return ~s; }
/* CALC_CHECKSUM: returns 0 and the module's value; *match = the module said "equal to expected" */
static int calc_sum(uint32_t off, uint32_t size, uint32_t expected, uint32_t *val, int *match) {
    uint8_t d[12]; wbe4(d, off); wbe4(d + 4, size); wbe4(d + 8, expected);
    int st = cmd_again(0x0401, d, 12, T_SUM, 2);
    if (st < 0 || rep_len < 5) { say("CALC_CHECKSUM %06x+%06x: status %d length %d", (unsigned)off, (unsigned)size, st, rep_len); return -1; }
    *val = be4(rep + 1); if (match) *match = st == 0;
    if (st != 0 && st != 0x15) { say("CALC_CHECKSUM %06x+%06x: status 0x%02x", (unsigned)off, (unsigned)size, st); return -1; }
    return 0;
}

struct modinfo { int hdr_ok, known_i; uint32_t start, end, sum, flash_size; unsigned type, version; };
static int probe(struct modinfo *m, int print) {
    memset(m, 0, sizeof *m); m->known_i = -1;
    int st = cmd_again(0x0001, 0, 0, T_CMD, 2);
    if (st != 0 || rep_len != 0x11) { say("GET_BOOTVERSION: status %d length %d", st, rep_len); return -1; }
    if (print) say("first stage %02x.%02x.%02x.%02x date %02x%02x-%02x-%02x; updater %02x.%02x.%02x.%02x date %02x%02x-%02x-%02x",
                   rep[1], rep[2], rep[3], rep[4], rep[5], rep[6], rep[7], rep[8], rep[9], rep[10], rep[11], rep[12], rep[13], rep[14], rep[15], rep[16]);
    st = cmd_again(0x0002, 0, 0, T_CMD, 2);
    if (st != 0 || rep_len != 9) { say("GET_ROMINFO: status %d length %d", st, rep_len); return -1; }
    m->flash_size = be4(rep + 5);
    if (print) say("flash chip: maker %02x type %02x device %04x size 0x%x", rep[1], rep[2], rep[3] << 8 | rep[4], (unsigned)m->flash_size);
    uint8_t h[0x20];
    if (flash_read(PROG_LO, 0x20, h)) return -1;
    m->start = be4(h) & 0xffffffu; m->end = be4(h + 4) & 0xffffffu;
    m->type = (unsigned)(h[0x18] << 8 | h[0x19]); m->version = (unsigned)(h[0x1a] << 8 | h[0x1b]);
    if (!memcmp(h + 0x10, "UGZZF   ", 8)) set_area(m->type);
    m->hdr_ok = !memcmp(h + 0x10, "UGZZF   ", 8) && m->start == PROG_LO && m->end > PROG_LO + 0x20 && m->end <= PROG_HI && !(m->end & 3);
    if (!m->hdr_ok) { if (print) say("application header: NOT valid (name or range words wrong; an erased or half-written program looks like this)"); return 0; }
    if (print) say("application header: type %04X version %04X date %02x%02x-%02x-%02x, program 0x%06x..0x%06x (%u bytes)",
                   m->type, m->version, h[0x1c], h[0x1d], h[0x1e], h[0x1f], (unsigned)m->start, (unsigned)m->end, (unsigned)(m->end - m->start));
    if (calc_sum(m->start, m->end - m->start, 0, &m->sum, 0)) return -1;
    for (int i = 0; i < NKNOWN; i++) if (known[i].end == m->end && known[i].sum == m->sum) m->known_i = i;
    if (print) say("program checksum %08x: %s", (unsigned)m->sum, m->known_i >= 0 ? known[m->known_i].name : "NOT in this tool's table");
    return 0;
}

static int save_file(const char *path, const uint8_t *p, uint32_t n) {
    int f = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (f < 0) { say("%s cannot be created, error %d", path, errno); return -1; }
    while (n) { ssize_t k = write(f, p, n > 0x8000 ? 0x8000 : n); if (k <= 0) { say("%s: write failed, error %d", path, errno); close(f); return -1; } p += k; n -= (uint32_t)k; }
    close(f); return 0;
}
static int read_range(uint32_t lo, uint32_t hi, uint8_t *buf, const char *what) {
    uint32_t t0 = now_ms(), next = lo;
    for (uint32_t o = lo; o < hi; o += BLK) {
        if (stop_req) { say("stopped on request at %06x", (unsigned)o); return -1; }
        if (flash_read(o, hi - o > BLK ? BLK : hi - o, buf + (o - lo))) { say("%s: read failed at %06x", what, (unsigned)o); return -1; }
        if (o >= next) { say("%s: %u %%", what, (unsigned)((o - lo) / ((hi - lo) / 100))); next = o + (hi - lo) / 10; }
    }
    say("%s: %u bytes read in %u s", what, (unsigned)(hi - lo), (unsigned)((now_ms() - t0) / 1000));
    return 0;
}
static int do_read_to_file(uint32_t lo, uint32_t hi, const char *path, const char *what) {
    uint8_t *buf = malloc(hi - lo); uint32_t ms = 0; int rc = -1;
    if (!buf) { say("no memory"); return -1; }
    if (read_range(lo, hi, buf, what)) goto out;
    if (calc_sum(lo, hi - lo, 0, &ms, 0)) goto out;
    if (ms != sum32(buf, hi - lo)) { say("%s: the module's checksum over the range differs from the data read: file NOT written", what); goto out; }
    if (lo >= PROG_LO && hi <= PROG_HI) say("%s: every block checksum right, whole-range checksum %08x equal to the module's", what, (unsigned)ms);
    else say("%s: every block checksum right, whole-range checksum equal to the module's (value not shown: private area)", what);
    if (save_file(path, buf, hi - lo)) goto out;
    say("%s: %u bytes written to the file", what, (unsigned)(hi - lo));
    rc = 0;
out: free(buf); return rc;
}

/* ---- update file (Motorola S records, S3 data) ---- */
static uint8_t *fw; static uint32_t fw_lo = 0xffffffffu, fw_hi, fw_start, fw_end, fw_sum; static unsigned fw_type;
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int load_mot(const char *path) {
    int f = open(path, O_RDONLY); if (f < 0) { say("%s cannot be opened, error %d", path, errno); return -1; }
    uint32_t cap = 1 << 20, len = 0; char *t = malloc(cap);
    for (;;) {
        if (!t) { say("no memory"); close(f); return -1; }
        ssize_t k = read(f, t + len, cap - len); if (k < 0) { say("%s: read error %d", path, errno); close(f); return -1; }
        if (k == 0) break;
        len += (uint32_t)k; if (len == cap) { cap *= 2; if (cap > (64u << 20)) { say("update file too large"); close(f); return -1; } t = realloc(t, cap); }
    }
    close(f);
    fw = malloc(PROG_MAX); if (!fw) { say("no memory"); return -1; }
    memset(fw, 0xff, PROG_MAX);
    uint32_t p = 0, nrec = 0; int line = 0, ended = 0;
    while (p < len) {
        uint32_t e = p; while (e < len && t[e] != '\n' && t[e] != '\r') e++;
        uint32_t L = e - p; line++;
        if (L) {
            uint8_t b[300]; unsigned sum = 0; int n = (int)(L - 2) / 2;
            if (t[p] != 'S' || L < 4 || (L & 1) || n > 299) { say("update file line %d: not a record: REFUSED", line); return -1; }
            for (int i = 0; i < n; i++) { int h = hexv(t[p + 2 + 2 * (uint32_t)i]), l = hexv(t[p + 3 + 2 * (uint32_t)i]); if (h < 0 || l < 0) { say("update file line %d: bad hex: REFUSED", line); return -1; } b[i] = (uint8_t)(h << 4 | l); sum += b[i]; }
            if (b[0] != n - 1 || (sum & 0xff) != 0xff) { say("update file line %d: count or checksum wrong: REFUSED", line); return -1; }
            if (ended) { say("update file line %d: record after the end record: REFUSED", line); return -1; }
            char ty = t[p + 1];
            if (ty == '7' || ty == '8' || ty == '9') ended = 1;
            else if (ty == '1' || ty == '2') { say("update file line %d: record type S%c not used by this module: REFUSED", line, ty); return -1; }
            else if (ty == '3') {
                if (n < 6) { say("update file line %d: too short: REFUSED", line); return -1; }
                uint32_t a = be4(b + 1) & 0x00ffffffu, dl = (uint32_t)n - 6;      /* the unit keeps the low 24 bits of the address */
                if (dl) {
                    if (a < PROG_LO || a + dl > PROG_MAX) { say("update file line %d: address 0x%06x..0x%06x is outside the program area 0x%06x..0x%06x: REFUSED", line, (unsigned)a, (unsigned)(a + dl), PROG_LO, PROG_MAX); return -1; }
                    memcpy(fw + a, b + 5, dl);
                    if (a < fw_lo) fw_lo = a;
                    if (a + dl > fw_hi) fw_hi = a + dl;
                    nrec++;
                }
            }
        }
        p = e; while (p < len && (t[p] == '\n' || t[p] == '\r')) p++;
    }
    free(t);
    if (!ended || !nrec) { say("update file: no data or no end record: REFUSED"); return -1; }
    if (fw_lo != PROG_LO) { say("update file: data starts at 0x%06x, not at 0x%06x: REFUSED", (unsigned)fw_lo, PROG_LO); return -1; }
    fw_start = be4(fw + PROG_LO) & 0xffffffu; fw_end = be4(fw + PROG_LO + 4) & 0xffffffu; fw_type = (unsigned)(fw[PROG_LO + 0x18] << 8 | fw[PROG_LO + 0x19]);
    set_area(fw_type);
    if (memcmp(fw + PROG_LO + 0x10, "UGZZF   ", 8) || fw_start != PROG_LO || fw_end <= PROG_LO + 0x20 || fw_end > PROG_HI || (fw_end & 3)) { say("update file: application header not valid (name or range words): REFUSED"); return -1; }
    if (fw_hi > fw_end) say("update file: note: %u bytes of data after the program end 0x%06x are not written", (unsigned)(fw_hi - fw_end), (unsigned)fw_end);
    fw_sum = sum32(fw + fw_start, fw_end - fw_start);
    say("update file: %u records, program 0x%06x..0x%06x (%u bytes), type %04X version %02X%02X, checksum %08x", (unsigned)nrec, (unsigned)fw_start, (unsigned)fw_end,
        (unsigned)(fw_end - fw_start), fw_type, fw[PROG_LO + 0x1a], fw[PROG_LO + 0x1b], (unsigned)fw_sum);
    return 0;
}

/* state file next to the .mot: says "a write of this file was started and not finished" */
static void state_name(const char *mot, char *out, size_t n) { snprintf(out, n, "%s.inprogress", mot); }
static int state_read(const char *mot, uint32_t *target) {
    char nm[300], b[64]; state_name(mot, nm, sizeof nm);
    int f = open(nm, O_RDONLY); if (f < 0) return -1;
    ssize_t k = read(f, b, sizeof b - 1); close(f); if (k < 8) return -1;
    b[k] = 0; *target = (uint32_t)strtoul(b, 0, 16); return 0;
}
static int state_write(const char *mot, uint32_t target) {
    char nm[300], b[64]; state_name(mot, nm, sizeof nm);
    int n = snprintf(b, sizeof b, "%08x btmodtool write started, not finished\n", (unsigned)target);
    int f = open(nm, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (f < 0) return -1;
    int ok = write(f, b, (size_t)n) == n; close(f); return ok ? 0 : -1;
}
static void state_clear(const char *mot) { char nm[300]; state_name(mot, nm, sizeof nm); unlink(nm); }

static int do_write(const char *mot) {
    struct modinfo m; uint32_t st_target = 0, val = 0; int match = 0, have_state;
    if (probe(&m, 1)) return -1;
    if (m.flash_size != CHIP_SIZE) { say("flash size 0x%x is not the 8 MB this tool was made for: REFUSED, nothing changed", (unsigned)m.flash_size); return -1; }
    have_state = state_read(mot, &st_target) == 0 && st_target == fw_sum;
    if (m.hdr_ok && m.known_i >= 0) {
        if (m.sum == fw_sum && m.end == fw_end) { say("the module already holds this program (checksum %08x): nothing to do", (unsigned)fw_sum); if (have_state) state_clear(mot); prog_state = 0; return 0; }
        if (m.type != fw_type) { say("the file is for module type %04X, this module is type %04X: REFUSED, nothing changed", fw_type, m.type); return -1; }
        prog_state = 0;
    } else if (have_state) say("current program is not known, but the state file says a write of this file was cut off: going on");
    else if (opt_recover) say("current program is not known; -recover given: going on");
    else { say("the module's current program is NOT in this tool's table (checksum %08x, header %s): REFUSED, nothing changed", (unsigned)m.sum, m.hdr_ok ? "valid" : "not valid"); if (m.hdr_ok) prog_state = 0; return -1; }

    if (state_write(mot, fw_sum)) say("note: the state file next to the update file could not be written (error %d); after a cut-off write you will need -recover", errno);
    uint32_t size = fw_end - fw_start, t0 = now_ms();
    if (fw_start < PROG_LO || fw_start + size > PROG_HI) { say("internal range check failed: REFUSED"); return -1; }
    prog_state = 1;                                           /* from the erase on, the program area is not valid until all checks pass */
    say("erase 0x%06x + 0x%06x (wait up to %d s)", (unsigned)fw_start, (unsigned)size, T_ERASE / 1000);
    int st = cmd2(0x0301, fw_start, size, T_ERASE);
    if (st != 2) { say("erase: status %d (expected 2)", st); return -1; }
    say("erase done in %u s", (unsigned)((now_ms() - t0) / 1000));
    uint32_t nblk = 0, next = fw_start; t0 = now_ms();
#ifdef DESK_EMU
    long cut = getenv("BTMOD_DESK_CUT_AFTER") ? strtol(getenv("BTMOD_DESK_CUT_AFTER"), 0, 0) : -1;
#endif
    for (uint32_t o = fw_start; o < fw_end; ) {
        uint32_t n = fw_end - o > BLK ? BLK : fw_end - o; uint8_t d[BLK + 1]; unsigned s = 0;
        if (stop_req) { say("stopped on request at %06x", (unsigned)o); return -1; }
        memcpy(d, fw + o, n); for (uint32_t i = 0; i < n; i++) s += d[i]; d[n] = (uint8_t)~s;
        st = cmd(0x0302, d, (int)n + 1, T_WRITE);
        o += n; nblk++;
        if (st != (o < fw_end ? 2 : 0)) { say("write block %u (ends at 0x%06x): status %d", (unsigned)nblk, (unsigned)o, st); return -1; }
        if (o >= next) { say("write: %u %%", (unsigned)((o - fw_start) / (size / 100))); next = o + size / 10; }
#ifdef DESK_EMU
        if (cut >= 0 && (long)nblk >= cut) { say("DESK TEST: the tool dies here after %u write blocks, as if the unit lost power", (unsigned)nblk); _exit(9); }
#endif
    }
    say("write: %u blocks accepted in %u s", (unsigned)nblk, (unsigned)((now_ms() - t0) / 1000));
    if (calc_sum(fw_start, size, fw_sum, &val, &match)) return -1;
    if (!match || val != fw_sum) { say("checksum after the write: module %08x, file %08x: NOT equal", (unsigned)val, (unsigned)fw_sum); return -1; }
    say("checksum after the write: module %08x = expected %08x", (unsigned)val, (unsigned)fw_sum);
    uint8_t *rb = malloc(size); if (!rb) { say("no memory for the read-back"); return -1; }
    if (read_range(fw_start, fw_end, rb, "read back")) { free(rb); return -1; }
    if (memcmp(rb, fw + fw_start, size)) { uint32_t i = 0; while (rb[i] == fw[fw_start + i]) i++; say("read back: DIFFERENT from the file, first at 0x%06x", (unsigned)(fw_start + i)); free(rb); return -1; }
    free(rb);
    say("read back: same as the image written");
    prog_state = 0; wrote = 1; state_clear(mot);
    return 0;
}

/* ---- SHA-256 (own code), used to be sure a dump is exactly the program a patch file was made for ---- */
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

/* ---- cover patch file: only the bytes that differ from the stock program, never the program itself ----
 * "UGZCOVP1" | base end(4) sum(4) sha256(32) | target end(4) sum(4) sha256(32) | chunk count(4) |
 * chunks: flash offset(4) length(4) bytes | sha256(32) of everything before. Big-endian.
 * The two sha256 are over the whole program area 0x10000..0x380000 before and after. */
#define AREA (PROG_HI - PROG_LO)
static uint8_t *pt; static uint32_t pt_area, pt_len, pt_bend, pt_bsum, pt_tend, pt_tsum, pt_n; static const uint8_t *pt_bsha, *pt_tsha;
static uint8_t *load_file(const char *path, uint32_t max, uint32_t *len) {
    int f = open(path, O_RDONLY); if (f < 0) return 0;
    uint8_t *b = malloc(max + 1); uint32_t n = 0;
    if (!b) { close(f); return 0; }
    for (;;) { ssize_t k = read(f, b + n, max + 1 - n); if (k < 0) { free(b); close(f); return 0; } if (k == 0) break; n += (uint32_t)k; if (n > max) { free(b); close(f); return 0; } }
    close(f); *len = n; return b;
}
static int load_patch(const char *path) {
    uint8_t dg[32];
    pt = load_file(path, 4u << 20, &pt_len);
    if (!pt) { say("%s cannot be read (or is too large)", path); return -1; }
    if (pt_len < 8 + 40 + 40 + 4 + 32 || memcmp(pt, "UGZCOVP1", 8)) { say("patch file: not a cover patch file: REFUSED"); return -1; }
    sha256(pt, pt_len - 32, dg);
    if (memcmp(dg, pt + pt_len - 32, 32)) { say("patch file: damaged (its own check value is wrong): REFUSED"); return -1; }
    pt_bend = be4(pt + 8); pt_bsum = be4(pt + 12); pt_bsha = pt + 16;
    pt_tend = be4(pt + 48); pt_tsum = be4(pt + 52); pt_tsha = pt + 56; pt_n = be4(pt + 88);
    uint32_t o = 92;
    for (uint32_t i = 0; i < pt_n; i++) {
        if (o + 8 > pt_len - 32) { say("patch file: chunk list broken: REFUSED"); return -1; }
        uint32_t a = be4(pt + o), l = be4(pt + o + 4); o += 8;
        if (a < PROG_LO || a > PROG_MAX || l > PROG_MAX - a || l > pt_len - 32 - o) { say("patch file: chunk %u is outside the program area: REFUSED", (unsigned)i); return -1; }
        o += l;
    }
    if (o != pt_len - 32) { say("patch file: length does not fit: REFUSED"); return -1; }
    say("patch file: %u chunks; for the program with end 0x%06x checksum %08x; result end 0x%06x checksum %08x", (unsigned)pt_n, (unsigned)pt_bend, (unsigned)pt_bsum, (unsigned)pt_tend, (unsigned)pt_tsum);
    PROG_HI = pt_bend > PROG_HI_A1A ? PROG_HI_01A : PROG_HI_A1A;   /* the area the patch file's two sha256 were made over */
    pt_area = PROG_HI;
    known_add(pt_bend, pt_bsum, "the stock program this patch file is for");
    known_add(pt_tend, pt_tsum, "the cover version this patch file makes");
    return 0;
}
/* takes a whole program area (AREA bytes) as the image to write; checks its header; fills the fw_ values */
static int fw_from_area(const uint8_t *area) {
    fw = malloc(PROG_HI); if (!fw) { say("no memory"); return -1; }
    memset(fw, 0xff, PROG_HI); memcpy(fw + PROG_LO, area, AREA);
    fw_lo = PROG_LO; fw_hi = PROG_HI;
    fw_start = be4(fw + PROG_LO) & 0xffffffu; fw_end = be4(fw + PROG_LO + 4) & 0xffffffu; fw_type = (unsigned)(fw[PROG_LO + 0x18] << 8 | fw[PROG_LO + 0x19]);
    if (memcmp(fw + PROG_LO + 0x10, "UGZZF   ", 8) || fw_start != PROG_LO || fw_end <= PROG_LO + 0x20 || fw_end > PROG_HI || (fw_end & 3)) { say("image to write: application header not valid: REFUSED"); return -1; }
    fw_sum = sum32(fw + fw_start, fw_end - fw_start);
    return 0;
}
static int do_write(const char *mot);
static int state_read(const char *mot, uint32_t *target);
/* cover: dump the stock program, keep it in DUMP (the undo file), patch it in memory, write, verify */
static int do_cover(const char *patch, const char *dumpfile) {
    struct modinfo m; uint8_t dg[32]; uint32_t ms = 0, st_target = 0, dl = 0;
    uint8_t *area = 0;
    if (probe(&m, 1)) return -1;
    if (m.flash_size != CHIP_SIZE) { say("flash size 0x%x is not the 8 MB this tool was made for: REFUSED, nothing changed", (unsigned)m.flash_size); return -1; }
    if (m.hdr_ok) prog_state = 0;
    if (m.hdr_ok && m.end == pt_tend && m.sum == pt_tsum) { say("the module already holds the cover version: nothing to do"); return 0; }
    if (PROG_HI != pt_area) { if (m.hdr_ok) { say("the patch file is for another module hardware than this one (type %04X): REFUSED, nothing changed", m.type); return -1; } PROG_HI = pt_area; }
    if (m.hdr_ok && m.end == pt_bend && m.sum == pt_bsum) {
        area = malloc(AREA); if (!area) { say("no memory"); return -1; }
        if (read_range(PROG_LO, PROG_HI, area, "dump")) return -1;
        if (calc_sum(PROG_LO, AREA, 0, &ms, 0)) return -1;
        if (ms != sum32(area, AREA)) { say("dump: the module's checksum over the range differs from the data read: REFUSED, nothing changed"); return -1; }
        sha256(area, AREA, dg);
        if (memcmp(dg, pt_bsha, 32)) { say("dump: this module's program is NOT exactly the one the patch file was made for: REFUSED, nothing changed"); return -1; }
        say("dump: checked, it is exactly the program the patch file was made for");
        if (save_file(dumpfile, area, AREA)) { say("the dump could not be saved, so there would be no undo file: REFUSED, nothing changed"); return -1; }
        say("dump: saved as the undo file (%u bytes)", (unsigned)AREA);
    } else if (state_read(patch, &st_target) == 0 && st_target == pt_tsum && (area = load_file(dumpfile, AREA, &dl)) != 0 && dl == AREA && (sha256(area, AREA, dg), !memcmp(dg, pt_bsha, 32))) {
        say("the module's program is not valid or not known, but a write of this patch was cut off and the saved dump is right: going on from the saved dump");
    } else { say("the module's current program is not the one the patch file was made for (checksum %08x, header %s): REFUSED, nothing changed", (unsigned)m.sum, m.hdr_ok ? "valid" : "not valid"); return -1; }
    uint32_t o = 92;
    for (uint32_t i = 0; i < pt_n; i++) { uint32_t a = be4(pt + o), l = be4(pt + o + 4); if (a > PROG_HI || l > PROG_HI - a) { say("patch: chunk outside the program area: REFUSED, nothing changed"); return -1; } memcpy(area + (a - PROG_LO), pt + o + 8, l); o += 8 + l; }
    sha256(area, AREA, dg);
    if (memcmp(dg, pt_tsha, 32)) { say("patch: the result is not the expected cover version: REFUSED, nothing changed"); return -1; }
    if (fw_from_area(area)) return -1;
    if (fw_end != pt_tend || fw_sum != pt_tsum) { say("patch: result header does not fit the patch file: REFUSED, nothing changed"); return -1; }
    say("patch: applied in memory, result checked (end 0x%06x checksum %08x)", (unsigned)fw_end, (unsigned)fw_sum);
    return do_write(patch);
}
/* restore: write the saved dump (the undo file) back */
static int do_restore(const char *dumpfile) {
    uint8_t dg[32]; uint32_t dl = 0; uint8_t *area = load_file(dumpfile, AREA, &dl);
    if (!area || dl != AREA) { say("%s: no saved dump of the right size: REFUSED, nothing changed", dumpfile); return -1; }
    sha256(area, AREA, dg);
    if (memcmp(dg, pt_bsha, 32)) { say("the saved dump is not the stock program the patch file was made for: REFUSED, nothing changed"); return -1; }
    if (fw_from_area(area)) return -1;
    if (fw_end != pt_bend || fw_sum != pt_bsum) { say("the saved dump's header does not fit: REFUSED, nothing changed"); return -1; }
    say("undo file: checked, it is the stock program (end 0x%06x checksum %08x)", (unsigned)fw_end, (unsigned)fw_sum);
    return do_write(dumpfile);
}

static void usage(void) {
    say("usage: btmodtool [-p PORT] [-slow] [-hold] [-recover] info | dump FILE | backup FILE | write FILE.mot | cover PATCH DUMPFILE [PATCH2 DUMPFILE2] | restore PATCH DUMPFILE [PATCH2 DUMPFILE2]");
    say("       with two patch files the tool looks at the module once and takes the file made for its hardware");
}

int main(int argc, char **argv) {
    int i = 1, rc = 1; const char *mode = 0, *file = 0, *file2 = 0, *file3 = 0, *file4 = 0;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-p") && i + 1 < argc) port = argv[++i];
        else if (!strcmp(argv[i], "-slow")) opt_slow = 1;
        else if (!strcmp(argv[i], "-hold")) opt_hold = 1;
        else if (!strcmp(argv[i], "-recover")) opt_recover = 1;
        else { usage(); return 2; }
    }
    if (i < argc) mode = argv[i++];
    if (i < argc) file = argv[i++];
    if (i < argc) file2 = argv[i++];
    if (i < argc) file3 = argv[i++];
    if (i < argc) file4 = argv[i++];
    if (!mode || i < argc) { usage(); return 2; }
    int m_info = !strcmp(mode, "info"), m_dump = !strcmp(mode, "dump"), m_backup = !strcmp(mode, "backup"), m_write = !strcmp(mode, "write"), m_cover = !strcmp(mode, "cover"), m_restore = !strcmp(mode, "restore");
#ifdef DESK_EMU
    int m_restart = !strcmp(mode, "desk-unit-restart"), m_save = !strcmp(mode, "desk-save"), m_state = !strcmp(mode, "desk-state");
    if (m_restart || m_save || m_state) {
        if (link_open()) return 1;
        if (m_restart) { line_set(1, 0); line_set(2, 1); msleep(T_RESET_PULSE); line_set(1, 1); msleep(T_APP_DELAY); say("DESK: lines set as a unit start does: application mode, reset pulse"); }
        if (m_restart || m_state) { emu_send("Q", 1); for (int k = 0; k < 20 && emu_state < 0; k++) link_wait(100); say("DESK: emulator machine state %d (0 reset held, 1 first stage, 2 updater, 3 application entry reached, 4 stopped on a fault)", emu_state); }
        if (m_save) emu_send("X", 1);
        return 0;
    }
#endif
    if (!(m_info || m_dump || m_backup || m_write || m_cover || m_restore) || ((m_dump || m_backup || m_write) && (!file || file2)) || (m_info && file) || ((m_cover || m_restore) && !file2) || (file3 && (!file4 || !(m_cover || m_restore)))) { usage(); return 2; }
    say("btmodtool: %s", mode);
    if (m_write && load_mot(file)) { say("STATE: nothing was touched (the module was not spoken to)"); return 1; }   /* the file is checked completely before the module is touched */
    /* two patch files: both are checked completely before the module is touched */
    if ((m_cover || m_restore) && file3 && load_patch(file3)) { say("STATE: nothing was touched (the module was not spoken to)"); return 1; }
    if ((m_cover || m_restore) && load_patch(file)) { say("STATE: nothing was touched (the module was not spoken to)"); return 1; }
    signal(SIGTERM, on_sig); signal(SIGINT, on_sig);
    if (link_open() || lines_open()) { say("STATE: nothing was touched (the module was not spoken to)"); return 1; }
    if (opt_hold) { hold_programs(1); held = 1; }
    if (start_update() == 0) {
        struct modinfo m;
        if ((m_cover || m_restore) && file3) {
            /* one look at the module, then the patch file made for its hardware. Header not valid (a write was cut
             * off): the file whose saved write state fits. Nothing is written by this choice. */
            uint32_t a1 = pt_area, t = 0; int take2 = 0;
            if (probe(&m, 0) == 0) {
                if (m.hdr_ok) { set_area(m.type); take2 = PROG_HI != a1; PROG_HI = a1; }
                else take2 = !(state_read(file, &t) == 0 && t == pt_tsum);
                if (take2) { if (load_patch(file3)) { take2 = -1; } else { file = file3; file2 = file4; } }
                if (take2 >= 0) say("module hardware type %04X: using patch file %d", m.type, take2 ? 2 : 1);
            } else take2 = -1;
            if (take2 < 0) { say("the module could not be looked at: nothing changed"); m_cover = m_restore = 0; rc = 1; goto out; }
        }
        if (m_info) rc = probe(&m, 1) ? 1 : 0;
        else if (m_dump) rc = (probe(&m, 1) || do_read_to_file(PROG_LO, PROG_HI, file, "dump")) ? 1 : 0;
        else if (m_backup) { say("PRIVATE full backup: the file holds this module's own address, keys and paired names. Keep it on your own card."); rc = (probe(&m, 1) || do_read_to_file(0, CHIP_SIZE, file, "backup")) ? 1 : 0; }
        else if (m_cover) rc = do_cover(file, file2) ? 1 : 0;
        else if (m_restore) rc = do_restore(file2) ? 1 : 0;
        else rc = do_write(file) ? 1 : 0;
out:
        if ((m_info || m_dump || m_backup) && m.hdr_ok) prog_state = 0;
    }
    if (n_skipped) say("note: %u unexpected bytes were skipped on the serial link", (unsigned)n_skipped);
    leave_update();
    if (held) hold_programs(0);
    if (!lines_ok) say("STATE: NOT KNOWN. A line command could not be sent. Switch the unit off and on: its own start puts the module in application mode.");
    else if (prog_state == 1) say("STATE: start mode line = application, module HELD IN RESET. The program area is NOT valid (write not finished). Run the same write command again. Until then Bluetooth will not start.");
    else say("STATE: start mode line = application, reset released, module started again. Program area %s. The unit's Bluetooth programs lost their link to the module: switch the unit off and on.", wrote ? "written and checked" : "not changed by this run");
    say("btmodtool: %s %s", mode, rc == 0 ? "OK" : "FAILED");
    return rc;
}
