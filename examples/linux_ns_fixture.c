#include <signal.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* What the namespace records read that std does not offer: the inode that names a
   namespace, which tells two namespaces of a kind apart, this process's pid as its
   own PID namespace numbers it, the page size, and the end of a child. */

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

/* The machine's page size. */
int64_t linux_ns_fixture_page(void) {
    return (int64_t)sysconf(_SC_PAGESIZE);
}

/* Ends pid and reaps it when it is a live child of this process, which waitpid
   alone can tell: 0, or -1 for a pid that is not, which is left alone. */
int64_t linux_ns_fixture_reap(int64_t pid) {
    if (pid <= 0 || waitpid((pid_t)pid, NULL, WNOHANG) != 0) {
        return -1;
    }
    kill((pid_t)pid, SIGKILL);
    int st = 0;
    return waitpid((pid_t)pid, &st, 0) == (pid_t)pid ? 0 : -1;
}
