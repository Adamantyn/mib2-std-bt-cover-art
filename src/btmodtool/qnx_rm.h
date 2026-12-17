/*
 * qnx_rm.h - the QNX 6.5 libc / resource-manager definitions ugzwifi needs. No QNX SDK on the desk, so they are
 * written out here and marked:
 *   [V] checked in a unit binary (constant / offset used by devnp-ugzzf-imx6.so, see ../HIF.md and ../INTEGRATION.md)
 *   [Q] QNX 6.5 public header layout (sys/resmgr.h, sys/iofunc.h, sys/neutrino.h), not checked in a unit binary
 *   [G] guess
 * Every import is checked against the unit's real libc.so.3 by build.sh.
 */
#ifndef QNX_RM_H
#define QNX_RM_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

typedef long ssize_t;
typedef int pid_t;
typedef uint32_t mode_t;

/* ---- errno [Q] ---- */
#define EOK      0
#define ENOENT   2
#define EINTR    4
#define EIO      5
#define ENXIO    6
#define EBADF    9
#define EAGAIN   11
#define ENOMEM   12
#define EBUSY    16
#define EINVAL   22
#define ENOSYS   89
#define ETIMEDOUT 260
int *__get_errno_ptr(void);
#define errno (*__get_errno_ptr())

/* ---- libc ---- */
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_APPEND 0x0008     /* [Q] */
#define O_CREAT  0x0100     /* [Q] */
#define O_TRUNC  0x0200     /* [Q] */
#define S_IFCHR  0x2000     /* [V] driver attr mode 0x21b6 = S_IFCHR | 0666 */
#define SIGTERM  15
#define SIGKILL  9
#define SIGPIPE  13
#define SIG_IGN  ((void (*)(int))1)   /* [Q] */
int   open(const char *, int, ...);
int   close(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int   pipe(int[2]);
int   unlink(const char *);
int   access(const char *, int);
int   getpid(void);
int   kill(pid_t, int);
pid_t waitpid(pid_t, int *, int);
#define WNOHANG 0x0040     /* [Q] */
unsigned sleep(unsigned);
int   usleep(unsigned long);
long  time(long *);
int   system(const char *);
void (*signal(int, void (*)(int)))(int);
void  exit(int);
void *malloc(size_t);
void *calloc(size_t, size_t);
void  free(void *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
int   memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
char *strncpy(char *, const char *, size_t);
size_t strlcpy(char *, const char *, size_t);
int   strcmp(const char *, const char *);
int   strncmp(const char *, const char *, size_t);
char *strstr(const char *, const char *);
char *strchr(const char *, int);
unsigned long strtoul(const char *, char **, int);
int   snprintf(char *, size_t, const char *, ...);
int   vsnprintf(char *, size_t, const char *, va_list);
int   sscanf(const char *, const char *, ...);
typedef struct _FILE FILE;
FILE *fopen(const char *, const char *);
int   fclose(FILE *);
char *fgets(char *, int, FILE *);
int   getopt(int, char * const[], const char *);
extern char *optarg;
extern int optind;

/* ---- sockets (libsocket.so.3) [V: same values as patch/carplay_wireless/bt_transport, emulator-tested] ---- */
#define AF_INET      2
#define SOCK_STREAM  1
#define SOL_SOCKET   0xffff
#define SO_REUSEADDR 0x0004     /* [Q] BSD */
#define MSG_DONTWAIT 0x0080     /* [Q] BSD / io-pkt */
#define SHUT_RDWR    2
#define EAGAIN_SOCK  35         /* [Q] io-pkt EWOULDBLOCK */
int socket(int, int, int);
int bind(int, const void *, unsigned);
int listen(int, int);
int accept(int, void *, unsigned *);
int connect(int, const void *, unsigned);
int setsockopt(int, int, int, const void *, unsigned);
int shutdown(int, int);
ssize_t send(int, const void *, size_t, int);
ssize_t sendto(int, const void *, size_t, int, const void *, unsigned);
ssize_t recv(int, void *, size_t, int);
ssize_t recvfrom(int, void *, size_t, int, void *, unsigned *);
#define SOCK_DGRAM 2
#define IPPROTO_IP 0
#define IP_MULTICAST_IF 9      /* [Q] NetBSD */
#define IP_MULTICAST_LOOP 11   /* [Q] NetBSD */
#define IP_ADD_MEMBERSHIP 12   /* [Q] NetBSD */
#define SO_REUSEPORT 0x0200    /* [Q] BSD */
#define SO_ERROR     0x1007    /* [Q] BSD */
#define FIONBIO      0x8004667e /* [Q] _IOW('f',126,int) */
struct timeval_q { long tv_sec; long tv_usec; };
int ioctl(int, int, ...);
int select(int, void *, void *, void *, struct timeval_q *);
int getsockopt(int, int, int, void *, unsigned *);
void *memmove(void *, const void *, size_t);

/* spawn(): inheritance passed all-zero = inherit everything, no flags [Q] */
struct inheritance { unsigned long flags; uint32_t pad[63]; };
pid_t spawn(const char *, int, const int[], const struct inheritance *, char * const[], char * const[]);

/* ---- threads [Q]: the sync objects are 8 bytes; buffers are larger to be safe ---- */
typedef int pthread_t;
typedef struct { uint32_t w[8]; } pthread_mutex_t;
typedef struct { uint32_t w[8]; } pthread_cond_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_mutex_init(pthread_mutex_t *, const void *);
int pthread_mutex_lock(pthread_mutex_t *);
int pthread_mutex_unlock(pthread_mutex_t *);
int pthread_cond_init(pthread_cond_t *, const void *);
int pthread_cond_signal(pthread_cond_t *);
int pthread_cond_broadcast(pthread_cond_t *);
int pthread_cond_wait(pthread_cond_t *, pthread_mutex_t *);
struct timespec { long tv_sec; long tv_nsec; };
int pthread_cond_timedwait(pthread_cond_t *, pthread_mutex_t *, const struct timespec *);
#define CLOCK_REALTIME 0   /* [Q] */
#define CLOCK_MONOTONIC 2         /* [Q] QNX 6.5 <time.h> */
int clock_gettime(int, struct timespec *);

/* ---- kernel messages [Q] ---- */
typedef struct { void *iov_base; size_t iov_len; } iov_t;
int MsgReply(int rcvid, int status, const void *msg, int size);
int MsgReplyv(int rcvid, int status, const iov_t *iov, int parts);
int MsgError(int rcvid, int err);
int devctl(int fd, int dcmd, void *data, size_t nbytes, int *info);

/* ---- resource manager [Q layout; V where marked] ---- */
struct _msg_info {
	uint32_t nd, srcnd;
	pid_t    pid;
	int32_t  tid, chid, scoid, coid, msglen, srcmsglen, dstmsglen;
	int16_t  priority, flags;
	uint32_t reserved;
};
typedef struct _resmgr_context {
	int rcvid;
	struct _msg_info info;
	void *msg;
	void *dpp;
	int id;
	unsigned tid, msg_max_size;
	int status, offset, size;
	iov_t iov[1];
} resmgr_context_t;

/* devctl message: header 16 bytes, data from offset 16 [V driver reads dcmd +4, nbytes +8, data +16] */
struct _io_devctl { uint16_t type, combine_len; int32_t dcmd, nbytes, zero; };
struct _io_devctl_reply { uint32_t zero; int32_t ret_val, nbytes, zero2; };
typedef union { struct _io_devctl i; struct _io_devctl_reply o; } io_devctl_t;

typedef struct { uint8_t b[256]; } iofunc_attr_t;     /* filled by iofunc_attr_init; contents not used */
typedef void io_open_t;
typedef void io_pulse_t;

typedef struct {
	unsigned nfuncs;
	int (*open)(resmgr_context_t *, io_open_t *, void *, void *);
	void *unlink, *rename, *mknod, *readlink, *link, *unblock, *mount;
} resmgr_connect_funcs_t;                              /* 8 functions [Q] */
#define RM_CONNECT_NFUNCS 8

typedef struct {
	unsigned nfuncs;
	void *read, *write, *close_ocb, *stat, *notify;
	int (*devctl)(resmgr_context_t *, io_devctl_t *, void *);        /* +0x18 [V driver] */
	int (*unblock)(resmgr_context_t *, io_pulse_t *, void *);        /* +0x1c [V driver] */
	void *pathconf, *lseek, *chmod, *chown, *utime, *openfd, *fdinfo, *lock, *space, *shutdown, *mmap, *msg,
	     *reserved, *dup, *close_dup, *lock_ocb, *unlock_ocb, *sync, *power;
} resmgr_io_funcs_t;                                   /* 26 functions [Q] */
#define RM_IO_NFUNCS 26

typedef struct {
	unsigned flags, nparts_max, msg_max_size;
	int (*other_func)(resmgr_context_t *, void *);
	unsigned reserved[4];
} resmgr_attr_t;

#define RESMGR_FLAG_BEFORE 0x0001    /* [Q] _RESMGR_FLAG_BEFORE */
#define RESMGR_NOREPLY  ((int)0x80000000)   /* [V] driver devctl returns 0x80000000 for a parked client */
#define RESMGR_DEFAULT  (-1)                /* [V] driver devctl returns -1 (mvn #0) for "default" */

typedef struct _dispatch dispatch_t;
typedef struct _dispatch_context dispatch_context_t;  /* starts with a resmgr_context_t [Q] */
dispatch_t *dispatch_create(void);
int  resmgr_attach(dispatch_t *, resmgr_attr_t *, const char *, int file_type, unsigned flags,
                   const resmgr_connect_funcs_t *, const resmgr_io_funcs_t *, void *handle);
dispatch_context_t *dispatch_context_alloc(dispatch_t *);
dispatch_context_t *dispatch_block(dispatch_context_t *);
int  dispatch_handler(dispatch_context_t *);
void iofunc_func_init(unsigned, resmgr_connect_funcs_t *, unsigned, resmgr_io_funcs_t *);
void iofunc_attr_init(iofunc_attr_t *, mode_t, iofunc_attr_t *, void *);
int  iofunc_open_default(resmgr_context_t *, io_open_t *, iofunc_attr_t *, void *);
int  resmgr_msgread(resmgr_context_t *, void *, int, int);

/* ---- /dev/ugzzf commands [V driver ugzzf_io_devctl 0xa40c, wirelessadapter QnxSdio] ---- */
#define DCMD_UGZZF_WR        0x80010501
#define DCMD_UGZZF_RD        0x40010502
#define DCMD_UGZZF_FLUSH     0x80000503
#define DCMD_UGZZF_VERBOSE   0x80000504
#define DCMD_UGZZF_DRVSTATE  0x80000505
#define HIF_MAX              0x40f      /* [V] wirelessadapter MAX_HIF_MSGLEN */
#endif
