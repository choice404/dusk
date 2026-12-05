/* process_child.h: the child half of the spawn core, what a forked child runs
   between fork and execve. process.c includes it once and nothing else does.

   The child of a threaded program is a copy of one thread with every other thread
   gone, so any lock another thread held at the fork stays held forever and any
   allocator, stdio, or C library state may be half written. The child half is
   therefore written to the vfork discipline: it reads only the plan the parent built
   before the fork, makes only raw system calls, allocates nothing, takes no lock,
   touches no stdio, never reads errno (a call's failure comes back as its negative
   return), and writes nothing outside its own frame but the error pipe. On Linux
   x86_64 and aarch64 every call is an inline system call instruction, so not even
   the C library's errno is written and no sanitizer interceptor runs; on another
   Linux target the calls go through syscall(2), whose errno is read right after the
   call that set it. The BSD and macOS branch calls the C library's async signal safe
   functions and is written to the man pages, untested.

   The child runs these in order, and a failure at any of them writes one record of
   the stage and the error to the error pipe, under PIPE_BUF so it arrives whole, and
   ends the child with status 127:

   1. signals: every signal takes its startup disposition, ignored when the program
      arrived with it ignored or the command asks for it ignored, the default
      otherwise; SIGKILL, SIGSTOP, and the C library's own pair (32 and 33 under
      glibc) are skipped, and an EINVAL from one signal is skipped too. The mask is
      still the parent's block of every signal, so no handler can run in between.
   2. namespaces: unshare(2) with the command's flags, then, for cmd_map_root, deny
      in /proc/self/setgroups and the caller's ids mapped to 0 in uid_map and gid_map.
   3. session: setsid(2), or setpgid(2) for a process group.
   4. descriptors: each standard stream's source dup'd onto 0, 1, or 2 (a source
      already on its number loses close on exec instead), each kept descriptor loses
      close on exec, and every other descriptor from 3 up is closed, the error pipe
      aside: close_range(2) over the gaps, or, on any failure of it, a walk of
      /proc/self/fd, and when the walk fails too, a failure here rather than a leak.
   5. credentials: setgroups(2) when asked or implied, then setresgid(2) and
      setresuid(2) with all three ids each, so no saved id is left to regain.
   6. directory: umask(2), then chdir(2), after the drop, so the directory is entered
      with the child's own credentials and a relative program path is read from it.
   7. the mask emptied, then execve(2) on each candidate path in order: ENOENT,
      ENOTDIR, and EACCES go on to the next, any other error stops, and after the
      last the error is EACCES when one was seen, else the last one, execvp's rule.
      ENOEXEC is reported as is; no shell is tried. */

#ifndef COOL_PROCESS_CHILD_H
#define COOL_PROCESS_CHILD_H

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/syscall.h>
#else
#include <grp.h>
#endif

/* The stages a spawn can fail at: the child's, in the order it runs them, then the
   parent's fork and cmd_output's read of the pipes. std.command names each one. */
#define COOL_STAGE_SIGNALS 1
#define COOL_STAGE_NAMESPACES 2
#define COOL_STAGE_SESSION 3
#define COOL_STAGE_DESCRIPTORS 4
#define COOL_STAGE_CREDENTIALS 5
#define COOL_STAGE_DIRECTORY 6
#define COOL_STAGE_EXEC 7
#define COOL_STAGE_FORK 8
#define COOL_STAGE_OUTPUT 9

/* The signal numbers a plan covers, 1 to 64 on Linux. */
#define COOL_CH_NSIG 65

/* What a failing child writes to the error pipe: one record, well under PIPE_BUF. */
typedef struct {
    int32_t stage;
    int32_t err;
} cool_child_report;

/* Everything the child does, decided by the parent before the fork. Every pointer
   names memory the parent allocated and keeps until the child has exec'd or failed. */
typedef struct {
    char **cands;      /* the paths to try, in order */
    int ncands;
    char **argv;       /* argv, NULL terminated */
    char **envp;       /* the environment, NULL terminated */
    const char *dir;   /* the directory to enter, or NULL */
    int src[3];        /* the source of descriptor 0, 1, 2, or -1 to leave it as is */
    int *keep;         /* the descriptors that survive, sorted, the error pipe among them */
    int nkeep;
    int *clear;        /* the descriptors that lose close on exec, cmd_keep_fd's */
    int nclear;
    int errfd;         /* the error pipe's write end */
    int rtmin;         /* the first real time signal, the end of the C library's pair */
    unsigned char ign[COOL_CH_NSIG]; /* 1 for a signal the child starts ignoring */
    int session;       /* setsid */
    int has_group;     /* setpgid(0, pgid) */
    int64_t pgid;
    int groups_mode;   /* 0 leave, 1 set the list, 2 clear the list */
    gid_t *groups;
    int ngroups;
    int has_ids;
    uid_t uid;
    gid_t gid;
    int has_umask;
    mode_t umask;
    int64_t unshare_flags;
    int map_root;
    char uid_map[48];  /* "0 <uid> 1", written after an unshare for cmd_map_root */
    int uid_map_len;
    char gid_map[48];
    int gid_map_len;
    int64_t fd_limit;  /* RLIMIT_NOFILE, for the close loop where nothing better exists */
    int inherit_fds;   /* 1 to leave every other descriptor as it is, the shell's rule */
} cool_child_plan;

#if defined(__linux__)

#ifndef SYS_close_range
#define SYS_close_range 436
#endif

/* The 32 bit targets name the full width credential calls with a 32 suffix; the
   plain names there take 16 bit ids. */
#ifdef SYS_setresuid32
#define COOL_SYS_SETRESUID SYS_setresuid32
#define COOL_SYS_SETRESGID SYS_setresgid32
#define COOL_SYS_SETGROUPS SYS_setgroups32
#else
#define COOL_SYS_SETRESUID SYS_setresuid
#define COOL_SYS_SETRESGID SYS_setresgid
#define COOL_SYS_SETGROUPS SYS_setgroups
#endif

#ifdef SYS_fcntl64
#define COOL_SYS_FCNTL SYS_fcntl64
#else
#define COOL_SYS_FCNTL SYS_fcntl
#endif

#if defined(__x86_64__)
/* One system call, its result or a negative errno, with no C library in between. */
static inline long cool_ch_sys(long n, long a, long b, long c, long d, long e, long f) {
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    long ret;
    __asm__ volatile("syscall"
                     : "=a"(ret)
                     : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
                     : "rcx", "r11", "memory");
    return ret;
}
#define COOL_CH_RAW 1
#elif defined(__aarch64__)
static inline long cool_ch_sys(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ volatile("svc 0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory");
    return x0;
}
#define COOL_CH_RAW 1
#else
/* Another Linux target: syscall(2), with errno read right after the failing call. */
static inline long cool_ch_sys(long n, long a, long b, long c, long d, long e, long f) {
    long r = syscall(n, a, b, c, d, e, f);
    return r == -1 ? -(long)errno : r;
}
#endif

#define cool_ch_sys0(n) cool_ch_sys((n), 0, 0, 0, 0, 0, 0)
#define cool_ch_sys1(n, a) cool_ch_sys((n), (long)(a), 0, 0, 0, 0, 0)
#define cool_ch_sys2(n, a, b) cool_ch_sys((n), (long)(a), (long)(b), 0, 0, 0, 0)
#define cool_ch_sys3(n, a, b, c) cool_ch_sys((n), (long)(a), (long)(b), (long)(c), 0, 0, 0)
#define cool_ch_sys4(n, a, b, c, d) cool_ch_sys((n), (long)(a), (long)(b), (long)(c), (long)(d), 0, 0)

#ifdef COOL_CH_RAW
/* The kernel's own sigaction, the shape rt_sigaction(2) reads on x86_64 and
   aarch64: the handler, the flags, the restorer, and an eight byte mask. Only
   SIG_DFL and SIG_IGN are ever set through it, so no restorer is needed. */
struct cool_ch_ksigaction {
    void (*handler)(int);
    unsigned long flags;
    void (*restorer)(void);
    unsigned long mask;
};
#endif

/* The head of one entry getdents64(2) writes, its name following. */
struct cool_ch_dirent64 {
    uint64_t ino;
    int64_t off;
    unsigned short reclen;
    unsigned char type;
    char name[];
};

/* Writes the stage and the error to the error pipe and ends the child. */
__attribute__((noreturn)) static void cool_ch_fail(const cool_child_plan *p, int stage, long neg) {
    cool_child_report rep;
    rep.stage = stage;
    rep.err = (int32_t)-neg;
    cool_ch_sys3(SYS_write, p->errfd, &rep, sizeof rep);
    for (;;) {
        cool_ch_sys1(SYS_exit_group, 127);
    }
}

/* The signals: every signal at its startup disposition, or ignored on request. */
static long cool_ch_signals(const cool_child_plan *p) {
    for (int s = 1; s < COOL_CH_NSIG; s++) {
        if (s == SIGKILL || s == SIGSTOP || (s > 31 && s < p->rtmin)) {
            continue;
        }
#ifdef COOL_CH_RAW
        struct cool_ch_ksigaction ksa;
        ksa.handler = p->ign[s] ? SIG_IGN : SIG_DFL;
        ksa.flags = 0;
        ksa.restorer = 0;
        ksa.mask = 0;
        long r = cool_ch_sys4(SYS_rt_sigaction, s, &ksa, 0, sizeof ksa.mask);
#else
        struct sigaction sa;
        sa.sa_handler = p->ign[s] ? SIG_IGN : SIG_DFL;
        sa.sa_flags = 0;
        sigemptyset(&sa.sa_mask);
        long r = sigaction(s, &sa, NULL) == 0 ? 0 : -(long)errno;
#endif
        if (r < 0 && r != -EINVAL) {
            return r;
        }
    }
    return 0;
}

/* The mask emptied, every signal deliverable again. */
static long cool_ch_unmask(void) {
#ifdef COOL_CH_RAW
    unsigned long empty = 0;
    return cool_ch_sys4(SYS_rt_sigprocmask, SIG_SETMASK, &empty, 0, sizeof empty);
#else
    sigset_t empty;
    sigemptyset(&empty);
    return sigprocmask(SIG_SETMASK, &empty, NULL) == 0 ? 0 : -(long)errno;
#endif
}

/* Writes len bytes of text to the file at path, one write. */
static long cool_ch_write_file(const char *path, const char *text, int len) {
    long fd = cool_ch_sys4(SYS_openat, AT_FDCWD, path, O_WRONLY | O_CLOEXEC, 0);
    if (fd < 0) {
        return fd;
    }
    long w = cool_ch_sys3(SYS_write, fd, text, len);
    cool_ch_sys1(SYS_close, fd);
    if (w < 0) {
        return w;
    }
    return w == len ? 0 : -EIO;
}

/* The namespaces, then the root mapping inside a new user namespace. */
static long cool_ch_namespaces(const cool_child_plan *p) {
    if (p->unshare_flags != 0) {
        long r = cool_ch_sys1(SYS_unshare, p->unshare_flags);
        if (r < 0) {
            return r;
        }
    }
    if (!p->map_root) {
        return 0;
    }
    long r = cool_ch_write_file("/proc/self/setgroups", "deny", 4);
    if (r < 0 && r != -ENOENT) {
        return r;
    }
    r = cool_ch_write_file("/proc/self/uid_map", p->uid_map, p->uid_map_len);
    if (r < 0) {
        return r;
    }
    return cool_ch_write_file("/proc/self/gid_map", p->gid_map, p->gid_map_len);
}

/* Closes every descriptor from 3 up that p->keep does not name by walking
   /proc/self/fd, for a kernel without close_range or a filter that refuses it.
   Closing while the walk reads is safe: the directory reads in descriptor order. */
static long cool_ch_close_walk(const cool_child_plan *p) {
    long dfd = cool_ch_sys4(SYS_openat, AT_FDCWD, "/proc/self/fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0);
    if (dfd < 0) {
        return dfd;
    }
    char buf[1024] __attribute__((aligned(8)));
    for (;;) {
        long n = cool_ch_sys3(SYS_getdents64, dfd, buf, sizeof buf);
        if (n <= 0) {
            cool_ch_sys1(SYS_close, dfd);
            return n;
        }
        for (long at = 0; at < n;) {
            const struct cool_ch_dirent64 *d = (const struct cool_ch_dirent64 *)(const void *)(buf + at);
            unsigned short reclen = d->reclen;
            const char *name = d->name;
            long fd = 0;
            int digits = 0;
            for (; name[digits] >= '0' && name[digits] <= '9'; digits++) {
                fd = fd * 10 + (name[digits] - '0');
            }
            int kept = 0;
            for (int k = 0; k < p->nkeep; k++) {
                kept |= p->keep[k] == fd;
            }
            if (digits > 0 && name[digits] == 0 && fd > 2 && fd != dfd && !kept) {
                cool_ch_sys1(SYS_close, fd);
            }
            if (reclen == 0) {
                break;
            }
            at += reclen;
        }
    }
}

/* Closes every descriptor from 3 up but the kept ones: close_range over each gap,
   and on any failure of it the /proc walk, else a failure. A kernel without
   close_range answers ENOSYS, and a seccomp profile that predates it often answers
   EPERM, so every error takes the walk, which closes whatever is left. */
static long cool_ch_close_others(const cool_child_plan *p) {
    unsigned long first = 3;
    for (int k = 0; k <= p->nkeep; k++) {
        unsigned long last = k < p->nkeep ? (unsigned long)p->keep[k] - 1 : ~0UL;
        if (k < p->nkeep && (unsigned long)p->keep[k] < first) {
            continue;
        }
        if (last >= first) {
            long r = cool_ch_sys3(SYS_close_range, first, last > 0xffffffffUL ? 0xffffffffUL : last, 0);
            if (r < 0) {
                return cool_ch_close_walk(p);
            }
        }
        if (k < p->nkeep) {
            first = (unsigned long)p->keep[k] + 1;
        }
    }
    return 0;
}

/* The descriptors: the streams, the kept ones, and the close of the rest. */
static long cool_ch_descriptors(const cool_child_plan *p) {
    for (int t = 0; t < 3; t++) {
        int src = p->src[t];
        long r = 0;
        if (src == t) {
            r = cool_ch_sys3(COOL_SYS_FCNTL, t, F_SETFD, 0);
        } else if (src >= 0) {
            r = cool_ch_sys3(SYS_dup3, src, t, 0);
        }
        if (r < 0) {
            return r;
        }
    }
    for (int k = 0; k < p->nclear; k++) {
        long r = cool_ch_sys3(COOL_SYS_FCNTL, p->clear[k], F_SETFD, 0);
        if (r < 0) {
            return r;
        }
    }
    return p->inherit_fds ? 0 : cool_ch_close_others(p);
}

/* The credentials: the group list, then every group id, then every user id. */
static long cool_ch_credentials(const cool_child_plan *p) {
    long r = 0;
    if (p->groups_mode == 1) {
        r = cool_ch_sys2(COOL_SYS_SETGROUPS, p->ngroups, p->groups);
    } else if (p->groups_mode == 2) {
        r = cool_ch_sys2(COOL_SYS_SETGROUPS, 0, 0);
    }
    if (r < 0 || !p->has_ids) {
        return r;
    }
    r = cool_ch_sys3(COOL_SYS_SETRESGID, p->gid, p->gid, p->gid);
    if (r < 0) {
        return r;
    }
    return cool_ch_sys3(COOL_SYS_SETRESUID, p->uid, p->uid, p->uid);
}

/* The exec: each candidate in turn by execvp's rule; answers the error to report. */
static long cool_ch_exec(const cool_child_plan *p) {
    long last = -ENOENT;
    int seen_eacces = 0;
    for (int i = 0; i < p->ncands; i++) {
        long r = cool_ch_sys3(SYS_execve, p->cands[i], p->argv, p->envp);
        if (r != -ENOENT && r != -ENOTDIR && r != -EACCES) {
            return r;
        }
        seen_eacces |= r == -EACCES;
        last = r;
    }
    return seen_eacces ? -EACCES : last;
}

/* The child: the steps in order, then the exec. Never returns. */
__attribute__((noreturn)) static void cool_child_run(const cool_child_plan *p) {
    long r = cool_ch_signals(p);
    if (r < 0) {
        cool_ch_fail(p, COOL_STAGE_SIGNALS, r);
    }
    r = cool_ch_namespaces(p);
    if (r < 0) {
        cool_ch_fail(p, COOL_STAGE_NAMESPACES, r);
    }
    if (p->session) {
        r = cool_ch_sys0(SYS_setsid);
    } else if (p->has_group) {
        r = cool_ch_sys2(SYS_setpgid, 0, p->pgid);
    }
    if (r < 0) {
        cool_ch_fail(p, COOL_STAGE_SESSION, r);
    }
    r = cool_ch_descriptors(p);
    if (r < 0) {
        cool_ch_fail(p, COOL_STAGE_DESCRIPTORS, r);
    }
    r = cool_ch_credentials(p);
    if (r < 0) {
        cool_ch_fail(p, COOL_STAGE_CREDENTIALS, r);
    }
    if (p->has_umask) {
        cool_ch_sys1(SYS_umask, p->umask);
    }
    if (p->dir) {
        r = cool_ch_sys1(SYS_chdir, p->dir);
        if (r < 0) {
            cool_ch_fail(p, COOL_STAGE_DIRECTORY, r);
        }
    }
    r = cool_ch_unmask();
    if (r < 0) {
        cool_ch_fail(p, COOL_STAGE_SIGNALS, r);
    }
    cool_ch_fail(p, COOL_STAGE_EXEC, cool_ch_exec(p));
}

#else /* the BSDs and macOS: written to the man pages, untested */

/* Writes the stage and the error to the error pipe and ends the child. errno is
   read right after the call that failed. */
__attribute__((noreturn)) static void cool_ch_fail(const cool_child_plan *p, int stage, int err) {
    cool_child_report rep;
    rep.stage = stage;
    rep.err = err;
    (void)write(p->errfd, &rep, sizeof rep);
    _exit(127);
}

/* Closes every descriptor from 3 up that p->keep does not name: closefrom(2) past
   the last kept one where it exists, a loop to the limit read in the parent below it
   and everywhere else. */
static void cool_ch_close_others(const cool_child_plan *p) {
    int top = p->nkeep > 0 ? p->keep[p->nkeep - 1] : 2;
    for (int fd = 3; fd <= top; fd++) {
        int kept = 0;
        for (int k = 0; k < p->nkeep; k++) {
            kept |= p->keep[k] == fd;
        }
        if (!kept) {
            close(fd);
        }
    }
#if defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
    closefrom(top + 1);
#else
    for (int64_t fd = top + 1; fd < p->fd_limit; fd++) {
        close((int)fd);
    }
#endif
}

__attribute__((noreturn)) static void cool_child_run(const cool_child_plan *p) {
    for (int s = 1; s < NSIG && s < COOL_CH_NSIG; s++) {
        if (s == SIGKILL || s == SIGSTOP) {
            continue;
        }
        struct sigaction sa;
        sa.sa_handler = p->ign[s] ? SIG_IGN : SIG_DFL;
        sa.sa_flags = 0;
        sigemptyset(&sa.sa_mask);
        if (sigaction(s, &sa, NULL) != 0 && errno != EINVAL) {
            cool_ch_fail(p, COOL_STAGE_SIGNALS, errno);
        }
    }
    if (p->unshare_flags != 0 || p->map_root) {
        cool_ch_fail(p, COOL_STAGE_NAMESPACES, ENOSYS);
    }
    if (p->session && setsid() < 0) {
        cool_ch_fail(p, COOL_STAGE_SESSION, errno);
    }
    if (!p->session && p->has_group && setpgid(0, (pid_t)p->pgid) != 0) {
        cool_ch_fail(p, COOL_STAGE_SESSION, errno);
    }
    for (int t = 0; t < 3; t++) {
        int src = p->src[t];
        if ((src == t && fcntl(t, F_SETFD, 0) != 0) || (src >= 0 && src != t && dup2(src, t) < 0)) {
            cool_ch_fail(p, COOL_STAGE_DESCRIPTORS, errno);
        }
    }
    for (int k = 0; k < p->nclear; k++) {
        if (fcntl(p->clear[k], F_SETFD, 0) != 0) {
            cool_ch_fail(p, COOL_STAGE_DESCRIPTORS, errno);
        }
    }
    if (!p->inherit_fds) {
        cool_ch_close_others(p);
    }
    if (p->groups_mode != 0 && setgroups(p->groups_mode == 1 ? p->ngroups : 0, p->groups) != 0) {
        cool_ch_fail(p, COOL_STAGE_CREDENTIALS, errno);
    }
#if defined(__APPLE__)
    /* macOS has no setresuid; as root setgid and setuid set all three ids */
    if (p->has_ids && (setgid(p->gid) != 0 || setuid(p->uid) != 0)) {
        cool_ch_fail(p, COOL_STAGE_CREDENTIALS, errno);
    }
#else
    if (p->has_ids && (setresgid(p->gid, p->gid, p->gid) != 0 || setresuid(p->uid, p->uid, p->uid) != 0)) {
        cool_ch_fail(p, COOL_STAGE_CREDENTIALS, errno);
    }
#endif
    if (p->has_umask) {
        umask(p->umask);
    }
    if (p->dir && chdir(p->dir) != 0) {
        cool_ch_fail(p, COOL_STAGE_DIRECTORY, errno);
    }
    sigset_t empty;
    sigemptyset(&empty);
    sigprocmask(SIG_SETMASK, &empty, NULL);
    int seen_eacces = 0;
    int last = ENOENT;
    for (int i = 0; i < p->ncands; i++) {
        execve(p->cands[i], p->argv, p->envp);
        int e = errno;
        if (e != ENOENT && e != ENOTDIR && e != EACCES) {
            cool_ch_fail(p, COOL_STAGE_EXEC, e);
        }
        seen_eacces |= e == EACCES;
        last = e;
    }
    cool_ch_fail(p, COOL_STAGE_EXEC, seen_eacces ? EACCES : last);
}

#endif

#endif
