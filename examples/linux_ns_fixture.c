#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

/* What the namespace records read that std does not offer: the inode that names a
   namespace, which tells two namespaces of a kind apart, and this process's pid as
   its own PID namespace numbers it. */

/* The inode of the file at path, a /proc/self/ns link's namespace, or -1. */
int64_t linux_ns_fixture_inode(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return -1;
    }
    return (int64_t)st.st_ino;
}

/* This process's pid in its own PID namespace. */
int64_t linux_ns_fixture_pid(void) {
    return (int64_t)getpid();
}
