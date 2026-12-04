/* The C side of cmd_spawn_fd_limit.dusk: the descriptor table filled to its limit
   with a given number of slots left free, and released again. */

#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

static int fd_limit_held[4096];
static int fd_limit_count = 0;
static struct rlimit fd_limit_saved;

/* The highest descriptor open now, read off /proc/self/fd. */
static int highest_open(void) {
    DIR *d = opendir("/proc/self/fd");
    if (!d) {
        return 2;
    }
    int own = dirfd(d);
    int top = 2;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        int fd = atoi(e->d_name);
        if (e->d_name[0] != '.' && fd != own && fd > top) {
            top = fd;
        }
    }
    closedir(d);
    return top;
}

/* Lowers the soft descriptor limit a little past the highest open descriptor, opens
   /dev/null close on exec until the table is full, then closes the last `leave` of
   those. The number of descriptors left held. */
int64_t fd_limit_fill(int64_t leave) {
    getrlimit(RLIMIT_NOFILE, &fd_limit_saved);
    struct rlimit low = fd_limit_saved;
    low.rlim_cur = (rlim_t)highest_open() + 17;
    setrlimit(RLIMIT_NOFILE, &low);
    for (;;) {
        int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (fd < 0 || fd_limit_count == 4096) {
            break;
        }
        fd_limit_held[fd_limit_count++] = fd;
    }
    for (int64_t i = 0; i < leave && fd_limit_count > 0; i++) {
        close(fd_limit_held[--fd_limit_count]);
    }
    return fd_limit_count;
}

/* Closes every descriptor the fill holds and restores the limit. */
void fd_limit_release(void) {
    while (fd_limit_count > 0) {
        close(fd_limit_held[--fd_limit_count]);
    }
    setrlimit(RLIMIT_NOFILE, &fd_limit_saved);
}

/* Closes descriptor fd. */
void fd_limit_close(int64_t fd) {
    close((int)fd);
}
