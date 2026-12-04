#define _GNU_SOURCE
#include <sched.h>
#include <stdint.h>
#include <sys/mount.h>

/* The C headers' value of each flag std.linuxflags names, in the order
   examples/linux_queries.dusk lists them, so the record holds every dusk value to the
   kernel's own. -1 past the end. */
int64_t linux_flags_fixture(int64_t i) {
    static const int64_t values[] = {
        MS_RDONLY, MS_NOSUID, MS_NODEV, MS_NOEXEC, MS_REMOUNT, MS_NOATIME, MS_BIND,
        MS_MOVE, MS_REC, MS_PRIVATE, MS_SLAVE, MS_SHARED, MS_RELATIME,
        MNT_FORCE, MNT_DETACH, MNT_EXPIRE,
        CLONE_NEWTIME, CLONE_NEWNS, CLONE_NEWCGROUP, CLONE_NEWUTS, CLONE_NEWIPC,
        CLONE_NEWUSER, CLONE_NEWPID, CLONE_NEWNET,
    };
    if (i < 0 || i >= (int64_t)(sizeof values / sizeof values[0])) {
        return -1;
    }
    return values[i];
}
