/* The C side of cmd_close_fallback.dusk: a seccomp filter that answers one system
   call with an errno instead of running it, the way a container's profile refuses
   a call it does not know, and a row of descriptors left open across the exec. */

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef SYS_close_range
#define SYS_close_range 436
#endif

/* Answers system call nr with err from now on, in this process and every child.
   0, or the errno the filter could not be installed with. */
static int64_t deny(long nr, int err) {
    struct sock_filter f[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)nr, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (unsigned)err),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    struct sock_fprog prog = { (unsigned short)(sizeof f / sizeof f[0]), f };
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) != 0) {
        return errno;
    }
    return 0;
}

/* close_range answers EPERM (which 1), ENOSYS (2), or ENOSYS with the directory
   read behind the walk answering ENOSYS too (3). */
int64_t close_fallback_deny(int64_t which) {
    if (which == 1) {
        return deny(SYS_close_range, EPERM);
    }
    int64_t r = deny(SYS_close_range, ENOSYS);
    if (r != 0 || which == 2) {
        return r;
    }
    return deny(SYS_getdents64, ENOSYS);
}

/* Opens /dev/null n times, none close on exec, so only the spawn's close keeps
   them from the child. The last descriptor opened. */
int64_t close_fallback_open(int64_t n) {
    int fd = -1;
    for (int64_t i = 0; i < n; i++) {
        fd = open("/dev/null", O_RDONLY);
    }
    return fd;
}
