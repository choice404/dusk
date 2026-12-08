/* stdc.h: the C library calls the standard library reaches through cool_ names,
   std.fs's file and directory calls, std.io's and std.bufio's byte copy, and
   std.rand's entropy. Each entry is a shim over the C call it names, so a program
   that imports one of those modules reserves no C library name: it may declare or
   call open, write, memcpy, or getrandom itself, and a dusk function of its own may
   take the name. An export "C" function may not, since the runtime calls each of
   them and an export would answer the runtime's call too.

   A path crosses as a pointer and a byte count and is copied into a terminated
   buffer here, ctext.h's, so a path holding a NUL byte is refused with -2 and never
   reaches C shorter than the program holds it. An entry answers its value on
   success or -1 with errno set, and errno stays as the failing call left it through
   the cleanup after it, so std.os's os_errno reads it at once. A call a signal
   interrupts is made again, all but close, which never is.

   dusk's open flags and seek whence values are the Linux numbers, its portable
   encoding. A host whose numbers are dusk's takes every flag as it is; any other
   host gets the seven std.fs names translated to its own O_ values, and a flag bit
   it has no translation for is refused with EINVAL. Every descriptor open_file
   opens is close on exec, and set_close_on_exec clears the flag for a descriptor
   a shell that run starts should be handed.

   Not a standalone header: runtime.c includes it once, so the wasm playground,
   which links runtime.c and wasm_shim.c alone, compiles it too. The BSD and macOS
   branches are written and untested */

#ifndef COOL_STDC_H
#define COOL_STDC_H

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#if defined(__linux__) || defined(__APPLE__)
#include <sys/random.h>
#endif

#include "cool_fault.h"
#include "ctext.h"

/* The refusal a path holding a NUL byte answers */
#define COOL_STDC_NUL (-2)

/* The stack buffer a path is copied into when it fits */
#define COOL_STDC_STACK 512

/* The most bytes getentropy hands back in one call */
#define COOL_STDC_ENTROPY_CHUNK 256

/* dusk's open flag bits, the Linux numbers std.fs's o_ functions return */
#define COOL_DO_WRONLY 1
#define COOL_DO_RDWR 2
#define COOL_DO_ACCMODE 3
#define COOL_DO_CREAT 64
#define COOL_DO_EXCL 128
#define COOL_DO_TRUNC 512
#define COOL_DO_APPEND 1024
#define COOL_DO_KNOWN (COOL_DO_ACCMODE | COOL_DO_CREAT | COOL_DO_EXCL | COOL_DO_TRUNC | COOL_DO_APPEND)

/* Whether the host's open flag numbers are dusk's, so a flag passes as it is.
   Compared in C rather than by the preprocessor, since a C library may spell an
   O_ value with a cast or an enum */
static int cool_stdc_host_flags(void) {
    return O_RDONLY == 0 && O_WRONLY == COOL_DO_WRONLY && O_RDWR == COOL_DO_RDWR && O_CREAT == COOL_DO_CREAT &&
           O_EXCL == COOL_DO_EXCL && O_TRUNC == COOL_DO_TRUNC && O_APPEND == COOL_DO_APPEND;
}

/* The host's open flags for dusk's flags into *out, close on exec added: 0, or -1
   with errno EINVAL for a bit or an access mode the host has no translation for */
static int cool_stdc_open_flags(int32_t flags, int *out) {
    if (cool_stdc_host_flags()) {
        *out = (int)flags | O_CLOEXEC;
        return 0;
    }
    int access = flags & COOL_DO_ACCMODE;
    if ((flags & ~COOL_DO_KNOWN) != 0 || access == COOL_DO_ACCMODE) {
        errno = EINVAL;
        return -1;
    }
    int host = O_CLOEXEC;
    host |= access == COOL_DO_WRONLY ? O_WRONLY : access == COOL_DO_RDWR ? O_RDWR : O_RDONLY;
    host |= (flags & COOL_DO_CREAT) ? O_CREAT : 0;
    host |= (flags & COOL_DO_EXCL) ? O_EXCL : 0;
    host |= (flags & COOL_DO_TRUNC) ? O_TRUNC : 0;
    host |= (flags & COOL_DO_APPEND) ? O_APPEND : 0;
    *out = host;
    return 0;
}

/* Releases a path cool_ct_text copied, keeping errno, so the failure read after
   the release is still the call's */
static void cool_stdc_done(char *path, char *stack) {
    int saved = errno;
    cool_ct_done(path, stack);
    errno = saved;
}

/* The byte count a read or a write may ask for: n, or the most one call takes when
   n is past it, since a shorter count is a legal short transfer */
static size_t cool_stdc_count(int64_t n) {
    if ((uint64_t)n > (uint64_t)SSIZE_MAX) {
        return (size_t)SSIZE_MAX;
    }
    return (size_t)n;
}

/** Opens the n bytes at p as a path with dusk's open flags and the create mode,
 *  close on exec. The descriptor, -1 with errno set, or -2 for a path holding a
 *  NUL byte */
int32_t cool_fs_open_n(const char *p, int64_t n, int32_t flags, int32_t mode) {
    char stack[COOL_STDC_STACK];
    char *path = cool_ct_text(stack, sizeof stack, p, n);
    if (!path) {
        return COOL_STDC_NUL;
    }
    int host = 0;
    if (cool_stdc_open_flags(flags, &host) != 0) {
        cool_stdc_done(path, stack);
        return -1;
    }
    int fd = -1;
    do {
        fd = open(path, host, (mode_t)mode);
    } while (fd < 0 && errno == EINTR);
    cool_stdc_done(path, stack);
    return fd;
}

/** Closes fd. 0, or -1 with errno set. Never made again: an EINTR return counts as
 *  closed, the Linux rule, since the descriptor is gone and its number may already
 *  be another thread's */
int32_t cool_fs_close(int32_t fd) {
    if (close(fd) < 0 && errno != EINTR) {
        return -1;
    }
    return 0;
}

/** Reads up to n bytes from fd into buf: the count read, 0 at the end of the file,
 *  or -1 with errno set, EINVAL for a negative n */
int64_t cool_fs_read(int32_t fd, void *buf, int64_t n) {
    if (n < 0) {
        errno = EINVAL;
        return -1;
    }
    size_t len = cool_stdc_count(n);
    for (;;) {
        ssize_t got = read(fd, buf, len);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        return (int64_t)got;
    }
}

/** Writes up to n bytes from buf to fd: the count written, which a short write
 *  leaves below n, or -1 with errno set, EINVAL for a negative n */
int64_t cool_fs_write(int32_t fd, const void *buf, int64_t n) {
    if (n < 0) {
        errno = EINVAL;
        return -1;
    }
    size_t len = cool_stdc_count(n);
    for (;;) {
        ssize_t put = write(fd, buf, len);
        if (put < 0 && errno == EINTR) {
            continue;
        }
        return (int64_t)put;
    }
}

/* The host's whence for dusk's: 0, 1, and 2 everywhere, and on Linux any other
   value as it is, SEEK_DATA and SEEK_HOLE among them. -1 for one the host does not
   read the same way */
static int cool_stdc_whence(int32_t whence) {
    if (whence == 0) {
        return SEEK_SET;
    }
    if (whence == 1) {
        return SEEK_CUR;
    }
    if (whence == 2) {
        return SEEK_END;
    }
#if defined(__linux__)
    return (int)whence;
#else
    return -1;
#endif
}

/** Moves fd's offset by off from whence: the offset from the start of the file, or
 *  -1 with errno set, EINVAL for a whence the host does not read as dusk does and
 *  EOVERFLOW for an offset the host's off_t cannot hold */
int64_t cool_fs_seek(int32_t fd, int64_t off, int32_t whence) {
    int host = cool_stdc_whence(whence);
    if (host < 0) {
        errno = EINVAL;
        return -1;
    }
    if ((int64_t)(off_t)off != off) {
        errno = EOVERFLOW;
        return -1;
    }
    return (int64_t)lseek(fd, (off_t)off, host);
}

/** Makes the directory the n bytes at p name, with mode. 0, -1 with errno set, or
 *  -2 for a path holding a NUL byte */
int32_t cool_fs_mkdir_n(const char *p, int64_t n, int32_t mode) {
    char stack[COOL_STDC_STACK];
    char *path = cool_ct_text(stack, sizeof stack, p, n);
    if (!path) {
        return COOL_STDC_NUL;
    }
    int rc = mkdir(path, (mode_t)mode);
    cool_stdc_done(path, stack);
    return rc;
}

/** Removes the empty directory the n bytes at p name. 0, -1 with errno set, or -2
 *  for a path holding a NUL byte */
int32_t cool_fs_rmdir_n(const char *p, int64_t n) {
    char stack[COOL_STDC_STACK];
    char *path = cool_ct_text(stack, sizeof stack, p, n);
    if (!path) {
        return COOL_STDC_NUL;
    }
    int rc = rmdir(path);
    cool_stdc_done(path, stack);
    return rc;
}

/** Removes the file the n bytes at p name, a symlink itself and never its target.
 *  0, -1 with errno set, or -2 for a path holding a NUL byte */
int32_t cool_fs_unlink_n(const char *p, int64_t n) {
    char stack[COOL_STDC_STACK];
    char *path = cool_ct_text(stack, sizeof stack, p, n);
    if (!path) {
        return COOL_STDC_NUL;
    }
    int rc = unlink(path);
    cool_stdc_done(path, stack);
    return rc;
}

/** Renames the path the on bytes at o name to the one the nn bytes at nw name. 0,
 *  -1 with errno set, or -2 when either path holds a NUL byte */
int32_t cool_fs_rename_n(const char *o, int64_t on, const char *nw, int64_t nn) {
    char old_stack[COOL_STDC_STACK];
    char new_stack[COOL_STDC_STACK];
    char *old_path = cool_ct_text(old_stack, sizeof old_stack, o, on);
    if (!old_path) {
        return COOL_STDC_NUL;
    }
    char *new_path = cool_ct_text(new_stack, sizeof new_stack, nw, nn);
    if (!new_path) {
        cool_ct_done(old_path, old_stack);
        return COOL_STDC_NUL;
    }
    int rc = rename(old_path, new_path);
    cool_stdc_done(old_path, old_stack);
    cool_stdc_done(new_path, new_stack);
    return rc;
}

/** Sets fd's close on exec flag when on is not 0 and clears it when it is. 0, or -1
 *  with errno set */
int32_t cool_fs_set_cloexec(int32_t fd, int32_t on) {
    int flags = fcntl(fd, F_GETFD);
    if (flags < 0) {
        return -1;
    }
    int want = on ? (flags | FD_CLOEXEC) : (flags & ~FD_CLOEXEC);
    if (want == flags) {
        return 0;
    }
    if (fcntl(fd, F_SETFD, want) < 0) {
        return -1;
    }
    return 0;
}

/** Copies n bytes from src to dst, the two allowed to overlap. A count of 0 or
 *  below copies nothing; a null pointer beside a positive count is the null
 *  fault, and a count past the target's memory is a CBoundary fault */
void cool_mem_copy(void *dst, const void *src, int64_t n) {
    if (n <= 0) {
        return;
    }
    if (!dst || !src) {
        cool_null_fault();
        return;
    }
#if INT64_MAX > SIZE_MAX
    if ((uint64_t)n > (uint64_t)SIZE_MAX) {
        cool_fault(COOL_F_CBOUNDARY, NULL, "a copy of %" PRId64 " bytes does not fit this target's memory", n);
    }
#endif
    memmove(dst, src, (size_t)n);
}

/* Fills the len bytes at p from the system's entropy source, getrandom on Linux and
   getentropy elsewhere, a call made again when a signal interrupts it or hands back
   fewer bytes. 0, or -1 with errno set */
static int cool_stdc_entropy(unsigned char *p, size_t len) {
    size_t done = 0;
    while (done < len) {
        size_t want = len - done;
#if defined(__linux__)
        ssize_t got = getrandom(p + done, want, 0);
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        done += (size_t)got;
#else
        if (want > COOL_STDC_ENTROPY_CHUNK) {
            want = COOL_STDC_ENTROPY_CHUNK;
        }
        if (getentropy(p + done, want) != 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        done += want;
#endif
    }
    return 0;
}

/** Fills the n bytes at buf with entropy from the system. n, 0 for a count of 0 or
 *  below, or -1 with errno set, EINVAL for a count past the target's memory. A
 *  null buf beside a positive count is the null fault */
int64_t cool_os_random(void *buf, int64_t n) {
    if (n <= 0) {
        return 0;
    }
    if (!buf) {
        cool_null_fault();
        return -1;
    }
#if INT64_MAX > SIZE_MAX
    if ((uint64_t)n > (uint64_t)SIZE_MAX) {
        errno = EINVAL;
        return -1;
    }
#endif
    if (cool_stdc_entropy((unsigned char *)buf, (size_t)n) != 0) {
        return -1;
    }
    return n;
}

#endif
