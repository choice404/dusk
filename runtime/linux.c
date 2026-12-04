#define _GNU_SOURCE
/* linux.c: the system calls std.linux and std.term reach, each behind a
   cool_linux_ or cool_term_ name. std.linux holds the calls a PID 1 or a sandbox
   makes, mounts, the root, the hostname, namespaces, reboot, ioctl, the child
   subreaper, and timer descriptors; std.term holds the terminal's modes, its size,
   and the controlling terminal.

   Text crosses as a pointer and a byte count and is copied into a terminated
   buffer here, ctext.h's, so a text holding a NUL is refused with -2 and never
   reaches the kernel shorter than the program holds it. An entry answers 0 or a
   value on success, -1 with errno set, or one of the refusal codes below.

   A timer descriptor and a saved terminal state are opaque handles into tables of
   this file, handle_table.h's, each with one release entry, so a copy of a handle
   shares its entry and a second release does nothing.

   A terminal term_raw switched is put back when the process ends on a fault or
   through exit: the first term_raw registers one fault action and one exit handler,
   and both walk a fixed table of saved states with tcsetattr, which is async signal
   safe, and take no lock. A signal death leaves the terminal as it was.

   Linux only: off Linux every cool_linux_ entry but sync, getuid, and geteuid,
   which are POSIX, answers ENOSYS, written and untested. The cool_term_ entries are POSIX termios and ioctl, written for the
   BSDs and macOS as well and tested on Linux alone. A library build, COOL_LIB_BUILD,
   refuses every call that changes its host's terminal or session. */

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/utsname.h>

#if defined(__linux__)
#include <sched.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <linux/reboot.h>
#define COOL_LX_LINUX 1
#endif

#include "cool_fault.h"
#include "ctext.h"
#include "handle_table.h"

/* The refusal codes std.linux and std.term turn into sentences. */
#define COOL_LX_ERRNO (-1)    /* the call failed; errno says why */
#define COOL_LX_NUL (-2)      /* a text holds a NUL byte */
#define COOL_LX_THREADED (-3) /* a namespace change a threaded process cannot make */
#define COOL_LX_CLOSED (-4)   /* a handle that is released or was never opened */
#define COOL_LX_RANGE (-5)    /* timer times that are negative or both zero */
#define COOL_LX_LIBRARY (-6)  /* a library does not change its host's terminal or session */
#define COOL_LX_FULL (-7)     /* every slot for a raw terminal's restore is taken */
#define COOL_LX_UNMAPPED (-8) /* userns_map_self with no fresh user namespace */
#define COOL_LX_NOACTION (-9) /* no fault action slot was left for the restore */

/* Whether a descriptor number fits a C int, the only kind a system call takes; one
   past it would reach the kernel cut to its low word, another descriptor. */
static int cool_lx_fd_ok(int64_t fd) {
    return fd >= 0 && fd <= INT_MAX;
}

#ifdef COOL_LX_LINUX
/* The stack buffer a text argument is copied into when it fits. */
#define COOL_LX_STACK 256

/* One text argument made into a C string for one call. */
typedef struct {
    char stack[COOL_LX_STACK];
    char *s;
} cool_lx_text;

/* Copies the n bytes at p into t. An empty text is a null pointer when empty_null
   is set, the way mount reads an absent source, type, or option string. 0, or -1
   when the text holds a NUL. */
static int cool_lx_text_open(cool_lx_text *t, const char *p, int64_t n, int empty_null) {
    if (empty_null && n <= 0) {
        t->s = NULL;
        return 0;
    }
    t->s = cool_ct_text(t->stack, sizeof t->stack, p, n);
    return t->s ? 0 : -1;
}

/* Releases a text cool_lx_text_open made, keeping errno, so a failure read before
   the release still answers after it. */
static void cool_lx_text_close(cool_lx_text *t) {
    int saved = errno;
    cool_ct_done(t->s, t->stack);
    errno = saved;
}

/* Moves a descriptor that landed on 0, 1, or 2 to the first number above them,
   close on exec, since a program started with a standard stream closed gets that
   number back and would read or write the descriptor as the stream. -1 with errno
   when the move fails, the original closed either way. */
static int cool_lx_lift(int fd) {
    if (fd > 2) {
        return fd;
    }
    int moved = fcntl(fd, F_DUPFD_CLOEXEC, 3);
    int saved = errno;
    close(fd);
    errno = saved;
    return moved;
}

/* The number of threads in this process, read from /proc/self/status, or 0 when it
   cannot be read. A namespace change that needs a single threaded caller answers
   EINVAL without saying why, and this tells the two apart. */
static int64_t cool_lx_threads(void) {
    int fd = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return 0;
    }
    char buf[8192];
    size_t n = 0;
    for (;;) {
        ssize_t r = read(fd, buf + n, sizeof buf - 1 - n);
        if (r < 0 && errno == EINTR) {
            continue;
        }
        if (r <= 0) {
            break;
        }
        n += (size_t)r;
        if (n >= sizeof buf - 1) {
            break;
        }
    }
    close(fd);
    buf[n] = 0;
    const char *p = strstr(buf, "\nThreads:");
    if (!p) {
        return 0;
    }
    p += 9;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    int64_t v = 0;
    while (*p >= '0' && *p <= '9' && v < INT32_MAX) {
        v = v * 10 + (*p - '0');
        p++;
    }
    return v;
}

/* The namespaces a threaded process cannot enter: a user namespace, which unshare
   and setns move the whole thread group into, and through setns a mount namespace,
   whose filesystem state the threads share. A threaded unshare of the others moves
   the calling thread alone. */
#define COOL_LX_SOLO_UNSHARE ((int64_t)CLONE_NEWUSER)
#define COOL_LX_SOLO_SETNS ((int64_t)(CLONE_NEWUSER | CLONE_NEWNS))
#endif

/** Mounts source on target, mount(2). An empty source, fstype, or data reaches the
 *  kernel as a null pointer, the way a bind, a move, a remount, or a propagation
 *  change names none. flags are the MS_ bits. 0, -1 with errno, or -2 when a text
 *  holds a NUL. */
int64_t cool_linux_mount_n(const char *src, int64_t src_n, const char *dst, int64_t dst_n, const char *fstype, int64_t fstype_n, int64_t flags, const char *data, int64_t data_n) {
#ifdef COOL_LX_LINUX
    if (flags < 0) {
        errno = EINVAL;
        return COOL_LX_ERRNO;
    }
#if ULONG_MAX < UINT64_MAX
    if ((uint64_t)flags > ULONG_MAX) {
        errno = EINVAL;
        return COOL_LX_ERRNO;
    }
#endif
    cool_lx_text a, b, c, d;
    if (cool_lx_text_open(&a, src, src_n, 1) != 0) {
        return COOL_LX_NUL;
    }
    if (cool_lx_text_open(&b, dst, dst_n, 0) != 0) {
        cool_lx_text_close(&a);
        return COOL_LX_NUL;
    }
    if (cool_lx_text_open(&c, fstype, fstype_n, 1) != 0) {
        cool_lx_text_close(&a);
        cool_lx_text_close(&b);
        return COOL_LX_NUL;
    }
    if (cool_lx_text_open(&d, data, data_n, 1) != 0) {
        cool_lx_text_close(&a);
        cool_lx_text_close(&b);
        cool_lx_text_close(&c);
        return COOL_LX_NUL;
    }
    int rc = mount(a.s, b.s, c.s, (unsigned long)flags, d.s);
    cool_lx_text_close(&a);
    cool_lx_text_close(&b);
    cool_lx_text_close(&c);
    cool_lx_text_close(&d);
    return rc == 0 ? 0 : COOL_LX_ERRNO;
#else
    (void)src;
    (void)src_n;
    (void)dst;
    (void)dst_n;
    (void)fstype;
    (void)fstype_n;
    (void)flags;
    (void)data;
    (void)data_n;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Unmounts target, umount2(2), with the MNT_ and UMOUNT_ bits in flags. 0, -1 with
 *  errno, or -2 when target holds a NUL. */
int64_t cool_linux_umount_n(const char *dst, int64_t dst_n, int64_t flags) {
#ifdef COOL_LX_LINUX
    if (flags < 0 || flags > INT_MAX) {
        errno = EINVAL;
        return COOL_LX_ERRNO;
    }
    cool_lx_text t;
    if (cool_lx_text_open(&t, dst, dst_n, 0) != 0) {
        return COOL_LX_NUL;
    }
    int rc = umount2(t.s, (int)flags);
    cool_lx_text_close(&t);
    return rc == 0 ? 0 : COOL_LX_ERRNO;
#else
    (void)dst;
    (void)dst_n;
    (void)flags;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Commits every filesystem's buffered writes to disk, sync(2). POSIX, so it runs
 *  on every native target. */
void cool_linux_sync(void) {
    sync();
}

/** Reboots, halts, or powers off, reboot(2), with no sync of its own. which is the
 *  RebootCmd variant: 0 Restart, 1 Halt, 2 PowerOff, 3 CadOn, 4 CadOff, 5 Kexec, and
 *  6 RestartWith, whose command arg is handed to the kernel. In a PID namespace
 *  other than the first, the kernel ends that namespace's init instead. Returns only
 *  on a failure or for CadOn and CadOff: 0, -1 with errno, or -2 when arg holds a
 *  NUL. */
int64_t cool_linux_reboot(int64_t which, const char *arg, int64_t arg_n) {
#ifdef COOL_LX_LINUX
    static const unsigned int cmds[7] = {
        LINUX_REBOOT_CMD_RESTART, LINUX_REBOOT_CMD_HALT, LINUX_REBOOT_CMD_POWER_OFF,
        LINUX_REBOOT_CMD_CAD_ON, LINUX_REBOOT_CMD_CAD_OFF, LINUX_REBOOT_CMD_KEXEC,
        LINUX_REBOOT_CMD_RESTART2,
    };
    if (which < 0 || which > 6) {
        errno = EINVAL;
        return COOL_LX_ERRNO;
    }
    cool_lx_text t;
    t.s = NULL;
    if (which == 6 && cool_lx_text_open(&t, arg, arg_n, 0) != 0) {
        return COOL_LX_NUL;
    }
    long rc = syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, cmds[which], t.s);
    if (which == 6) {
        cool_lx_text_close(&t);
    }
    return rc == 0 ? 0 : COOL_LX_ERRNO;
#else
    (void)which;
    (void)arg;
    (void)arg_n;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Makes dir the root of this process, chroot(2). 0, -1 with errno, or -2 when dir
 *  holds a NUL. */
int64_t cool_linux_chroot_n(const char *dir, int64_t dir_n) {
#ifdef COOL_LX_LINUX
    cool_lx_text t;
    if (cool_lx_text_open(&t, dir, dir_n, 0) != 0) {
        return COOL_LX_NUL;
    }
    int rc = chroot(t.s);
    cool_lx_text_close(&t);
    return rc == 0 ? 0 : COOL_LX_ERRNO;
#else
    (void)dir;
    (void)dir_n;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Moves the root mount to put_old and makes new_root the root mount,
 *  pivot_root(2). 0, -1 with errno, or -2 when either path holds a NUL. */
int64_t cool_linux_pivot_root_n(const char *new_root, int64_t new_n, const char *put_old, int64_t old_n) {
#ifdef COOL_LX_LINUX
    cool_lx_text a, b;
    if (cool_lx_text_open(&a, new_root, new_n, 0) != 0) {
        return COOL_LX_NUL;
    }
    if (cool_lx_text_open(&b, put_old, old_n, 0) != 0) {
        cool_lx_text_close(&a);
        return COOL_LX_NUL;
    }
    long rc = syscall(SYS_pivot_root, a.s, b.s);
    cool_lx_text_close(&a);
    cool_lx_text_close(&b);
    return rc == 0 ? 0 : COOL_LX_ERRNO;
#else
    (void)new_root;
    (void)new_n;
    (void)put_old;
    (void)old_n;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Starts a new session led by this process, setsid(2): its id, which is this
 *  process's pid, -1 with errno, or -6 in a library build. */
int64_t cool_linux_setsid(void) {
#if defined(COOL_LIB_BUILD)
    return COOL_LX_LIBRARY;
#elif defined(COOL_LX_LINUX)
    pid_t sid = setsid();
    return sid < 0 ? COOL_LX_ERRNO : (int64_t)sid;
#else
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Sets the hostname of this UTS namespace, sethostname(2). 0, -1 with errno, or -2
 *  when name holds a NUL, which the kernel would keep as the name's end. */
int64_t cool_linux_sethostname_n(const char *name, int64_t name_n) {
#ifdef COOL_LX_LINUX
    cool_lx_text t;
    if (cool_lx_text_open(&t, name, name_n, 0) != 0) {
        return COOL_LX_NUL;
    }
    int rc = sethostname(t.s, strlen(t.s));
    cool_lx_text_close(&t);
    return rc == 0 ? 0 : COOL_LX_ERRNO;
#else
    (void)name;
    (void)name_n;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Writes this UTS namespace's hostname, NUL terminated, into the cap bytes at buf:
 *  its length, or -1 with errno, ERANGE when it does not fit. */
int64_t cool_linux_hostname(char *buf, int64_t cap) {
#ifdef COOL_LX_LINUX
    struct utsname u;
    if (uname(&u) != 0) {
        return COOL_LX_ERRNO;
    }
    size_t n = strnlen(u.nodename, sizeof u.nodename);
    if (!buf || cap < 1 || (uint64_t)n >= (uint64_t)cap) {
        errno = ERANGE;
        return COOL_LX_ERRNO;
    }
    memcpy(buf, u.nodename, n);
    buf[n] = 0;
    return (int64_t)n;
#else
    (void)buf;
    (void)cap;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

#ifdef COOL_LX_LINUX
/* ioctl's request as the C library declares it: unsigned long under glibc, as the
   kernel reads it, and int under musl and the other Linux libraries. An int64 holds
   every request, those above 2^31 included, and the cast keeps its low bits. */
#if defined(__GLIBC__)
#define COOL_LX_REQ(r) ((unsigned long)(uint64_t)(r))
#else
#define COOL_LX_REQ(r) ((int)(uint32_t)(uint64_t)(r))
#endif
#endif

/** ioctl(2) on fd with request and a pointer argument, which the caller lays out
 *  for that request: the call's result, or -1 with errno. */
int64_t cool_linux_ioctl(int64_t fd, int64_t request, void *arg) {
#ifdef COOL_LX_LINUX
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    int rc = ioctl((int)fd, COOL_LX_REQ(request), arg);
    return rc < 0 ? COOL_LX_ERRNO : (int64_t)rc;
#else
    (void)fd;
    (void)request;
    (void)arg;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** ioctl(2) on fd with request and an integer argument passed by value, the form
 *  TIOCSCTTY and TCFLSH take: the call's result, or -1 with errno. */
int64_t cool_linux_ioctl_int(int64_t fd, int64_t request, int64_t arg) {
#ifdef COOL_LX_LINUX
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    int rc = ioctl((int)fd, COOL_LX_REQ(request), (long)arg);
    return rc < 0 ? COOL_LX_ERRNO : (int64_t)rc;
#else
    (void)fd;
    (void)request;
    (void)arg;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

#ifdef COOL_LX_LINUX
/* The ids this process had just before its last unshare of a user namespace, for
   userns_map_self, since inside the new namespace they read as the overflow id
   until a map is written. fresh is set once that unshare succeeds and cleared once
   the maps are written. */
static pthread_mutex_t cool_lx_ns_mu = PTHREAD_MUTEX_INITIALIZER;
static int cool_lx_ns_fresh = 0;
static uid_t cool_lx_ns_uid = 0;
static gid_t cool_lx_ns_gid = 0;
#endif

/** Moves this process into new namespaces, unshare(2), with the CLONE_ bits in
 *  flags. -3 when the kernel answers EINVAL for a user namespace in a process
 *  running more than one thread, which it refuses; 0, or -1 with errno. */
int64_t cool_linux_unshare(int64_t flags) {
#ifdef COOL_LX_LINUX
    if (flags < 0 || flags > (int64_t)UINT32_MAX) {
        errno = EINVAL;
        return COOL_LX_ERRNO;
    }
    uid_t uid = getuid();
    gid_t gid = getgid();
    int rc = unshare((int)(uint32_t)flags);
    if (rc != 0) {
        int saved = errno;
        if (saved == EINVAL && (flags & COOL_LX_SOLO_UNSHARE) != 0 && cool_lx_threads() > 1) {
            return COOL_LX_THREADED;
        }
        errno = saved;
        return COOL_LX_ERRNO;
    }
    if ((flags & CLONE_NEWUSER) != 0) {
        pthread_mutex_lock(&cool_lx_ns_mu);
        cool_lx_ns_fresh = 1;
        cool_lx_ns_uid = uid;
        cool_lx_ns_gid = gid;
        pthread_mutex_unlock(&cool_lx_ns_mu);
    }
    return 0;
#else
    (void)flags;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Moves this process into the namespace the descriptor fd names, setns(2), with
 *  nstype a CLONE_ bit or 0 for any type. -3 when the kernel answers EINVAL for a
 *  user or mount namespace, or any type, in a threaded process; 0, or -1 with
 *  errno. */
int64_t cool_linux_setns(int64_t fd, int64_t nstype) {
#ifdef COOL_LX_LINUX
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    if (nstype < 0 || nstype > INT_MAX) {
        errno = EINVAL;
        return COOL_LX_ERRNO;
    }
    if (setns((int)fd, (int)nstype) != 0) {
        int saved = errno;
        int solo = nstype == 0 || (nstype & COOL_LX_SOLO_SETNS) != 0;
        if (saved == EINVAL && solo && cool_lx_threads() > 1) {
            return COOL_LX_THREADED;
        }
        errno = saved;
        return COOL_LX_ERRNO;
    }
    return 0;
#else
    (void)fd;
    (void)nstype;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

#ifdef COOL_LX_LINUX
/* Writes the n bytes of text to the file at path in one write, the way the kernel
   takes a namespace map. 0, or -1 with errno. */
static int cool_lx_write_file(const char *path, const char *text, size_t n) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    ssize_t w;
    do {
        w = write(fd, text, n);
    } while (w < 0 && errno == EINTR);
    int saved = errno;
    close(fd);
    if (w < 0 || (size_t)w != n) {
        errno = w < 0 ? saved : EIO;
        return -1;
    }
    return 0;
}
#endif

/** Maps this process's own ids to 0 inside the user namespace its last unshare
 *  made: setgroups denied, then "0 <uid> 1" and "0 <gid> 1", the ids it had before
 *  the unshare. 0, -1 with errno, or -8 when no unshare of a user namespace in this
 *  process is waiting for its map. */
int64_t cool_linux_userns_map_self(void) {
#ifdef COOL_LX_LINUX
    pthread_mutex_lock(&cool_lx_ns_mu);
    int fresh = cool_lx_ns_fresh;
    uid_t uid = cool_lx_ns_uid;
    gid_t gid = cool_lx_ns_gid;
    pthread_mutex_unlock(&cool_lx_ns_mu);
    if (!fresh) {
        return COOL_LX_UNMAPPED;
    }
    // A kernel before 3.19 has no setgroups file and needs no deny
    if (cool_lx_write_file("/proc/self/setgroups", "deny", 4) != 0 && errno != ENOENT) {
        return COOL_LX_ERRNO;
    }
    char line[64];
    int n = snprintf(line, sizeof line, "0 %u 1\n", (unsigned)uid);
    if (n < 0 || cool_lx_write_file("/proc/self/uid_map", line, (size_t)n) != 0) {
        return COOL_LX_ERRNO;
    }
    n = snprintf(line, sizeof line, "0 %u 1\n", (unsigned)gid);
    if (n < 0 || cool_lx_write_file("/proc/self/gid_map", line, (size_t)n) != 0) {
        return COOL_LX_ERRNO;
    }
    pthread_mutex_lock(&cool_lx_ns_mu);
    cool_lx_ns_fresh = 0;
    pthread_mutex_unlock(&cool_lx_ns_mu);
    return 0;
#else
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** Makes this process the reaper of its orphaned descendants (on 1) or stops it
 *  (on 0), prctl(PR_SET_CHILD_SUBREAPER). 0, or -1 with errno. */
int64_t cool_linux_subreaper(int64_t on) {
#ifdef COOL_LX_LINUX
    if (prctl(PR_SET_CHILD_SUBREAPER, on != 0 ? 1UL : 0UL, 0UL, 0UL, 0UL) != 0) {
        return COOL_LX_ERRNO;
    }
    return 0;
#else
    (void)on;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** The real user id of this process, getuid(2). POSIX, so it answers on every
 *  native target. */
int64_t cool_linux_getuid(void) {
    return (int64_t)getuid();
}

/** The effective user id of this process, geteuid(2). POSIX, so it answers on every
 *  native target. */
int64_t cool_linux_geteuid(void) {
    return (int64_t)geteuid();
}

/* The longest time a timer takes, 2^53 milliseconds, about 285 thousand years; a
   longer one waits this long, so the conversion below never overflows. */
#define COOL_LX_MS_MAX ((int64_t)1 << 53)

/* A timer descriptor's entry. */
typedef struct {
    int fd;
} cool_timer_entry;

static cool_htab cool_timer_tab = COOL_HTAB_INIT(cool_timer_entry);

#ifdef COOL_LX_LINUX
/* ms milliseconds as a timespec, at most COOL_LX_MS_MAX. */
static struct timespec cool_lx_ms(int64_t ms) {
    if (ms > COOL_LX_MS_MAX) {
        ms = COOL_LX_MS_MAX;
    }
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000);
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    return ts;
}
#endif

/** Opens a timer descriptor on the monotonic clock, close on exec and nonblocking,
 *  that expires first_ms milliseconds from now and then every every_ms, or once when
 *  every_ms is 0. A first_ms of 0 expires at once: it is set to one nanosecond,
 *  since a zero first expiry would disarm the timer. A handle above 0, -1 with
 *  errno, or -5 for a negative time or both times 0. */
int64_t cool_linux_timer_open(int64_t first_ms, int64_t every_ms) {
#ifdef COOL_LX_LINUX
    if (first_ms < 0 || every_ms < 0 || (first_ms == 0 && every_ms == 0)) {
        return COOL_LX_RANGE;
    }
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    its.it_value = cool_lx_ms(first_ms);
    if (first_ms == 0) {
        its.it_value.tv_nsec = 1;
    }
    its.it_interval = cool_lx_ms(every_ms);
    int fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    if (fd < 0) {
        return COOL_LX_ERRNO;
    }
    fd = cool_lx_lift(fd);
    if (fd < 0) {
        return COOL_LX_ERRNO;
    }
    if (timerfd_settime(fd, 0, &its, NULL) != 0) {
        int saved = errno;
        close(fd);
        errno = saved;
        return COOL_LX_ERRNO;
    }
    cool_timer_entry e;
    memset(&e, 0, sizeof e);
    e.fd = fd;
    cool_ht_lock(&cool_timer_tab);
    int64_t h = cool_ht_add_locked(&cool_timer_tab, &e);
    cool_ht_unlock(&cool_timer_tab);
    if (h == 0) {
        close(fd);
        errno = ENOMEM;
        return COOL_LX_ERRNO;
    }
    return h;
#else
    (void)first_ms;
    (void)every_ms;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** The expirations since the last read without waiting, 0 when none: a count, -1
 *  with errno, or -4 for a handle that is closed or was never opened. The table
 *  lock is held across the read, so a close on another thread cannot hand the
 *  number to a new descriptor under it. */
int64_t cool_linux_timer_read(int64_t h) {
#ifdef COOL_LX_LINUX
    cool_ht_lock(&cool_timer_tab);
    cool_timer_entry *e = cool_ht_get_locked(&cool_timer_tab, h);
    if (!e) {
        cool_ht_unlock(&cool_timer_tab);
        return COOL_LX_CLOSED;
    }
    uint64_t count = 0;
    ssize_t got;
    do {
        got = read(e->fd, &count, sizeof count);
    } while (got < 0 && errno == EINTR);
    int saved = errno;
    cool_ht_unlock(&cool_timer_tab);
    if (got < 0) {
        if (saved == EAGAIN || saved == EWOULDBLOCK) {
            return 0;
        }
        errno = saved;
        return COOL_LX_ERRNO;
    }
    if (got != (ssize_t)sizeof count) {
        errno = EIO;
        return COOL_LX_ERRNO;
    }
    return count > (uint64_t)INT64_MAX ? INT64_MAX : (int64_t)count;
#else
    (void)h;
    errno = ENOSYS;
    return COOL_LX_ERRNO;
#endif
}

/** The descriptor number behind a timer handle, borrowed until the close, or -1 for
 *  a handle that is closed or was never opened. */
int64_t cool_linux_timer_number(int64_t h) {
    cool_ht_lock(&cool_timer_tab);
    cool_timer_entry *e = cool_ht_get_locked(&cool_timer_tab, h);
    int64_t fd = e ? e->fd : -1;
    cool_ht_unlock(&cool_timer_tab);
    return fd;
}

/** Closes a timer descriptor and releases its handle; a handle that is already
 *  closed, or a copy of one, is a no op. */
void cool_linux_timer_close(int64_t h) {
    cool_ht_lock(&cool_timer_tab);
    cool_timer_entry *e = cool_ht_get_locked(&cool_timer_tab, h);
    if (e) {
        close(e->fd);
        cool_ht_drop_locked(&cool_timer_tab, h);
    }
    cool_ht_unlock(&cool_timer_tab);
}

/* ---- std.term ---- */

/* A saved terminal state's entry: the termios copy, and the restore record
   term_raw took for it with that record's sequence, or -1. */
typedef struct {
    struct termios t;
    int rec;
    uint32_t rec_seq;
} cool_term_entry;

static cool_htab cool_term_tab = COOL_HTAB_INIT(cool_term_entry);

/* Adds a saved state to the handle table: its handle, or 0 when the table cannot
   grow. */
static int64_t cool_term_save(const struct termios *t, int rec, uint32_t seq) {
    cool_term_entry e;
    memset(&e, 0, sizeof e);
    e.t = *t;
    e.rec = rec;
    e.rec_seq = seq;
    cool_ht_lock(&cool_term_tab);
    int64_t h = cool_ht_add_locked(&cool_term_tab, &e);
    cool_ht_unlock(&cool_term_tab);
    return h;
}

/* Copies the entry handle h names into *out: 1, or 0 for a handle that is freed or
   was never opened. */
static int cool_term_load(int64_t h, cool_term_entry *out) {
    cool_ht_lock(&cool_term_tab);
    cool_term_entry *e = cool_ht_get_locked(&cool_term_tab, h);
    if (e) {
        *out = *e;
    }
    cool_ht_unlock(&cool_term_tab);
    return e != NULL;
}

#ifndef COOL_LIB_BUILD
/* The states a raw terminal goes back to when the process ends on a fault or
   through exit. A record is written under cool_term_mu while it is inactive, its
   seq zeroed and fenced first, and then published by the release store of active
   beside a seq above every earlier one. The restore walks them with no lock, as a
   seqlock reader: it copies a record whose active it loads set, then reads active and
   seq again after an acquire fence and uses the copy only when neither moved, so a
   record dropped and taken again under it is skipped, never half read. A library
   build changes no terminal, so it keeps none. */
#define COOL_TERM_RECS 32

typedef struct {
    int active;
    int fd;
    uint32_t seq;
    struct termios t;
} cool_term_rec;

static pthread_mutex_t cool_term_mu = PTHREAD_MUTEX_INITIALIZER;
static cool_term_rec cool_term_recs[COOL_TERM_RECS];
static uint32_t cool_term_seq = 0;
static int cool_term_hooked = 0;

/* Puts every raw terminal back, the newest record first, so a terminal made raw
   twice ends in the state it had before the first. The fault action and the exit
   handler, run with no lock: tcsetattr with TCSANOW is async signal safe and never
   waits for output to drain. */
static void cool_term_restore_all(void *arg) {
    (void)arg;
    uint32_t bound = UINT32_MAX;
    for (;;) {
        int best = -1;
        uint32_t best_seq = 0;
        for (int i = 0; i < COOL_TERM_RECS; i++) {
            if (!__atomic_load_n(&cool_term_recs[i].active, __ATOMIC_ACQUIRE)) {
                continue;
            }
            uint32_t s = __atomic_load_n(&cool_term_recs[i].seq, __ATOMIC_RELAXED);
            if (s != 0 && s < bound && s > best_seq) {
                best = i;
                best_seq = s;
            }
        }
        if (best < 0) {
            return;
        }
        cool_term_rec *r = &cool_term_recs[best];
        int active = __atomic_load_n(&r->active, __ATOMIC_ACQUIRE);
        uint32_t seq = __atomic_load_n(&r->seq, __ATOMIC_RELAXED);
        int fd = r->fd;
        struct termios t = r->t;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (active && seq == best_seq && __atomic_load_n(&r->active, __ATOMIC_RELAXED) &&
            __atomic_load_n(&r->seq, __ATOMIC_RELAXED) == best_seq) {
            tcsetattr(fd, TCSANOW, &t);
        }
        bound = best_seq;
    }
}

/* The exit handler's form of the restore. */
static void cool_term_restore_at_exit(void) {
    cool_term_restore_all(NULL);
}

/* Takes a restore record for fd's state t, registering the fault action and the
   exit handler the first time: the record's index, with its sequence in *seq, or a
   refusal code. Called with cool_term_mu held. */
static int cool_term_rec_take_locked(int fd, const struct termios *t, uint32_t *seq) {
    if (!cool_term_hooked) {
        if (cool_fault_action_add(cool_term_restore_all, NULL) < 0) {
            return COOL_LX_NOACTION;
        }
        atexit(cool_term_restore_at_exit);
        cool_term_hooked = 1;
    }
    for (int i = 0; i < COOL_TERM_RECS; i++) {
        if (__atomic_load_n(&cool_term_recs[i].active, __ATOMIC_ACQUIRE)) {
            continue;
        }
        cool_term_seq = cool_term_seq == UINT32_MAX - 1 ? 1 : cool_term_seq + 1;
        __atomic_store_n(&cool_term_recs[i].seq, 0, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);
        cool_term_recs[i].fd = fd;
        cool_term_recs[i].t = *t;
        __atomic_store_n(&cool_term_recs[i].seq, cool_term_seq, __ATOMIC_RELAXED);
        __atomic_store_n(&cool_term_recs[i].active, 1, __ATOMIC_RELEASE);
        *seq = cool_term_seq;
        return i;
    }
    return COOL_LX_FULL;
}

/* Drops record rec when it is still the one taken with seq for fd. */
static void cool_term_rec_drop(int rec, uint32_t seq, int fd) {
    if (rec < 0 || rec >= COOL_TERM_RECS) {
        return;
    }
    pthread_mutex_lock(&cool_term_mu);
    cool_term_rec *r = &cool_term_recs[rec];
    if (__atomic_load_n(&r->active, __ATOMIC_ACQUIRE) && __atomic_load_n(&r->seq, __ATOMIC_RELAXED) == seq && r->fd == fd) {
        __atomic_store_n(&r->active, 0, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&cool_term_mu);
}

/* t in raw mode, cfmakeraw's settings: input bytes as typed with no translation,
   no line editing, no echo, no signal keys, eight bit characters, and a read that
   returns each byte as it arrives. */
static void cool_term_make_raw(struct termios *t) {
    t->c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    t->c_oflag &= ~(tcflag_t)OPOST;
    t->c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    t->c_cflag &= ~(tcflag_t)(CSIZE | PARENB);
    t->c_cflag |= (tcflag_t)CS8;
    t->c_cc[VMIN] = 1;
    t->c_cc[VTIME] = 0;
}
#endif

/** Whether fd is a terminal, isatty(3): 1 or 0. */
int64_t cool_term_is_tty(int64_t fd) {
    if (!cool_lx_fd_ok(fd)) {
        return 0;
    }
    return isatty((int)fd) ? 1 : 0;
}

/** Saves fd's terminal state, tcgetattr(3): a handle, or -1 with errno. */
int64_t cool_term_get(int64_t fd) {
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    struct termios t;
    if (tcgetattr((int)fd, &t) != 0) {
        return COOL_LX_ERRNO;
    }
    int64_t h = cool_term_save(&t, -1, 0);
    if (h == 0) {
        errno = ENOMEM;
        return COOL_LX_ERRNO;
    }
    return h;
}

/** Sets fd's terminal state to the saved state h, tcsetattr(3) with TCSADRAIN, so
 *  output already written drains first and typed ahead input is kept. When h is the
 *  state term_raw saved for fd, the restore that waited for the fault or the exit is
 *  dropped. 0, -1 with errno, -4 for a freed state, or -6 in a library build. */
int64_t cool_term_set(int64_t fd, int64_t h) {
#ifdef COOL_LIB_BUILD
    (void)fd;
    (void)h;
    return COOL_LX_LIBRARY;
#else
    cool_term_entry e;
    if (!cool_term_load(h, &e)) {
        return COOL_LX_CLOSED;
    }
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    if (tcsetattr((int)fd, TCSADRAIN, &e.t) != 0) {
        return COOL_LX_ERRNO;
    }
    cool_term_rec_drop(e.rec, e.rec_seq, (int)fd);
    return 0;
#endif
}

/** Puts fd in raw mode with TCSAFLUSH, which drops input typed ahead, and saves the
 *  state it had: a handle to that state, -1 with errno, -6 in a library build, -7
 *  when every restore slot is taken, or -9 when no fault action slot is left. The
 *  saved state is restored when the process ends on a fault or through exit, until
 *  cool_term_set puts it back. */
int64_t cool_term_raw(int64_t fd) {
#ifdef COOL_LIB_BUILD
    (void)fd;
    return COOL_LX_LIBRARY;
#else
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    struct termios old;
    if (tcgetattr((int)fd, &old) != 0) {
        return COOL_LX_ERRNO;
    }
    uint32_t seq = 0;
    pthread_mutex_lock(&cool_term_mu);
    int rec = cool_term_rec_take_locked((int)fd, &old, &seq);
    pthread_mutex_unlock(&cool_term_mu);
    if (rec < 0) {
        return rec;
    }
    int64_t h = cool_term_save(&old, rec, seq);
    if (h == 0) {
        cool_term_rec_drop(rec, seq, (int)fd);
        errno = ENOMEM;
        return COOL_LX_ERRNO;
    }
    struct termios raw = old;
    cool_term_make_raw(&raw);
    if (tcsetattr((int)fd, TCSAFLUSH, &raw) != 0) {
        int saved = errno;
        cool_term_rec_drop(rec, seq, (int)fd);
        cool_ht_lock(&cool_term_tab);
        cool_ht_drop_locked(&cool_term_tab, h);
        cool_ht_unlock(&cool_term_tab);
        errno = saved;
        return COOL_LX_ERRNO;
    }
    return h;
#endif
}

/** Turns fd's echo on or off, TCSADRAIN, leaving the rest of its state. 0, -1 with
 *  errno, or -6 in a library build. */
int64_t cool_term_echo(int64_t fd, int64_t on) {
#ifdef COOL_LIB_BUILD
    (void)fd;
    (void)on;
    return COOL_LX_LIBRARY;
#else
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    struct termios t;
    if (tcgetattr((int)fd, &t) != 0) {
        return COOL_LX_ERRNO;
    }
    if (on) {
        t.c_lflag |= (tcflag_t)ECHO;
    } else {
        t.c_lflag &= ~(tcflag_t)ECHO;
    }
    return tcsetattr((int)fd, TCSADRAIN, &t) == 0 ? 0 : COOL_LX_ERRNO;
#endif
}

/** Writes fd's window size, rows then columns, into out2, TIOCGWINSZ: 0, or -1 with
 *  errno. */
int64_t cool_term_size(int64_t fd, int64_t *out2) {
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    struct winsize ws;
    memset(&ws, 0, sizeof ws);
    if (ioctl((int)fd, TIOCGWINSZ, &ws) != 0) {
        return COOL_LX_ERRNO;
    }
    out2[0] = ws.ws_row;
    out2[1] = ws.ws_col;
    return 0;
}

/** Makes fd the controlling terminal of this process's session, TIOCSCTTY, which
 *  only a session leader with none may do. 0, -1 with errno, or -6 in a library
 *  build. */
int64_t cool_term_take_control(int64_t fd) {
#ifdef COOL_LIB_BUILD
    (void)fd;
    return COOL_LX_LIBRARY;
#else
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    return ioctl((int)fd, TIOCSCTTY, 0) == 0 ? 0 : COOL_LX_ERRNO;
#endif
}

/** Makes pgid the foreground process group of the terminal fd, tcsetpgrp(3). 0, -1
 *  with errno, or -6 in a library build. */
int64_t cool_term_set_fg(int64_t fd, int64_t pgid) {
#ifdef COOL_LIB_BUILD
    (void)fd;
    (void)pgid;
    return COOL_LX_LIBRARY;
#else
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    if (pgid < 1 || pgid > INT32_MAX) {
        errno = EINVAL;
        return COOL_LX_ERRNO;
    }
    return tcsetpgrp((int)fd, (pid_t)pgid) == 0 ? 0 : COOL_LX_ERRNO;
#endif
}

/** The foreground process group of the terminal fd, tcgetpgrp(3): the group, or -1
 *  with errno. */
int64_t cool_term_fg(int64_t fd) {
    if (!cool_lx_fd_ok(fd)) {
        errno = EBADF;
        return COOL_LX_ERRNO;
    }
    pid_t g = tcgetpgrp((int)fd);
    return g < 0 ? COOL_LX_ERRNO : (int64_t)g;
}

/** Whether the saved state h has echo on: 1, 0, or -4 for a freed state. */
int64_t cool_term_state_echo(int64_t h) {
    cool_term_entry e;
    if (!cool_term_load(h, &e)) {
        return COOL_LX_CLOSED;
    }
    return (e.t.c_lflag & (tcflag_t)ECHO) != 0 ? 1 : 0;
}

/** Releases a saved state's handle; a freed handle, or a copy of one, is a no op. A
 *  state term_raw saved stays the one the fault or the exit restores. */
void cool_term_state_free(int64_t h) {
    cool_ht_lock(&cool_term_tab);
    cool_ht_drop_locked(&cool_term_tab, h);
    cool_ht_unlock(&cool_term_tab);
}
