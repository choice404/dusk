#define _GNU_SOURCE
/* process.c: the spawn core std.command runs on, children started from an argv
   list with no shell and kept in a table of handles.

   A Command is a builder: a C entry holding the program, its arguments, its
   environment changes, its directory, its standard streams, the descriptors it
   keeps, the signals it ignores, its session or group, its credentials, its umask,
   and its namespaces. A builder call never fails; the first refusal is remembered
   and reported by cmd_spawn, cmd_exec, or cmd_output. A command is reusable, and a
   copy of its handle names the same builder.

   A Child is an entry of the child table: the pid, a pidfd naming the process
   itself rather than its number, the parent's end of each piped stream, and the
   exit status once it is recorded. The table owns every one of those, so a copy of
   the handle shares them, a close through any copy closes them once, and a call on
   a closed handle answers child handle is closed rather than reaching a descriptor
   or a pid someone else now holds.

   The table's mutex is the lock every reap happens under. A spawn holds it across
   the fork and the pidfd_open, so no reaper can take a child's status before the
   child is recorded, and on a kernel that has pidfds a pidfd_open that fails kills
   and reaps the new child under it and fails the spawn, so no entry there goes
   without its pidfd; a wait blocks with the mutex released, on the pidfd with
   poll(2) or with waitid(2) and WNOWAIT, which waits without reaping, then takes the
   mutex and reaps with WNOHANG. A pid therefore never leaves the kernel's process
   table while an entry still names it without a recorded status, so the number is
   never handed to a new process under a live entry. A status taken outside the
   runtime, by a C library's own wait, answers ECHILD, which is reported as child
   status was taken outside dusk and never waited for. A closed Child whose status
   is not recorded stays in the table as forgotten, and every spawn and every
   reap_orphans sweeps the forgotten ones, reaping each that has exited.

   The child half, what runs between fork and execve, is process_child.h. */

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/syscall.h>
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__)
#include <sys/event.h>
#include <sys/time.h>
#define COOL_PROC_KQUEUE 1
#endif

#include "ctext.h"
#include "handle_table.h"
#include "process_child.h"

extern char **environ;
extern void *cool_gen_alloc(int64_t n);
extern void cool_gen_free(void *p);
extern int64_t cool_sig_snapshot_ignored(int64_t number);
extern int64_t cool_sig_is_claimed(int64_t number);
/* Weak, so a library archive that never arms a watch does not pull the reactor,
   and its constructor's SIGPIPE ignore, into a host linking only this object;
   with no reactor linked no watch can exist to remove */
extern int64_t cool_reactor_unwatch(int64_t fd) __attribute__((weak));

/* waitid(2)'s idtype for a pidfd, Linux 5.4; a C library may name it only in its
   enum. */
#define COOL_P_PIDFD 3
#if defined(__linux__)
#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif
#ifndef SYS_pidfd_send_signal
#define SYS_pidfd_send_signal 424
#endif
#endif
#ifndef CLONE_NEWUSER
#define CLONE_NEWUSER 0x10000000
#endif

/* The refusals a spawn, an exec, or an output reports with a detail word.
   std.command turns each into its own sentence. */
#define COOL_CMD_FREED 1           /* the command was freed, or never made */
#define COOL_CMD_NOMEM 2           /* a builder call ran out of memory */
#define COOL_CMD_NUL_PATH 3
#define COOL_CMD_NUL_ARG 4         /* detail: the argument's argv index */
#define COOL_CMD_NUL_ARGV0 5
#define COOL_CMD_ENV_KEY 6         /* an empty key, or one holding '=' or a NUL */
#define COOL_CMD_NUL_ENV_VALUE 7
#define COOL_CMD_NUL_DIR 8
#define COOL_CMD_KEEP_LOW 9        /* detail: the descriptor */
#define COOL_CMD_SIG_RANGE 10      /* detail: the number */
#define COOL_CMD_SIG_RESERVED 11   /* detail: the number */
#define COOL_CMD_SIG_UNCATCHABLE 12 /* detail: the number */
#define COOL_CMD_SESSION_GROUP 13
#define COOL_CMD_ID_RANGE 14       /* detail: the id */
#define COOL_CMD_PGID_RANGE 15     /* detail: the group */
#define COOL_CMD_UMASK_RANGE 16    /* detail: the mask */
#define COOL_CMD_MAP_ROOT 17
#define COOL_CMD_EXEC_UNDO 18      /* detail: which setting, COOL_UNDO_* */
#define COOL_CMD_OUTPUT_STDIN 19

/* The settings cmd_exec refuses, since a failed exec could not undo them. */
#define COOL_UNDO_STDIN 1
#define COOL_UNDO_STDOUT 2
#define COOL_UNDO_STDERR 3
#define COOL_UNDO_DIR 4
#define COOL_UNDO_IDS 5
#define COOL_UNDO_GROUPS 6
#define COOL_UNDO_SESSION 7
#define COOL_UNDO_GROUP 8
#define COOL_UNDO_UMASK 9
#define COOL_UNDO_UNSHARE 10
#define COOL_UNDO_MAP_ROOT 11

/* What a spawn, an exec, or an output answers: success, an OS failure with the
   errno and the stage, or a refusal with the code and the detail. */
#define COOL_RUN_OK 0
#define COOL_RUN_OS 1
#define COOL_RUN_REFUSED 2
#define COOL_RUN_TAKEN 3

/* A standard stream's setting. */
#define COOL_STDIO_INHERIT 0
#define COOL_STDIO_NULL 1
#define COOL_STDIO_PIPE 2
#define COOL_STDIO_FD 3

/* The states a wait answers. */
#define COOL_ST_RUNNING 0
#define COOL_ST_EXITED 1
#define COOL_ST_SIGNALED 2
#define COOL_ST_STOPPED 3
#define COOL_ST_CONTINUED 4

/* One environment change: a key set to a value, or removed when val is NULL. */
typedef struct {
    char *key;
    char *val;
} cool_env_op;

/* A command's builder state. */
typedef struct {
    char *path;
    char **args;
    int nargs;
    int capargs;
    char *argv0;
    int env_cleared;
    cool_env_op *env;
    int nenv;
    int capenv;
    char *dir;
    int stdio_set[3];
    int stdio_kind[3];
    int64_t stdio_fd[3];
    int64_t *keep;
    int nkeep;
    int capkeep;
    unsigned char ign[COOL_CH_NSIG];
    int session;
    int has_group;
    int64_t pgid;
    int has_ids;
    uid_t uid;
    gid_t gid;
    int has_groups;
    gid_t *groups;
    int ngroups;
    int has_umask;
    mode_t umask;
    int64_t unshare_flags;
    int map_root;
    int64_t err_code;
    int64_t err_detail;
    int inherit_fds;      /* the shell's commands: no descriptor closed but close on exec */
} cool_cmd;

typedef struct {
    cool_cmd *c;
} cool_cmd_slot;

/* A child's entry. A closed entry whose status is not recorded is forgotten: it
   stays until a sweep reaps it. An entry leaves the table once it is closed, its
   status recorded or lost, and no wait is blocked on it. */
typedef struct {
    pid_t pid;
    int xfd;              /* the exit descriptor: a pidfd on Linux, a kqueue elsewhere; -1 none */
    int is_pidfd;
    int fds[3];           /* the parent's end of the piped stdin, stdout, stderr; -1 none */
    uint64_t seq;         /* the spawn's order, the newest entry wins a pid */
    int users;            /* waits blocked on this entry with the mutex released */
    unsigned char closed;
    unsigned char reaped; /* the exit status is recorded */
    unsigned char lost;   /* the status was taken outside the runtime */
    int st_kind;
    int st_value;
    int st_core;
} cool_child_entry;

static cool_htab cool_cmd_tab = COOL_HTAB_INIT(cool_cmd_slot);
/* The child table; its mutex is cool_child_mu, the lock every reap happens under. */
static cool_htab cool_child_tab = COOL_HTAB_INIT(cool_child_entry);
static uint64_t cool_child_seq = 0;
/* Whether waitid(2) takes P_PIDFD here, Linux 5.4 and later; cleared on EINVAL. */
static int cool_pidfd_waitid = 1;

/* ---- the builder ---- */

/* The command h names with the command table locked, or NULL with it unlocked. */
static cool_cmd *cool_cmd_lock(int64_t h) {
    cool_ht_lock(&cool_cmd_tab);
    cool_cmd_slot *s = cool_ht_get_locked(&cool_cmd_tab, h);
    if (!s) {
        cool_ht_unlock(&cool_cmd_tab);
        return NULL;
    }
    return s->c;
}

static void cool_cmd_unlock(void) {
    cool_ht_unlock(&cool_cmd_tab);
}

/* Remembers a builder refusal unless an earlier one is already remembered. */
static void cool_cmd_refuse(cool_cmd *c, int64_t code, int64_t detail) {
    if (c->err_code == 0) {
        c->err_code = code;
        c->err_detail = detail;
    }
}

/* A malloc'd terminated copy of n bytes at p. NULL with *nul set for a text holding
   a NUL, NULL alone when memory runs out. */
static char *cool_cmd_dup(const char *p, int64_t n, int *nul) {
    size_t len = cool_ct_span(p, n);
    *nul = len > 0 && memchr(p, 0, len) != NULL;
    if (*nul) {
        return NULL;
    }
    char *s = malloc(len + 1);
    if (!s) {
        return NULL;
    }
    if (len > 0) {
        memcpy(s, p, len);
    }
    s[len] = 0;
    return s;
}

/* Makes room for one more element in a growable array. 0, or -1 out of memory. */
static int cool_grow(void **arr, int *cap, int count, size_t elem) {
    if (count < *cap) {
        return 0;
    }
    int ncap = *cap ? *cap * 2 : 8;
    void *n = realloc(*arr, (size_t)ncap * elem);
    if (!n) {
        return -1;
    }
    *arr = n;
    *cap = ncap;
    return 0;
}

/** A new command for the program at path (n bytes), or -1 when memory runs out.
 *  A path holding a NUL is remembered as the command's refusal. */
int64_t cool_cmd_new_n(const char *path, int64_t n) {
    cool_cmd *c = calloc(1, sizeof *c);
    if (!c) {
        return -1;
    }
    int nul = 0;
    c->path = cool_cmd_dup(path, n, &nul);
    if (!c->path) {
        cool_cmd_refuse(c, nul ? COOL_CMD_NUL_PATH : COOL_CMD_NOMEM, 0);
    }
    for (int t = 0; t < 3; t++) {
        c->stdio_fd[t] = -1;
    }
    cool_cmd_slot s = { c };
    cool_ht_lock(&cool_cmd_tab);
    int64_t h = cool_ht_add_locked(&cool_cmd_tab, &s);
    cool_ht_unlock(&cool_cmd_tab);
    if (h == 0) {
        free(c->path);
        free(c);
        return -1;
    }
    return h;
}

/** Appends one argument (n bytes). */
void cool_cmd_arg_n(int64_t h, const char *p, int64_t n) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    int nul = 0;
    char *a = cool_cmd_dup(p, n, &nul);
    if (!a || cool_grow((void **)&c->args, &c->capargs, c->nargs, sizeof(char *)) != 0) {
        cool_cmd_refuse(c, nul ? COOL_CMD_NUL_ARG : COOL_CMD_NOMEM, c->nargs + 1);
        free(a);
    } else {
        c->args[c->nargs++] = a;
    }
    cool_cmd_unlock();
}

/** Sets argv[0], the name the program sees itself started under. */
void cool_cmd_argv0_n(int64_t h, const char *p, int64_t n) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    int nul = 0;
    char *a = cool_cmd_dup(p, n, &nul);
    if (!a) {
        cool_cmd_refuse(c, nul ? COOL_CMD_NUL_ARGV0 : COOL_CMD_NOMEM, 0);
    } else {
        free(c->argv0);
        c->argv0 = a;
    }
    cool_cmd_unlock();
}

/* Sets key to val, or removes it for a NULL val, replacing an earlier change of the
   same key. Takes ownership of both. */
static void cool_cmd_env_put(cool_cmd *c, char *key, char *val) {
    for (int i = 0; i < c->nenv; i++) {
        if (strcmp(c->env[i].key, key) == 0) {
            free(c->env[i].val);
            free(key);
            c->env[i].val = val;
            return;
        }
    }
    if (cool_grow((void **)&c->env, &c->capenv, c->nenv, sizeof(cool_env_op)) != 0) {
        cool_cmd_refuse(c, COOL_CMD_NOMEM, 0);
        free(key);
        free(val);
        return;
    }
    c->env[c->nenv].key = key;
    c->env[c->nenv].val = val;
    c->nenv++;
}

/* A copy of an environment key, or NULL with the refusal remembered. */
static char *cool_cmd_env_key(cool_cmd *c, const char *k, int64_t kn) {
    int nul = 0;
    char *key = cool_cmd_dup(k, kn, &nul);
    if (!key) {
        cool_cmd_refuse(c, nul ? COOL_CMD_ENV_KEY : COOL_CMD_NOMEM, 0);
        return NULL;
    }
    if (key[0] == 0 || strchr(key, '=') != NULL) {
        cool_cmd_refuse(c, COOL_CMD_ENV_KEY, 0);
        free(key);
        return NULL;
    }
    return key;
}

/** Sets the environment variable k to v in the child's environment. */
void cool_cmd_env_n(int64_t h, const char *k, int64_t kn, const char *v, int64_t vn) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    char *key = cool_cmd_env_key(c, k, kn);
    if (key) {
        int nul = 0;
        char *val = cool_cmd_dup(v, vn, &nul);
        if (!val) {
            cool_cmd_refuse(c, nul ? COOL_CMD_NUL_ENV_VALUE : COOL_CMD_NOMEM, 0);
            free(key);
        } else {
            cool_cmd_env_put(c, key, val);
        }
    }
    cool_cmd_unlock();
}

/** Removes the environment variable k from the child's environment. */
void cool_cmd_env_remove_n(int64_t h, const char *k, int64_t kn) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    char *key = cool_cmd_env_key(c, k, kn);
    if (key) {
        cool_cmd_env_put(c, key, NULL);
    }
    cool_cmd_unlock();
}

/** Starts the child's environment empty, dropping every earlier change. */
void cool_cmd_env_clear(int64_t h) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    for (int i = 0; i < c->nenv; i++) {
        free(c->env[i].key);
        free(c->env[i].val);
    }
    c->nenv = 0;
    c->env_cleared = 1;
    cool_cmd_unlock();
}

/** Sets the directory the child starts in. */
void cool_cmd_dir_n(int64_t h, const char *p, int64_t n) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    int nul = 0;
    char *d = cool_cmd_dup(p, n, &nul);
    if (!d) {
        cool_cmd_refuse(c, nul ? COOL_CMD_NUL_DIR : COOL_CMD_NOMEM, 0);
    } else {
        free(c->dir);
        c->dir = d;
    }
    cool_cmd_unlock();
}

/** Sets standard stream which (0 stdin, 1 stdout, 2 stderr) to kind: 0 inherit, 1
 *  the null device, 2 a pipe, 3 the descriptor fd. */
void cool_cmd_stdio(int64_t h, int64_t which, int64_t kind, int64_t fd) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    if (which >= 0 && which < 3 && kind >= COOL_STDIO_INHERIT && kind <= COOL_STDIO_FD) {
        c->stdio_set[which] = 1;
        c->stdio_kind[which] = (int)kind;
        c->stdio_fd[which] = kind == COOL_STDIO_FD ? fd : -1;
    }
    cool_cmd_unlock();
}

/** Keeps descriptor fd, 3 or above, open in the child under its own number. */
void cool_cmd_keep_fd(int64_t h, int64_t fd) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    if (fd < 3) {
        cool_cmd_refuse(c, COOL_CMD_KEEP_LOW, fd);
    } else if (cool_grow((void **)&c->keep, &c->capkeep, c->nkeep, sizeof(int64_t)) != 0) {
        cool_cmd_refuse(c, COOL_CMD_NOMEM, 0);
    } else {
        c->keep[c->nkeep++] = fd;
    }
    cool_cmd_unlock();
}

/* The last signal number a command can name. */
static int64_t cool_proc_sig_max(void) {
#ifdef SIGRTMAX
    int64_t top = SIGRTMAX;
#else
    int64_t top = NSIG - 1;
#endif
    return top < COOL_CH_NSIG - 1 ? top : COOL_CH_NSIG - 1;
}

/* Whether a number is the C library's own, 32 and 33 under glibc. */
static int cool_proc_sig_reserved(int64_t n) {
#ifdef SIGRTMIN
    return n > 31 && n < SIGRTMIN;
#else
    (void)n;
    return 0;
#endif
}

/** Starts the child with the signal numbered number ignored. */
void cool_cmd_ignore_signal(int64_t h, int64_t number) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    if (number < 1 || number > cool_proc_sig_max()) {
        cool_cmd_refuse(c, COOL_CMD_SIG_RANGE, number);
    } else if (cool_proc_sig_reserved(number)) {
        cool_cmd_refuse(c, COOL_CMD_SIG_RESERVED, number);
    } else if (number == SIGKILL || number == SIGSTOP) {
        cool_cmd_refuse(c, COOL_CMD_SIG_UNCATCHABLE, number);
    } else {
        c->ign[number] = 1;
    }
    cool_cmd_unlock();
}

/** Starts the child in a new session it leads. */
void cool_cmd_session(int64_t h) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    c->session = 1;
    cool_cmd_unlock();
}

/** Starts the child in process group pgid, or in a new group it leads for 0. */
void cool_cmd_group(int64_t h, int64_t pgid) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    if (pgid < 0 || pgid > INT_MAX) {
        cool_cmd_refuse(c, COOL_CMD_PGID_RANGE, pgid);
    } else {
        c->has_group = 1;
        c->pgid = pgid;
    }
    cool_cmd_unlock();
}

/* Whether an id fits a uid_t or gid_t and is not the -1 that means unchanged. */
static int cool_proc_id_ok(int64_t id) {
    return id >= 0 && id < 0xffffffffLL;
}

/** Runs the child as user uid and group gid, real, effective, and saved alike. */
void cool_cmd_ids(int64_t h, int64_t uid, int64_t gid) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    if (!cool_proc_id_ok(uid) || !cool_proc_id_ok(gid)) {
        cool_cmd_refuse(c, COOL_CMD_ID_RANGE, cool_proc_id_ok(uid) ? gid : uid);
    } else {
        c->has_ids = 1;
        c->uid = (uid_t)uid;
        c->gid = (gid_t)gid;
    }
    cool_cmd_unlock();
}

/** Sets the child's supplementary groups to the n ids at gids. */
void cool_cmd_groups(int64_t h, const int64_t *gids, int64_t n) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    gid_t *list = n > 0 && n < INT_MAX ? malloc((size_t)n * sizeof(gid_t)) : NULL;
    if (n > 0 && !list) {
        cool_cmd_refuse(c, COOL_CMD_NOMEM, 0);
        cool_cmd_unlock();
        return;
    }
    for (int64_t i = 0; i < n; i++) {
        if (!cool_proc_id_ok(gids[i])) {
            cool_cmd_refuse(c, COOL_CMD_ID_RANGE, gids[i]);
            free(list);
            cool_cmd_unlock();
            return;
        }
        list[i] = (gid_t)gids[i];
    }
    free(c->groups);
    c->groups = list;
    c->ngroups = n > 0 ? (int)n : 0;
    c->has_groups = 1;
    cool_cmd_unlock();
}

/** Sets the child's file mode creation mask, 0 to 0777. */
void cool_cmd_umask(int64_t h, int64_t mask) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    if (mask < 0 || mask > 0777) {
        cool_cmd_refuse(c, COOL_CMD_UMASK_RANGE, mask);
    } else {
        c->has_umask = 1;
        c->umask = (mode_t)mask;
    }
    cool_cmd_unlock();
}

/** Sets the namespaces the child unshares before it execs, unshare(2)'s flags. */
void cool_cmd_unshare(int64_t h, int64_t flags) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    c->unshare_flags = flags;
    cool_cmd_unlock();
}

/** Maps the caller's user and group to 0 inside the child's new user namespace. */
void cool_cmd_map_root(int64_t h) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    c->map_root = 1;
    cool_cmd_unlock();
}

/** A copy of the command's program path from the generational heap, the caller's
 *  to free: empty for a freed command or one whose path was refused, NULL only
 *  when memory runs out. */
char *cool_cmd_path(int64_t h) {
    // Copied out under the table's lock and allocated after it, so a fault inside
    // the generational heap never leaves the table locked for the hook
    cool_cmd *c = cool_cmd_lock(h);
    char *copy = strdup(c && c->path ? c->path : "");
    if (c) {
        cool_cmd_unlock();
    }
    if (!copy) {
        return NULL;
    }
    size_t len = strlen(copy);
    char *out = cool_gen_alloc((int64_t)len + 1);
    if (out) {
        memcpy(out, copy, len + 1);
    }
    free(copy);
    return out;
}

/** Frees the command. A freed command, or a copy of one, is a no op. */
void cool_cmd_free(int64_t h) {
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        return;
    }
    free(c->path);
    for (int i = 0; i < c->nargs; i++) {
        free(c->args[i]);
    }
    free(c->args);
    free(c->argv0);
    for (int i = 0; i < c->nenv; i++) {
        free(c->env[i].key);
        free(c->env[i].val);
    }
    free(c->env);
    free(c->dir);
    free(c->keep);
    free(c->groups);
    free(c);
    cool_ht_drop_locked(&cool_cmd_tab, h);
    cool_cmd_unlock();
}

/* ---- the plan a spawn or an exec builds ---- */

/* What one spawn or exec allocated and opened, released by cool_prep_free. */
typedef struct {
    cool_child_plan plan;
    char **owned;        /* the strings the plan's arrays point at that this spawn made */
    int nowned;
    int capowned;
    int64_t *keep;       /* cmd_keep_fd's descriptors */
    int nkeepfd;
    int *keepv;          /* the plan's sorted keep list: the kept ones and the error pipe */
    int *clearv;         /* the kept ones, which lose close on exec */
    int *flags;          /* cmd_exec: each kept descriptor's flags before the exec */
    int kind[3];         /* each stream's setting after the purpose's overrides */
    int64_t fd[3];
    int pfd[3];          /* the parent's end of each piped stream */
    int cfd[3];          /* the descriptors the child's streams come from, the parent's to close */
    int errpipe[2];
    int64_t err;         /* the OS failure, an errno */
    int64_t stage;
} cool_prep;

/* What a spawn is for: a child to hand back, a child cmd_output drains, or the
   calling process replaced. */
#define COOL_FOR_SPAWN 0
#define COOL_FOR_OUTPUT 1
#define COOL_FOR_EXEC 2

static void cool_prep_init(cool_prep *pr) {
    memset(pr, 0, sizeof *pr);
    for (int t = 0; t < 3; t++) {
        pr->pfd[t] = -1;
        pr->cfd[t] = -1;
        pr->plan.src[t] = -1;
    }
    pr->errpipe[0] = -1;
    pr->errpipe[1] = -1;
}

/* Records a string the plan points at, so cool_prep_free releases it. 0, or -1 out
   of memory with s freed. */
static int cool_prep_own(cool_prep *pr, char *s) {
    if (!s || cool_grow((void **)&pr->owned, &pr->capowned, pr->nowned, sizeof(char *)) != 0) {
        free(s);
        return -1;
    }
    pr->owned[pr->nowned++] = s;
    return 0;
}

/* A malloc'd string of a, b, and c joined. */
static char *cool_join3(const char *a, size_t an, const char *b, const char *c) {
    size_t bn = strlen(b);
    size_t cn = strlen(c);
    char *s = malloc(an + bn + cn + 1);
    if (!s) {
        return NULL;
    }
    memcpy(s, a, an);
    memcpy(s + an, b, bn);
    memcpy(s + an + bn, c, cn + 1);
    return s;
}

/* The value the child's environment gives key: the command's own change when it
   makes one, else this process's, else NULL. */
static const char *cool_prep_env_value(const cool_cmd *c, const char *key) {
    for (int i = 0; i < c->nenv; i++) {
        if (strcmp(c->env[i].key, key) == 0) {
            return c->env[i].val;
        }
    }
    return c->env_cleared ? NULL : getenv(key);
}

/* The candidate paths: the path itself when it holds a '/', else the name joined
   with each entry of the PATH the child will see (the command's own PATH, else
   this process's unless cmd_env_clear dropped it, else the C library's default).
   An empty entry is skipped, where execvp reads it as the current directory, so a
   stray colon in PATH never runs a program out of the directory the child starts
   in. A candidate longer than PATH_MAX is skipped, as execvp does. */
static int cool_prep_cands(cool_prep *pr, const cool_cmd *c) {
    const char *name = c->path;
    if (strchr(name, '/')) {
        char *only = strdup(name);
        pr->plan.cands = malloc(sizeof(char *));
        if (cool_prep_own(pr, only) != 0 || !pr->plan.cands) {
            return -1;
        }
        pr->plan.cands[0] = only;
        pr->plan.ncands = 1;
        return 0;
    }
    const char *path = cool_prep_env_value(c, "PATH");
    char fallback[256];
    if (!path) {
        size_t got = confstr(_CS_PATH, fallback, sizeof fallback);
        path = got > 0 && got <= sizeof fallback ? fallback : "/bin:/usr/bin";
    }
    size_t entries = 1;
    for (const char *s = path; *s; s++) {
        entries += *s == ':';
    }
    pr->plan.cands = calloc(entries, sizeof(char *));
    if (!pr->plan.cands) {
        return -1;
    }
    size_t namelen = strlen(name);
    for (const char *s = path;;) {
        const char *end = strchr(s, ':');
        size_t len = end ? (size_t)(end - s) : strlen(s);
        if (len > 0 && len + 1 + namelen < PATH_MAX) {
            char *cand = cool_join3(s, len, "/", name);
            if (cool_prep_own(pr, cand) != 0) {
                return -1;
            }
            pr->plan.cands[pr->plan.ncands++] = cand;
        }
        if (!end) {
            break;
        }
        s = end + 1;
    }
    return 0;
}

/* argv: argv0 or the path, then each argument, NULL terminated. The strings are
   the command's own, so the plan copies them. */
static int cool_prep_argv(cool_prep *pr, const cool_cmd *c) {
    pr->plan.argv = calloc((size_t)c->nargs + 2, sizeof(char *));
    if (!pr->plan.argv) {
        return -1;
    }
    for (int i = -1; i < c->nargs; i++) {
        const char *src = i < 0 ? (c->argv0 ? c->argv0 : c->path) : c->args[i];
        char *a = strdup(src);
        if (cool_prep_own(pr, a) != 0) {
            return -1;
        }
        pr->plan.argv[i + 1] = a;
    }
    return 0;
}

/* Whether the environment entry e names a key the command changes. */
static int cool_prep_env_changed(const cool_cmd *c, const char *e) {
    const char *eq = strchr(e, '=');
    size_t klen = eq ? (size_t)(eq - e) : strlen(e);
    for (int i = 0; i < c->nenv; i++) {
        if (strlen(c->env[i].key) == klen && memcmp(c->env[i].key, e, klen) == 0) {
            return 1;
        }
    }
    return 0;
}

/* envp: this process's environment unless cleared, less every key the command
   changes, then each key the command sets. A C library setenv racing a spawn is
   outside what the runtime guards; dusk has no setter. */
static int cool_prep_envp(cool_prep *pr, const cool_cmd *c) {
    size_t base = 0;
    if (!c->env_cleared && environ) {
        while (environ[base]) {
            base++;
        }
    }
    pr->plan.envp = calloc(base + (size_t)c->nenv + 1, sizeof(char *));
    if (!pr->plan.envp) {
        return -1;
    }
    size_t at = 0;
    for (size_t i = 0; i < base; i++) {
        if (!cool_prep_env_changed(c, environ[i])) {
            pr->plan.envp[at++] = environ[i];
        }
    }
    for (int i = 0; i < c->nenv; i++) {
        if (!c->env[i].val) {
            continue;
        }
        char *kv = cool_join3(c->env[i].key, strlen(c->env[i].key), "=", c->env[i].val);
        if (cool_prep_own(pr, kv) != 0) {
            return -1;
        }
        pr->plan.envp[at++] = kv;
    }
    return 0;
}

/* Whether this user namespace still allows setgroups(2), read from
   /proc/self/setgroups; a kernel without the file allows it. */
static int cool_prep_setgroups_allowed(void) {
#if defined(__linux__)
    int fd = open("/proc/self/setgroups", O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return 1;
    }
    char buf[16] = { 0 };
    ssize_t got = read(fd, buf, sizeof buf - 1);
    close(fd);
    return got < 5 || memcmp(buf, "allow", 5) == 0;
#else
    return 1;
#endif
}

/* The credentials, the namespaces, the session, and the signals of the plan. */
static void cool_prep_settings(cool_prep *pr, const cool_cmd *c) {
    cool_child_plan *p = &pr->plan;
    p->session = c->session;
    p->has_group = c->has_group;
    p->pgid = c->pgid;
    p->has_ids = c->has_ids;
    p->uid = c->uid;
    p->gid = c->gid;
    p->has_umask = c->has_umask;
    p->umask = c->umask;
    p->unshare_flags = c->unshare_flags;
    p->map_root = c->map_root;
    p->inherit_fds = c->inherit_fds;
#ifdef SIGRTMIN
    p->rtmin = SIGRTMIN;
#else
    p->rtmin = 32;
#endif
    for (int s = 1; s < COOL_CH_NSIG; s++) {
        p->ign[s] = (unsigned char)(c->ign[s] || cool_sig_snapshot_ignored(s));
    }
    if (c->map_root) {
        int n = snprintf(p->uid_map, sizeof p->uid_map, "0 %lu 1", (unsigned long)geteuid());
        p->uid_map_len = n > 0 ? n : 0;
        n = snprintf(p->gid_map, sizeof p->gid_map, "0 %lu 1", (unsigned long)getegid());
        p->gid_map_len = n > 0 ? n : 0;
    }
    if (c->has_groups) {
        p->groups_mode = 1;
    } else if (c->has_ids && geteuid() == 0 && !(c->unshare_flags & CLONE_NEWUSER) && cool_prep_setgroups_allowed()) {
        p->groups_mode = 2;
    }
    struct rlimit rl;
    p->fd_limit = getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY && rl.rlim_cur < (rlim_t)INT_MAX ? (int64_t)rl.rlim_cur : 65536;
}

/* The refusal a command draws for a purpose before anything is built: its
   remembered builder refusal, a conflict between settings, or a setting the purpose
   cannot take. 0 for none; the detail goes to *detail. */
static int64_t cool_prep_refusal(const cool_cmd *c, int purpose, int64_t *detail) {
    *detail = c->err_detail;
    if (c->err_code != 0) {
        return c->err_code;
    }
    *detail = 0;
    if (c->session && c->has_group) {
        return COOL_CMD_SESSION_GROUP;
    }
    if (c->map_root && !(c->unshare_flags & CLONE_NEWUSER)) {
        return COOL_CMD_MAP_ROOT;
    }
    if (purpose == COOL_FOR_OUTPUT && c->stdio_set[0] && c->stdio_kind[0] == COOL_STDIO_PIPE) {
        return COOL_CMD_OUTPUT_STDIN;
    }
    if (purpose != COOL_FOR_EXEC) {
        return 0;
    }
    static const int stream_undo[3] = { COOL_UNDO_STDIN, COOL_UNDO_STDOUT, COOL_UNDO_STDERR };
    for (int t = 2; t >= 0; t--) {
        if (c->stdio_set[t] && c->stdio_kind[t] != COOL_STDIO_INHERIT) {
            *detail = stream_undo[t];
        }
    }
    if (!*detail) {
        *detail = c->dir ? COOL_UNDO_DIR : c->has_ids ? COOL_UNDO_IDS : c->has_groups ? COOL_UNDO_GROUPS
                : c->session ? COOL_UNDO_SESSION : c->has_group ? COOL_UNDO_GROUP : c->has_umask ? COOL_UNDO_UMASK
                : c->unshare_flags ? COOL_UNDO_UNSHARE : c->map_root ? COOL_UNDO_MAP_ROOT : 0;
    }
    return *detail ? COOL_CMD_EXEC_UNDO : 0;
}

/* Builds the plan's strings and settings from the command h names, under the
   command table's lock. COOL_RUN_OK, COOL_RUN_REFUSED with the code and detail, or
   COOL_RUN_OS with ENOENT or ENOMEM. */
static int cool_prep_build(cool_prep *pr, int64_t h, int purpose, int64_t *code, int64_t *detail) {
    if (h < 0) {
        *code = COOL_CMD_NOMEM;
        *detail = 0;
        return COOL_RUN_REFUSED;
    }
    cool_cmd *c = cool_cmd_lock(h);
    if (!c) {
        *code = COOL_CMD_FREED;
        *detail = 0;
        return COOL_RUN_REFUSED;
    }
    *code = cool_prep_refusal(c, purpose, detail);
    if (*code != 0) {
        cool_cmd_unlock();
        return COOL_RUN_REFUSED;
    }
    if (!c->path || c->path[0] == 0) {
        cool_cmd_unlock();
        *code = ENOENT;
        *detail = COOL_STAGE_EXEC;
        return COOL_RUN_OS;
    }
    size_t nk = (size_t)c->nkeep;
    pr->keep = malloc((nk + 1) * sizeof(int64_t));
    pr->keepv = malloc((nk + 1) * sizeof(int));
    pr->clearv = malloc((nk + 1) * sizeof(int));
    pr->flags = malloc((nk + 1) * sizeof(int));
    int bad = !pr->keep || !pr->keepv || !pr->clearv || !pr->flags;
    for (int i = 0; i < c->nkeep && !bad; i++) {
        pr->keep[pr->nkeepfd++] = c->keep[i];
    }
    for (int t = 0; t < 3; t++) {
        pr->kind[t] = c->stdio_kind[t];
        pr->fd[t] = c->stdio_fd[t];
    }
    if (purpose == COOL_FOR_OUTPUT) {
        pr->kind[0] = c->stdio_set[0] ? c->stdio_kind[0] : COOL_STDIO_NULL;
        pr->kind[1] = COOL_STDIO_PIPE;
        pr->kind[2] = COOL_STDIO_PIPE;
    }
    if (!bad && c->has_groups && c->ngroups > 0) {
        pr->plan.groups = malloc((size_t)c->ngroups * sizeof(gid_t));
        bad = !pr->plan.groups;
        if (!bad) {
            memcpy(pr->plan.groups, c->groups, (size_t)c->ngroups * sizeof(gid_t));
        }
    }
    pr->plan.ngroups = c->ngroups;
    if (!bad) {
        bad = cool_prep_cands(pr, c) != 0 || cool_prep_argv(pr, c) != 0 || cool_prep_envp(pr, c) != 0;
    }
    if (!bad && c->dir) {
        char *d = strdup(c->dir);
        bad = cool_prep_own(pr, d) != 0;
        pr->plan.dir = bad ? NULL : d;
    }
    if (!bad) {
        cool_prep_settings(pr, c);
    }
    cool_cmd_unlock();
    *code = ENOMEM;
    *detail = COOL_STAGE_FORK;
    return bad ? COOL_RUN_OS : COOL_RUN_OK;
}

/* Closes a descriptor the prep owns and forgets it. */
static void cool_prep_close(int *fd) {
    if (*fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}

/* Releases everything a prep holds: its descriptors and its memory. */
static void cool_prep_free(cool_prep *pr) {
    for (int t = 0; t < 3; t++) {
        cool_prep_close(&pr->pfd[t]);
        cool_prep_close(&pr->cfd[t]);
    }
    cool_prep_close(&pr->errpipe[0]);
    cool_prep_close(&pr->errpipe[1]);
    for (int i = 0; i < pr->nowned; i++) {
        free(pr->owned[i]);
    }
    free(pr->owned);
    free(pr->plan.cands);
    free(pr->plan.argv);
    free(pr->plan.envp);
    free(pr->plan.groups);
    free(pr->keep);
    free(pr->keepv);
    free(pr->clearv);
    free(pr->flags);
    pr->owned = NULL;
    pr->nowned = 0;
    pr->plan.cands = NULL;
    pr->plan.argv = NULL;
    pr->plan.envp = NULL;
    pr->plan.groups = NULL;
    pr->keep = NULL;
    pr->keepv = NULL;
    pr->clearv = NULL;
    pr->flags = NULL;
}

/* Moves a descriptor that landed on 0, 1, or 2 to the first number above them,
   close on exec, so a program started with a standard stream closed never has a
   pipe or the error pipe on that number, where the child's dup2 onto it would
   clobber it. -1 with errno when the move fails, the original closed either way. */
static int cool_proc_lift(int fd) {
    if (fd < 0 || fd > 2) {
        return fd;
    }
    int moved = fcntl(fd, F_DUPFD_CLOEXEC, 3);
    int saved = errno;
    close(fd);
    errno = saved;
    return moved;
}

/* A close on exec pipe with both ends at 3 or above. 0, or -1 with errno, both ends
   closed. heap_report.h opens the report signal's pipe with it as well. */
int cool_proc_pipe(int p[2]) {
#if defined(__APPLE__)
    /* macOS has no pipe2; the gap before FD_CLOEXEC is written untested */
    if (pipe(p) != 0) {
        return -1;
    }
    fcntl(p[0], F_SETFD, FD_CLOEXEC);
    fcntl(p[1], F_SETFD, FD_CLOEXEC);
#else
    if (pipe2(p, O_CLOEXEC) != 0) {
        return -1;
    }
#endif
    p[0] = cool_proc_lift(p[0]);
    p[1] = cool_proc_lift(p[1]);
    if (p[0] < 0 || p[1] < 0) {
        int saved = errno;
        if (p[0] >= 0) {
            close(p[0]);
        }
        if (p[1] >= 0) {
            close(p[1]);
        }
        p[0] = p[1] = -1;
        errno = saved;
        return -1;
    }
    return 0;
}

/* Whether fd is an open descriptor. */
static int cool_proc_fd_open(int64_t fd) {
    return fd >= 0 && fd <= INT_MAX && fcntl((int)fd, F_GETFD) >= 0;
}

/* Opens what one standard stream needs: a pipe, the null device, or a copy above 2
   of a descriptor that would otherwise be clobbered. 0, or -1 with errno. */
static int cool_prep_stream(cool_prep *pr, int t) {
    if (pr->kind[t] == COOL_STDIO_PIPE) {
        int p[2];
        if (cool_proc_pipe(p) != 0) {
            return -1;
        }
        pr->pfd[t] = t == 0 ? p[1] : p[0];
        pr->cfd[t] = t == 0 ? p[0] : p[1];
    } else if (pr->kind[t] == COOL_STDIO_NULL) {
        pr->cfd[t] = cool_proc_lift(open("/dev/null", O_RDWR | O_CLOEXEC));
        if (pr->cfd[t] < 0) {
            return -1;
        }
    } else if (pr->kind[t] == COOL_STDIO_FD) {
        int fd = (int)pr->fd[t];
        if (fd == t) {
            pr->plan.src[t] = t;
            return 0;
        }
        /* A source below 3 that is not its own target could be overwritten by an
           earlier dup2 in the child, so the child takes a copy from above 2 */
        pr->cfd[t] = fd < 3 ? fcntl(fd, F_DUPFD_CLOEXEC, 3) : -1;
        if (fd < 3 && pr->cfd[t] < 0) {
            return -1;
        }
        pr->plan.src[t] = fd < 3 ? pr->cfd[t] : fd;
        return 0;
    } else {
        return 0;
    }
    pr->plan.src[t] = pr->cfd[t];
    return 0;
}

/* Sorts n ints ascending, in place; the lists here are short. */
static void cool_sort_ints(int *v, int n) {
    for (int i = 1; i < n; i++) {
        int x = v[i];
        int j = i - 1;
        for (; j >= 0 && v[j] > x; j--) {
            v[j + 1] = v[j];
        }
        v[j + 1] = x;
    }
}

/* Opens the descriptors a spawn needs and lays out the plan's descriptor steps:
   every stream and kept descriptor validated first, before anything opens, so no
   descriptor the core opens can be mistaken for one the program named; then the
   pipes, the null device, and the error pipe, each close on exec and above 2.
   0, or -1 with pr->err and pr->stage set. */
static int cool_prep_fds(cool_prep *pr, int with_errpipe) {
    pr->stage = COOL_STAGE_DESCRIPTORS;
    for (int t = 0; t < 3; t++) {
        if (pr->kind[t] == COOL_STDIO_FD && !cool_proc_fd_open(pr->fd[t])) {
            pr->err = EBADF;
            return -1;
        }
    }
    for (int i = 0; i < pr->nkeepfd; i++) {
        if (!cool_proc_fd_open(pr->keep[i])) {
            pr->err = EBADF;
            return -1;
        }
    }
    for (int t = 0; t < 3; t++) {
        if (cool_prep_stream(pr, t) != 0) {
            pr->err = errno;
            return -1;
        }
    }
    if (with_errpipe && cool_proc_pipe(pr->errpipe) != 0) {
        pr->err = errno;
        return -1;
    }
    /* A kept descriptor another thread closed after the check above may now be one
       the core opened; keeping the error pipe's write end would hold the spawn's
       read open for the program's whole life, so it is refused */
    for (int i = 0; i < pr->nkeepfd; i++) {
        int64_t k = pr->keep[i];
        int clash = k == pr->errpipe[0] || k == pr->errpipe[1];
        for (int t = 0; t < 3; t++) {
            clash |= k == pr->pfd[t] || k == pr->cfd[t];
        }
        if (clash) {
            pr->err = EBADF;
            return -1;
        }
    }
    int n = 0;
    for (int i = 0; i < pr->nkeepfd; i++) {
        pr->keepv[n++] = (int)pr->keep[i];
        pr->clearv[i] = (int)pr->keep[i];
    }
    if (with_errpipe) {
        pr->keepv[n++] = pr->errpipe[1];
    }
    cool_sort_ints(pr->keepv, n);
    int u = 0;
    for (int i = 0; i < n; i++) {
        if (u == 0 || pr->keepv[u - 1] != pr->keepv[i]) {
            pr->keepv[u++] = pr->keepv[i];
        }
    }
    pr->plan.keep = pr->keepv;
    pr->plan.nkeep = u;
    pr->plan.clear = pr->clearv;
    pr->plan.nclear = pr->nkeepfd;
    pr->plan.errfd = pr->errpipe[1];
    return 0;
}

/* ---- the child table ---- */

/* Fills the three words a wait answers: the state, its value, and the core flag. */
static void cool_child_fill(int64_t *out3, int kind, int value, int core) {
    out3[0] = kind;
    out3[1] = value;
    out3[2] = core;
}

/* Records an exit on the entry. */
static void cool_child_record(cool_child_entry *e, int kind, int value, int core) {
    e->reaped = 1;
    e->st_kind = kind;
    e->st_value = value;
    e->st_core = core;
}

/* Drops the entry h names once it is closed, its status recorded or lost, and no
   wait is blocked on it, closing its exit descriptor. */
static void cool_child_settle_locked(int64_t h) {
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, h);
    if (!e || !e->closed || e->users > 0 || (!e->reaped && !e->lost)) {
        return;
    }
    if (e->xfd >= 0) {
        close(e->xfd);
    }
    cool_ht_drop_locked(&cool_child_tab, h);
}

/* One waitid(2) on the entry's process, by its pidfd where the kernel takes one,
   else by pid. */
static int cool_child_waitid(const cool_child_entry *e, siginfo_t *info, int flags) {
    for (;;) {
        int r;
        int by_fd = e->is_pidfd && __atomic_load_n(&cool_pidfd_waitid, __ATOMIC_RELAXED);
        if (by_fd) {
            r = waitid((idtype_t)COOL_P_PIDFD, (id_t)e->xfd, info, flags);
        } else {
            r = waitid(P_PID, (id_t)e->pid, info, flags);
        }
        if (r == 0 || errno != EINTR) {
            if (r != 0 && by_fd && errno == EINVAL) {
                __atomic_store_n(&cool_pidfd_waitid, 0, __ATOMIC_RELAXED);
                continue;
            }
            return r;
        }
    }
}

/* Takes the entry's next state without waiting, under the table lock: an exit is
   recorded, a stop or continue (any_state) only answered. 1 with out3 filled, 0
   when nothing changed, -2 for a status taken outside the runtime, or an errno. */
static int cool_child_take_locked(cool_child_entry *e, int any_state, int64_t *out3) {
    siginfo_t info;
    memset(&info, 0, sizeof info);
    int flags = WNOHANG | WEXITED | (any_state ? WSTOPPED | WCONTINUED : 0);
    if (cool_child_waitid(e, &info, flags) != 0) {
        if (errno == ECHILD) {
            e->lost = 1;
            return -2;
        }
        return errno;
    }
    if (info.si_pid == 0) {
        return 0;
    }
    switch (info.si_code) {
    case CLD_EXITED:
        cool_child_record(e, COOL_ST_EXITED, info.si_status, 0);
        break;
    case CLD_KILLED:
    case CLD_DUMPED:
        cool_child_record(e, COOL_ST_SIGNALED, info.si_status, info.si_code == CLD_DUMPED);
        break;
    case CLD_CONTINUED:
        cool_child_fill(out3, COOL_ST_CONTINUED, SIGCONT, 0);
        return 1;
    default:
        cool_child_fill(out3, COOL_ST_STOPPED, info.si_status, 0);
        return 1;
    }
    cool_child_fill(out3, e->st_kind, e->st_value, e->st_core);
    return 1;
}

#ifndef COOL_LIB_BUILD
/* Records a status waitpid(2) answered on the entry. */
static void cool_child_record_status(cool_child_entry *e, int st) {
    if (WIFEXITED(st)) {
        cool_child_record(e, COOL_ST_EXITED, WEXITSTATUS(st), 0);
    } else if (WIFSIGNALED(st)) {
        cool_child_record(e, COOL_ST_SIGNALED, WTERMSIG(st), WCOREDUMP(st) != 0);
    }
}
#endif

/* Reaps every forgotten entry whose process has exited and drops each one that is
   done, under the table lock. */
static void cool_child_sweep_locked(void) {
    uint32_t n = cool_ht_slots_locked(&cool_child_tab);
    for (uint32_t i = 0; i < n; i++) {
        int64_t h = cool_ht_handle_at_locked(&cool_child_tab, i);
        cool_child_entry *e = h ? cool_ht_get_locked(&cool_child_tab, h) : NULL;
        if (!e || !e->closed) {
            continue;
        }
        if (!e->reaped && !e->lost) {
            int64_t ignored[3];
            cool_child_take_locked(e, 0, ignored);
        }
        cool_child_settle_locked(h);
    }
}

#ifndef COOL_LIB_BUILD
/* The handle of the newest entry naming pid whose status is still open, or 0. An
   older entry can name the same pid only when its own status was taken outside the
   runtime, so the newest one is the process the pid now names. */
static int64_t cool_child_find_locked(pid_t pid) {
    int64_t best = 0;
    uint64_t seq = 0;
    uint32_t n = cool_ht_slots_locked(&cool_child_tab);
    for (uint32_t i = 0; i < n; i++) {
        int64_t h = cool_ht_handle_at_locked(&cool_child_tab, i);
        cool_child_entry *e = h ? cool_ht_get_locked(&cool_child_tab, h) : NULL;
        if (e && e->pid == pid && !e->reaped && !e->lost && e->seq >= seq) {
            best = h;
            seq = e->seq;
        }
    }
    return best;
}
#endif

/* Waits for the process to change state with the table unlocked, reaping nothing:
   an exit (mode 0) through the pidfd's readability or waitid with WNOWAIT, any
   state (mode 2) through waitid with WNOWAIT. 0, or an errno; ECHILD answers 0,
   since the locked take decides what it means. */
static int cool_child_block(pid_t pid, int xfd, int is_pidfd, int64_t mode) {
    if (mode == 0 && xfd >= 0) {
        struct pollfd pf;
        pf.fd = xfd;
        pf.events = POLLIN;
        pf.revents = 0;
        while (poll(&pf, 1, -1) < 0) {
            if (errno != EINTR) {
                return errno;
            }
        }
        return 0;
    }
    cool_child_entry probe;
    memset(&probe, 0, sizeof probe);
    probe.pid = pid;
    probe.xfd = xfd;
    probe.is_pidfd = is_pidfd;
    siginfo_t info;
    int flags = WNOWAIT | WEXITED | (mode == 2 ? WSTOPPED | WCONTINUED : 0);
    if (cool_child_waitid(&probe, &info, flags) != 0 && errno != ECHILD) {
        return errno;
    }
    return 0;
}

/** Waits on a child: mode 0 for its exit, 1 for its exit without waiting, 2 for its
 *  exit, a stop, or a continue. 0 with the three words written (the state, the exit
 *  code or signal number, the core flag), -3 for a closed handle, -2 for a status
 *  taken outside the runtime, or an errno. A recorded exit answers again on every
 *  later wait. */
int64_t cool_child_wait(int64_t child, int64_t mode, int64_t *out3) {
    cool_ht_lock(&cool_child_tab);
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, child);
    if (!e || e->closed) {
        cool_ht_unlock(&cool_child_tab);
        return -3;
    }
    for (;;) {
        int r = e->reaped ? 1 : e->lost ? -2 : cool_child_take_locked(e, mode == 2, out3);
        if (r == 1 && e->reaped) {
            cool_child_fill(out3, e->st_kind, e->st_value, e->st_core);
        }
        if (r == 0 && mode == 1) {
            cool_child_fill(out3, COOL_ST_RUNNING, 0, 0);
        }
        if (r != 0 || mode == 1) {
            cool_ht_unlock(&cool_child_tab);
            return r == 1 ? 0 : r;
        }
        pid_t pid = e->pid;
        int xfd = e->xfd;
        int is_pidfd = e->is_pidfd;
        e->users++;
        cool_ht_unlock(&cool_child_tab);
        int err = cool_child_block(pid, xfd, is_pidfd, mode);
        cool_ht_lock(&cool_child_tab);
        /* users above 0 kept the entry in the table; the lookup only refreshes the
           pointer, which a spawn's add may have moved */
        e = cool_ht_get_locked(&cool_child_tab, child);
        if (!e) {
            cool_ht_unlock(&cool_child_tab);
            return -3;
        }
        e->users--;
        if (e->closed) {
            cool_child_settle_locked(child);
            cool_ht_unlock(&cool_child_tab);
            return -3;
        }
        if (err != 0) {
            cool_ht_unlock(&cool_child_tab);
            return err;
        }
    }
}

/** Sends the signal numbered number to a child: through its pidfd, which names the
 *  process and never a reused number, else with kill(2) while its exit is not
 *  reaped, so the pid is still its own. 0, -3 for a closed handle, -4 for no signal
 *  number, -5 for the C library's pair, or an errno, ESRCH once it is reaped. */
int64_t cool_child_kill(int64_t child, int64_t number) {
    if (number < 1 || number > cool_proc_sig_max()) {
        return -4;
    }
    if (cool_proc_sig_reserved(number)) {
        return -5;
    }
    cool_ht_lock(&cool_child_tab);
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, child);
    if (!e || e->closed) {
        cool_ht_unlock(&cool_child_tab);
        return -3;
    }
    int err = ESRCH;
    if (!e->reaped && !e->lost) {
        err = ENOSYS;
#if defined(__linux__)
        if (e->is_pidfd) {
            err = syscall(SYS_pidfd_send_signal, e->xfd, (int)number, NULL, 0) == 0 ? 0 : errno;
        }
#endif
        /* The pid fallback names one process only: a pid of 0 or below would be a
           group or every process this one may signal */
        if (err == ENOSYS) {
            err = e->pid <= 0 ? ESRCH : kill(e->pid, (int)number) == 0 ? 0 : errno;
        }
    }
    cool_ht_unlock(&cool_child_tab);
    return err;
}

/** A child's descriptor, borrowed until the matching close: which 0 to 2 the
 *  parent's end of the piped stdin, stdout, stderr, 3 the exit descriptor. -1 when
 *  absent or closed, -3 for a closed handle. */
int64_t cool_child_fd(int64_t child, int64_t which) {
    cool_ht_lock(&cool_child_tab);
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, child);
    int64_t fd = -3;
    if (e && !e->closed) {
        fd = which >= 0 && which < 3 ? e->fds[which] : which == 3 ? e->xfd : -1;
    }
    cool_ht_unlock(&cool_child_tab);
    return fd;
}

/** Closes the parent's end of one piped stream, which 0 to 2; a second close is a
 *  no op. */
void cool_child_close_end(int64_t child, int64_t which) {
    cool_ht_lock(&cool_child_tab);
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, child);
    if (e && !e->closed && which >= 0 && which < 3 && e->fds[which] >= 0) {
        if (cool_reactor_unwatch) {
            cool_reactor_unwatch(e->fds[which]);
        }
        close(e->fds[which]);
        e->fds[which] = -1;
    }
    cool_ht_unlock(&cool_child_tab);
}

/** A child's pid, or -1 for a closed handle. */
int64_t cool_child_pid(int64_t child) {
    cool_ht_lock(&cool_child_tab);
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, child);
    int64_t pid = e && !e->closed ? e->pid : -1;
    cool_ht_unlock(&cool_child_tab);
    return pid;
}

/** Closes a child's handle: its piped ends at once, its exit descriptor and entry
 *  once its status is recorded. A child not yet reaped is forgotten, and a later
 *  spawn's or reap_orphans' sweep reaps it. A watch armed on any of its
 *  descriptors is removed first, so an await on one wakes with an error rather
 *  than waiting on a descriptor the handle no longer offers. A closed handle, or a
 *  copy of one, is a no op. The reactor's mutex nests inside the table's here and
 *  the reactor never takes the table's, so the order is one way. */
void cool_child_close(int64_t child) {
    cool_ht_lock(&cool_child_tab);
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, child);
    if (!e || e->closed) {
        cool_ht_unlock(&cool_child_tab);
        return;
    }
    if (e->xfd >= 0 && cool_reactor_unwatch) {
        cool_reactor_unwatch(e->xfd);
    }
    for (int w = 0; w < 3; w++) {
        if (e->fds[w] >= 0) {
            if (cool_reactor_unwatch) {
                cool_reactor_unwatch(e->fds[w]);
            }
            close(e->fds[w]);
            e->fds[w] = -1;
        }
    }
    e->closed = 1;
    if (!e->reaped && !e->lost) {
        int64_t ignored[3];
        cool_child_take_locked(e, 0, ignored);
    }
    cool_child_settle_locked(child);
    cool_ht_unlock(&cool_child_tab);
}

#ifdef COOL_LIB_BUILD
/* Records the exit of every open entry whose process has exited, each by its own
   pidfd or pid, under the table lock. */
static void cool_child_take_open_locked(void) {
    uint32_t n = cool_ht_slots_locked(&cool_child_tab);
    for (uint32_t i = 0; i < n; i++) {
        int64_t h = cool_ht_handle_at_locked(&cool_child_tab, i);
        cool_child_entry *e = h ? cool_ht_get_locked(&cool_child_tab, h) : NULL;
        if (e && !e->closed && !e->reaped && !e->lost) {
            int64_t ignored[3];
            cool_child_take_locked(e, 0, ignored);
        }
    }
}
#endif

/** Reaps every child that has exited: a child the runtime started gets its status
 *  recorded for its handle, and any other, an orphan reparented here or a child a C
 *  library started, is reaped and counted. Answers the count of the others. In a
 *  library build the host's children are the host's, so only the runtime's own are
 *  reaped, each by its own pidfd or pid, and the answer is 0. */
int64_t cool_reap_orphans(void) {
    cool_ht_lock(&cool_child_tab);
    cool_child_sweep_locked();
#ifdef COOL_LIB_BUILD
    cool_child_take_open_locked();
    cool_ht_unlock(&cool_child_tab);
    return 0;
#else
    int64_t orphans = 0;
    for (;;) {
        int st = 0;
        pid_t p = waitpid(-1, &st, WNOHANG);
        if (p < 0 && errno == EINTR) {
            continue;
        }
        if (p <= 0) {
            break;
        }
        int64_t h = cool_child_find_locked(p);
        cool_child_entry *e = h ? cool_ht_get_locked(&cool_child_tab, h) : NULL;
        if (!e) {
            orphans++;
            continue;
        }
        cool_child_record_status(e, st);
        cool_child_settle_locked(h);
    }
    cool_ht_unlock(&cool_child_tab);
    return orphans;
#endif
}

/* ---- spawn ---- */

/* The exit descriptor of a new child: a pidfd on Linux 5.3 and later, a kqueue
   watching for its exit on the BSDs and macOS (untested), or -1 without one.
   *is_pidfd is set only once a pidfd is open at 3 or above. *fatal is the errno
   of a pidfd that could not be opened on a kernel that has them, out of
   descriptors say, which the spawn must fail with: a child kept without its pidfd
   would be signalled and waited for by its number. A kernel with no pidfd_open
   answers ENOSYS, and a seccomp profile that predates it EPERM, and there every
   child goes without one, so neither is fatal. */
static int cool_child_exit_fd(pid_t pid, int *is_pidfd, int *fatal) {
    *is_pidfd = 0;
    *fatal = 0;
#if defined(__linux__)
    int fd = (int)syscall(SYS_pidfd_open, pid, 0);
    if (fd < 0) {
        *fatal = errno == ENOSYS || errno == EPERM ? 0 : errno;
        return -1;
    }
    fd = cool_proc_lift(fd);
    if (fd < 0) {
        *fatal = errno;
        return -1;
    }
    *is_pidfd = 1;
    return fd;
#elif defined(COOL_PROC_KQUEUE)
    int kq = kqueue();
    if (kq < 0) {
        return -1;
    }
    fcntl(kq, F_SETFD, FD_CLOEXEC);
    struct kevent ev;
    EV_SET(&ev, (uintptr_t)pid, EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, NULL);
    if (kevent(kq, &ev, 1, NULL, 0, NULL) != 0) {
        close(kq);
        return -1;
    }
    return cool_proc_lift(kq);
#else
    (void)pid;
    return -1;
#endif
}

/* Reads the error pipe until every write end is closed. 0 when the exec happened,
   else the errno and stage the child reported. */
static int cool_spawn_read_report(int fd, int64_t *stage) {
    cool_child_report rep;
    size_t got = 0;
    while (got < sizeof rep) {
        ssize_t n = read(fd, (char *)&rep + got, sizeof rep - got);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        got += (size_t)n;
    }
    if (got == 0) {
        return 0;
    }
    *stage = got == sizeof rep ? rep.stage : COOL_STAGE_EXEC;
    return got == sizeof rep && rep.err > 0 ? rep.err : EIO;
}

/* Forks the child of a built prep, under the table lock with every signal
   blocked, and records it. The handle, or 0 with pr->err and pr->stage set. */
static int64_t cool_spawn_fork(cool_prep *pr) {
    fflush(stdout);
    sigset_t all;
    sigset_t old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    cool_ht_lock(&cool_child_tab);
    cool_child_sweep_locked();
    int64_t h = 0;
    if (cool_child_tab.free_head == 0 && cool_ht_grow_locked(&cool_child_tab) != 0) {
        pr->err = ENOMEM;
        pr->stage = COOL_STAGE_FORK;
    } else {
        pid_t pid = fork();
        if (pid == 0) {
            cool_child_run(&pr->plan);
        }
        if (pid < 0) {
            pr->err = errno;
            pr->stage = COOL_STAGE_FORK;
        } else {
            cool_child_entry e;
            memset(&e, 0, sizeof e);
            e.pid = pid;
            e.seq = ++cool_child_seq;
            int fatal = 0;
            e.xfd = cool_child_exit_fd(pid, &e.is_pidfd, &fatal);
            if (fatal != 0) {
                /* Killed and reaped here, under the lock, so no child runs without the
                   descriptor its kills and waits rely on */
                kill(pid, SIGKILL);
                int st = 0;
                while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {
                }
                pr->err = fatal;
                pr->stage = COOL_STAGE_FORK;
                cool_ht_unlock(&cool_child_tab);
                pthread_sigmask(SIG_SETMASK, &old, NULL);
                return 0;
            }
            for (int t = 0; t < 3; t++) {
                e.fds[t] = pr->pfd[t];
                pr->pfd[t] = -1;
            }
            h = cool_ht_add_locked(&cool_child_tab, &e);
            if (pr->plan.has_group) {
                /* The child sets its group too; whichever runs first wins, so the group
                   exists by the time cmd_spawn returns */
                setpgid(pid, pr->plan.pgid == 0 ? pid : (pid_t)pr->plan.pgid);
            }
        }
    }
    cool_ht_unlock(&cool_child_tab);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    return h;
}

/* Waits for a child that will not be handed out and drops its entry; one the wait
   could not reap stays forgotten for a later sweep. */
static void cool_spawn_discard(int64_t h) {
    int64_t st[3];
    cool_child_wait(h, 0, st);
    cool_child_close(h);
}

/* Spawns the child a built prep describes. The handle, or 0 with pr->err and
   pr->stage set and every descriptor released. */
static int64_t cool_spawn_prep(cool_prep *pr) {
    if (cool_prep_fds(pr, 1) != 0) {
        return 0;
    }
    int64_t h = cool_spawn_fork(pr);
    for (int t = 0; t < 3; t++) {
        cool_prep_close(&pr->cfd[t]);
    }
    cool_prep_close(&pr->errpipe[1]);
    if (h == 0) {
        return 0;
    }
    int err = cool_spawn_read_report(pr->errpipe[0], &pr->stage);
    cool_prep_close(&pr->errpipe[0]);
    if (err != 0) {
        pr->err = err;
        cool_spawn_discard(h);
        return 0;
    }
    return h;
}

/* Builds and spawns for a purpose. COOL_RUN_OK with the handle in out3[0], else the
   kind with out3[1] and out3[2] the errno and stage or the code and detail. */
static int64_t cool_spawn_for(int64_t h, int purpose, int64_t *out3) {
    cool_prep pr;
    cool_prep_init(&pr);
    out3[0] = 0;
    int kind = cool_prep_build(&pr, h, purpose, &out3[1], &out3[2]);
    if (kind == COOL_RUN_OK) {
        out3[0] = cool_spawn_prep(&pr);
        if (out3[0] == 0) {
            kind = COOL_RUN_OS;
            out3[1] = pr.err;
            out3[2] = pr.stage;
        }
    }
    cool_prep_free(&pr);
    return kind;
}

/** Starts the command as a child. 0 with the child's handle in out3[0]; 1 with an
 *  errno in out3[1] and the stage it failed at in out3[2]; 2 with a refusal code in
 *  out3[1] and its detail in out3[2]. */
int64_t cool_cmd_spawn(int64_t h, int64_t *out3) {
    return cool_spawn_for(h, COOL_FOR_SPAWN, out3);
}

/* ---- the shell: std.os's run, std.process's streams ---- */

/* run holds SIGINT and SIGQUIT ignored while its command runs, the rule POSIX
   system(3) keeps, so a terminal's interrupt ends the command and not the program
   waiting on it. The first of several concurrent runs saves each action and sets it
   ignored, the last puts it back. A signal signal_block claimed is left alone:
   setting a blocked signal ignored throws away an instance already pending, and a
   blocked signal cannot cut into the wait anyway. */
static pthread_mutex_t cool_shell_mu = PTHREAD_MUTEX_INITIALIZER;
static int cool_shell_runs = 0;
static const int cool_shell_held_sig[2] = { SIGINT, SIGQUIT };
static struct sigaction cool_shell_saved[2];
static unsigned char cool_shell_is_held[2];

static void cool_shell_hold(void) {
    pthread_mutex_lock(&cool_shell_mu);
    if (cool_shell_runs++ == 0) {
        for (int i = 0; i < 2; i++) {
            cool_shell_is_held[i] = 0;
            if (cool_sig_is_claimed(cool_shell_held_sig[i])) {
                continue;
            }
            struct sigaction ign;
            memset(&ign, 0, sizeof ign);
            ign.sa_handler = SIG_IGN;
            sigemptyset(&ign.sa_mask);
            cool_shell_is_held[i] = sigaction(cool_shell_held_sig[i], &ign, &cool_shell_saved[i]) == 0;
        }
    }
    pthread_mutex_unlock(&cool_shell_mu);
}

static void cool_shell_release(void) {
    pthread_mutex_lock(&cool_shell_mu);
    if (--cool_shell_runs == 0) {
        for (int i = 0; i < 2; i++) {
            if (cool_shell_is_held[i]) {
                sigaction(cool_shell_held_sig[i], &cool_shell_saved[i], NULL);
                cool_shell_is_held[i] = 0;
            }
        }
    }
    pthread_mutex_unlock(&cool_shell_mu);
}

/* Spawns /bin/sh -c cmd: argv0 sh, this program's environment and directory, its
   standard streams but stdout piped when pipe_out is set, and every descriptor this
   program holds open across exec, as system(3) and popen(3) hand them on. 0 with
   the child in out3[0], else the std.command kind with out3[1] and out3[2]. */
static int64_t cool_shell_spawn(const char *cmd, int64_t n, int pipe_out, int64_t *out3) {
    int64_t h = cool_cmd_new_n("/bin/sh", 7);
    if (h < 0) {
        out3[0] = 0;
        out3[1] = ENOMEM;
        out3[2] = COOL_STAGE_FORK;
        return COOL_RUN_OS;
    }
    cool_cmd_argv0_n(h, "sh", 2);
    cool_cmd_arg_n(h, "-c", 2);
    cool_cmd_arg_n(h, cmd, n);
    if (pipe_out) {
        cool_cmd_stdio(h, 1, COOL_STDIO_PIPE, -1);
    }
    cool_cmd *c = cool_cmd_lock(h);
    if (c) {
        c->inherit_fds = 1;
        cool_cmd_unlock();
    }
    int64_t kind = cool_spawn_for(h, COOL_FOR_SPAWN, out3);
    cool_cmd_free(h);
    return kind;
}

/* The wait status word system(3) and pclose(3) answer, rebuilt from a wait's three
   words: the exit code shifted up a byte, or the signal with the core flag at bit 7.
   -1 with errno for a wait that failed: ECHILD for a status taken outside the
   runtime, else the wait's own errno. */
static int64_t cool_shell_word(int64_t r, const int64_t *st) {
    if (r != 0) {
        errno = r == -2 ? ECHILD : r > 0 ? (int)r : EBADF;
        return -1;
    }
    if (st[0] == COOL_ST_EXITED) {
        return (st[1] & 255) << 8;
    }
    return (st[1] & 127) | (st[2] ? 128 : 0);
}

/* Waits for a shell child and drops its entry, answering the status word. */
static int64_t cool_shell_reap(int64_t child) {
    int64_t st[3] = { 0, 0, 0 };
    int64_t r = cool_child_wait(child, 0, st);
    cool_child_close(child);
    return cool_shell_word(r, st);
}

/** std.os's run: cmd, n bytes, through /bin/sh -c on the spawn core, waited for
 *  with SIGINT and SIGQUIT held ignored. The raw wait status word; 127 << 8 for a
 *  command holding a NUL, which starts nothing, and for a /bin/sh that cannot be
 *  started, as a shell that is not found exits; -1 with errno when no child could
 *  be made. */
int64_t cool_os_system_n(const char *cmd, int64_t n) {
    if (n < 0 || (n > 0 && memchr(cmd, 0, (size_t)n) != NULL)) {
        return 127 << 8;
    }
    cool_shell_hold();
    int64_t out3[3];
    int64_t kind = cool_shell_spawn(cmd, n, 0, out3);
    int64_t word;
    if (kind == COOL_RUN_OK) {
        word = cool_shell_reap(out3[0]);
    } else if (kind == COOL_RUN_OS && out3[2] == COOL_STAGE_EXEC) {
        word = 127 << 8;
    } else {
        errno = kind == COOL_RUN_OS && out3[1] > 0 ? (int)out3[1] : ENOMEM;
        word = -1;
    }
    int saved = errno;
    cool_shell_release();
    errno = saved;
    return word;
}

/* An open stream of std.process: the read end of the shell's stdout and the child. */
typedef struct {
    FILE *fp;
    int64_t child;
    int64_t word;   /* the status a stream with no child closes with */
    int users;      /* reads in flight with the table unlocked */
    int closing;    /* a close is waiting for the reads to finish */
} cool_stream_entry;

static cool_htab cool_stream_tab = COOL_HTAB_INIT(cool_stream_entry);
/* Signalled under the stream table's mutex when a read in flight finishes */
static pthread_cond_t cool_stream_cv = PTHREAD_COND_INITIALIZER;

/* Takes the read end of a child's piped stdout out of its entry, so the stream owns
   it. -1 when absent. */
static int cool_shell_take_stdout(int64_t child) {
    cool_ht_lock(&cool_child_tab);
    cool_child_entry *e = cool_ht_get_locked(&cool_child_tab, child);
    int fd = -1;
    if (e && !e->closed) {
        fd = e->fds[1];
        e->fds[1] = -1;
    }
    cool_ht_unlock(&cool_child_tab);
    return fd;
}

/* Records an open stream: the FILE, its child or 0, and the status a stream with no
   child closes with. 0 with the handle in *out_handle, or -1 with errno, the FILE
   closed and the child reaped. */
static int64_t cool_stream_add(FILE *fp, int64_t child, int64_t word, int64_t *out_handle) {
    if (!fp) {
        return -1;
    }
    cool_stream_entry s = { fp, child, word, 0, 0 };
    cool_ht_lock(&cool_stream_tab);
    int64_t h = cool_ht_add_locked(&cool_stream_tab, &s);
    cool_ht_unlock(&cool_stream_tab);
    if (h == 0) {
        fclose(fp);
        if (child != 0) {
            cool_shell_reap(child);
        }
        errno = ENOMEM;
        return -1;
    }
    *out_handle = h;
    return 0;
}

/** std.process's proc_open: cmd, n bytes, through /bin/sh -c on the spawn core with
 *  its stdout piped back, the read end close on exec. 0 with the stream's handle in
 *  *out_handle, or -1 with errno: EINVAL for a command holding a NUL, which starts
 *  nothing, the spawn's errno otherwise. A /bin/sh that cannot be started gives a
 *  stream that ends at once and closes with 127 << 8, as popen(3)'s does. */
int64_t cool_popen_n(const char *cmd, int64_t n, int64_t *out_handle) {
    *out_handle = 0;
    if (n < 0 || (n > 0 && memchr(cmd, 0, (size_t)n) != NULL)) {
        errno = EINVAL;
        return -1;
    }
    int64_t out3[3];
    int64_t kind = cool_shell_spawn(cmd, n, 1, out3);
    if (kind == COOL_RUN_OS && out3[2] == COOL_STAGE_EXEC) {
        return cool_stream_add(fopen("/dev/null", "re"), 0, 127 << 8, out_handle);
    }
    if (kind != COOL_RUN_OK) {
        errno = kind == COOL_RUN_OS && out3[1] > 0 ? (int)out3[1] : ENOMEM;
        return -1;
    }
    int64_t child = out3[0];
    int fd = cool_shell_take_stdout(child);
    FILE *fp = fd >= 0 ? fdopen(fd, "r") : NULL;
    if (!fp) {
        int saved = fd >= 0 ? errno : EBADF;
        if (fd >= 0) {
            close(fd);
        }
        cool_shell_reap(child);
        errno = saved;
        return -1;
    }
    return cool_stream_add(fp, child, 0, out_handle);
}

/* The FILE a stream handle names with a read counted against it, which
   cool_stream_done ends, or NULL for a closed, closing, or unknown one. A close
   through a copy of the handle waits for the count, so the FILE outlives the read. */
static FILE *cool_stream_begin(int64_t handle) {
    cool_ht_lock(&cool_stream_tab);
    cool_stream_entry *s = cool_ht_get_locked(&cool_stream_tab, handle);
    FILE *fp = NULL;
    if (s && !s->closing) {
        fp = s->fp;
        s->users++;
    }
    cool_ht_unlock(&cool_stream_tab);
    return fp;
}

/* Ends a read cool_stream_begin counted. */
static void cool_stream_done(int64_t handle) {
    cool_ht_lock(&cool_stream_tab);
    cool_stream_entry *s = cool_ht_get_locked(&cool_stream_tab, handle);
    if (s) {
        s->users--;
        pthread_cond_broadcast(&cool_stream_cv);
    }
    cool_ht_unlock(&cool_stream_tab);
}

/** Reads at most cap - 1 bytes, or up to and including the next newline, from the
 *  stream handle names into buf, NUL terminated as fgets does. The byte count, 0 at
 *  the end of the stream, or -1 for a read error, an unknown or closed handle, or a
 *  cap outside 1 to INT_MAX. The count is the bytes fgets stored, not a strlen of
 *  buf, so a line holding a NUL byte arrives whole. A Proc has one owner, so no
 *  close races the read.
 *
 *  fgets reports no count, so buf is filled with newlines first and the count is
 *  read off what fgets left. fgets stores no newline but a line's last byte, so the
 *  first newline in buf is either that byte, followed by the NUL fgets wrote, or the
 *  first filler byte, preceded by that NUL. With no newline at all fgets filled buf
 *  to its last byte. */
int64_t cool_fgets(int64_t handle, char *buf, int64_t cap) {
    if (cap <= 0 || cap > (int64_t)INT_MAX) {
        errno = EINVAL;
        return -1;
    }
    FILE *fp = cool_stream_begin(handle);
    if (!fp) {
        errno = EBADF;
        return -1;
    }
    errno = 0;
    int64_t n = -1;
    memset(buf, '\n', (size_t)cap);
    if (fgets(buf, (int)cap, fp)) {
        char *nl = memchr(buf, '\n', (size_t)cap);
        if (!nl) {
            n = cap - 1;
        } else if (nl - buf + 1 < cap && nl[1] == '\0') {
            n = (int64_t)(nl - buf) + 1;
        } else {
            n = (int64_t)(nl - buf) - 1;
        }
    } else if (!ferror(fp)) {
        n = 0;
    }
    if (n <= 0) {
        buf[0] = '\0';
    }
    int saved = errno;
    cool_stream_done(handle);
    errno = saved;
    return n;
}

/** Closes a stream from cool_popen_n, waits for its shell, and answers the raw wait
 *  status word as pclose(3) does; -1 with errno EBADF for an unknown or closed
 *  handle, ECHILD for a status taken outside the runtime. */
int64_t cool_pclose(int64_t handle) {
    cool_ht_lock(&cool_stream_tab);
    cool_stream_entry *s = cool_ht_get_locked(&cool_stream_tab, handle);
    cool_stream_entry taken = { NULL, 0, 0, 0, 0 };
    if (s && !s->closing) {
        s->closing = 1;
        // A read through a copy of the handle finishes before the FILE closes; the
        // entry is looked up again after each wait, since an add may move it
        while ((s = cool_ht_get_locked(&cool_stream_tab, handle)) != NULL && s->users > 0) {
            pthread_cond_wait(&cool_stream_cv, &cool_stream_tab.mu);
        }
        if (s) {
            taken = *s;
            cool_ht_drop_locked(&cool_stream_tab, handle);
        }
    }
    cool_ht_unlock(&cool_stream_tab);
    if (!taken.fp) {
        errno = EBADF;
        return -1;
    }
    fclose(taken.fp);
    return taken.child != 0 ? cool_shell_reap(taken.child) : taken.word;
}

/* ---- exec ---- */

/* The handler a signal ignored now and at its default in the new image holds across
   the exec. execve resets a caught signal to its default, so the new image starts
   with the default, while this image, should the exec fail or another thread write
   to a closed pipe meanwhile, still takes the signal as nothing and the write still
   answers EPIPE. */
static void cool_exec_nothing(int s) {
    (void)s;
}

/* Moves each signal to what the new image needs, saving the old action of each one
   it writes. A signal already right is left alone, since writing SIG_DFL or SIG_IGN
   discards a pending instance; a caught one the new image takes at its default
   keeps its handler, which execve resets; an ignored one the new image takes at its
   default gets the empty handler; only a signal the new image ignores is written
   SIG_IGN. */
static void cool_exec_dispositions(const cool_child_plan *p, struct sigaction *saved, unsigned char *changed) {
    for (int s = 1; s < COOL_CH_NSIG && s < NSIG; s++) {
        changed[s] = 0;
        if (s == SIGKILL || s == SIGSTOP || (s > 31 && s < p->rtmin)) {
            continue;
        }
        if (sigaction(s, NULL, &saved[s]) != 0) {
            continue;
        }
        int is_ignored = !(saved[s].sa_flags & SA_SIGINFO) && saved[s].sa_handler == SIG_IGN;
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sigemptyset(&sa.sa_mask);
        if (p->ign[s]) {
            if (is_ignored) {
                continue;
            }
            sa.sa_handler = SIG_IGN;
        } else {
            if (!is_ignored) {
                continue;
            }
            sa.sa_handler = cool_exec_nothing;
            sa.sa_flags = SA_RESTART;
        }
        changed[s] = sigaction(s, &sa, NULL) == 0;
    }
}

/* The mask the exec runs under: each signal blocked in old and pending now stays
   blocked, so the new image inherits it pending and a failed exec returns with it
   still pending, and every other signal is unblocked, as the new image should start. */
static void cool_exec_mask(const sigset_t *old, sigset_t *mask) {
    sigset_t pending;
    sigemptyset(mask);
    if (sigpending(&pending) != 0) {
        return;
    }
    for (int s = 1; s < NSIG; s++) {
        if (sigismember(old, s) == 1 && sigismember(&pending, s) == 1) {
            sigaddset(mask, s);
        }
    }
}

/** Replaces this process with the command, honoring its argv, argv0, environment,
 *  kept descriptors, and ignored signals. Returns only on failure: 1 with an errno
 *  in out3[1] and the stage in out3[2], or 2 with a refusal code and its detail. A
 *  failed exec restores the dispositions it wrote, the mask, and the kept
 *  descriptors' flags, and a signal blocked and pending at the call is pending
 *  still; one the new image ignores was discarded when it was set ignored, and one
 *  blocked but not pending is unblocked while the exec runs. */
int64_t cool_cmd_exec(int64_t h, int64_t *out3) {
    cool_prep pr;
    cool_prep_init(&pr);
    out3[0] = 0;
    int kind = cool_prep_build(&pr, h, COOL_FOR_EXEC, &out3[1], &out3[2]);
    if (kind != COOL_RUN_OK) {
        cool_prep_free(&pr);
        return kind;
    }
    int *flags = pr.flags;
    for (int i = 0; i < pr.nkeepfd; i++) {
        int fd = (int)pr.keep[i];
        flags[i] = cool_proc_fd_open(pr.keep[i]) ? fcntl(fd, F_GETFD) : -1;
        if (flags[i] < 0) {
            for (int j = 0; j < i; j++) {
                fcntl((int)pr.keep[j], F_SETFD, flags[j]);
            }
            cool_prep_free(&pr);
            out3[1] = EBADF;
            out3[2] = COOL_STAGE_DESCRIPTORS;
            return COOL_RUN_OS;
        }
        fcntl(fd, F_SETFD, flags[i] & ~FD_CLOEXEC);
    }
    fflush(stdout);
    sigset_t all;
    sigset_t old;
    sigset_t mask;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    struct sigaction saved[COOL_CH_NSIG];
    unsigned char changed[COOL_CH_NSIG];
    cool_exec_dispositions(&pr.plan, saved, changed);
    cool_exec_mask(&old, &mask);
    pthread_sigmask(SIG_SETMASK, &mask, NULL);
    int err = ENOENT;
    int seen_eacces = 0;
    for (int i = 0; i < pr.plan.ncands; i++) {
        execve(pr.plan.cands[i], pr.plan.argv, pr.plan.envp);
        err = errno;
        if (err != ENOENT && err != ENOTDIR && err != EACCES) {
            break;
        }
        seen_eacces |= err == EACCES;
    }
    if (seen_eacces && (err == ENOENT || err == ENOTDIR || err == EACCES)) {
        err = EACCES;
    }
    pthread_sigmask(SIG_SETMASK, &all, NULL);
    for (int s = 1; s < COOL_CH_NSIG && s < NSIG; s++) {
        if (changed[s]) {
            sigaction(s, &saved[s], NULL);
        }
    }
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    for (int i = 0; i < pr.nkeepfd; i++) {
        fcntl((int)pr.keep[i], F_SETFD, flags[i]);
    }
    cool_prep_free(&pr);
    out3[1] = err;
    out3[2] = COOL_STAGE_EXEC;
    return COOL_RUN_OS;
}

/* ---- output ---- */

/* A growable byte buffer. */
typedef struct {
    char *p;
    size_t n;
    size_t cap;
} cool_obuf;

/* Reads what is ready on fd into b. 1 at end of file, 0 for more to come, -1 with
   errno. */
static int cool_output_read(int fd, cool_obuf *b) {
    if (b->cap - b->n < 65536) {
        size_t ncap = b->cap ? b->cap * 2 : 65536;
        while (ncap - b->n < 65536) {
            ncap *= 2;
        }
        char *np = realloc(b->p, ncap);
        if (!np) {
            errno = ENOMEM;
            return -1;
        }
        b->p = np;
        b->cap = ncap;
    }
    ssize_t got = read(fd, b->p + b->n, b->cap - b->n);
    if (got < 0) {
        return errno == EINTR || errno == EAGAIN ? 0 : -1;
    }
    b->n += (size_t)got;
    return got == 0;
}

/* Drains the child's stdout and stderr together until both reach end of file, so a
   child filling one pipe while the other is read never stalls. 0, or an errno. */
static int cool_output_drain(int out_fd, int err_fd, cool_obuf *out, cool_obuf *err) {
    struct pollfd pf[2];
    pf[0].fd = out_fd;
    pf[1].fd = err_fd;
    cool_obuf *bufs[2] = { out, err };
    int open_ends = 2;
    while (open_ends > 0) {
        pf[0].events = pf[1].events = POLLIN;
        pf[0].revents = pf[1].revents = 0;
        if (poll(pf, 2, -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return errno;
        }
        for (int i = 0; i < 2; i++) {
            if (pf[i].fd < 0 || pf[i].revents == 0) {
                continue;
            }
            int r = cool_output_read(pf[i].fd, bufs[i]);
            if (r < 0) {
                return errno;
            }
            if (r == 1) {
                pf[i].fd = -1;
                open_ends--;
            }
        }
    }
    return 0;
}

/* A copy of b from the generational heap, NUL terminated, for a string the program
   owns; NULL when memory runs out. */
static char *cool_output_take(const cool_obuf *b) {
    char *s = cool_gen_alloc((int64_t)b->n + 1);
    if (s) {
        if (b->n > 0) {
            memcpy(s, b->p, b->n);
        }
        s[b->n] = 0;
    }
    return s;
}

/* Writes the output: each text, the lengths, the state, its value and core flag,
   and which streams hold a NUL (bit 0 stdout, bit 1 stderr), both texts then empty.
   0, or ENOMEM with nothing allocated. */
static int cool_output_fill(int64_t *out, char **texts, const cool_obuf *o, const cool_obuf *e, const int64_t *st) {
    int64_t nul = (o->n && memchr(o->p, 0, o->n) ? 1 : 0) | (e->n && memchr(e->p, 0, e->n) ? 2 : 0);
    cool_obuf none = { NULL, 0, 0 };
    char *os = cool_output_take(nul ? &none : o);
    char *es = os ? cool_output_take(nul ? &none : e) : NULL;
    if (!os || !es) {
        if (os) {
            cool_gen_free(os);
        }
        return ENOMEM;
    }
    texts[0] = os;
    texts[1] = es;
    out[1] = nul ? 0 : (int64_t)o->n;
    out[3] = nul ? 0 : (int64_t)e->n;
    out[4] = st[0];
    out[5] = st[1];
    out[6] = st[2];
    out[9] = nul;
    return 0;
}

/** Runs the command to its end with stdout and stderr piped and drained together,
 *  stdin the null device unless the command sets it. 0 with texts[0] and texts[1]
 *  stdout's and stderr's text from the generational heap, the program's to free,
 *  and out10 written: the lengths (words 1, 3), the state, value, and core flag (4
 *  to 6), and which streams hold a NUL (9, both texts then empty); 1 with an errno
 *  and stage in words 7 and 8; 2 with a refusal code and detail there; 3 for a
 *  status taken outside the runtime. A read that fails kills the child with SIGKILL
 *  and waits for it before answering. */
int64_t cool_cmd_output(int64_t h, int64_t *out10, char **texts) {
    for (int i = 0; i < 10; i++) {
        out10[i] = 0;
    }
    texts[0] = NULL;
    texts[1] = NULL;
    int64_t sp[3];
    int64_t kind = cool_spawn_for(h, COOL_FOR_OUTPUT, sp);
    if (kind != COOL_RUN_OK) {
        out10[7] = sp[1];
        out10[8] = sp[2];
        return kind;
    }
    int64_t child = sp[0];
    cool_obuf o = { NULL, 0, 0 };
    cool_obuf e = { NULL, 0, 0 };
    int err = cool_output_drain((int)cool_child_fd(child, 1), (int)cool_child_fd(child, 2), &o, &e);
    if (err != 0) {
        cool_child_kill(child, SIGKILL);
    }
    int64_t st[3];
    int64_t w = cool_child_wait(child, 0, st);
    cool_child_close(child);
    if (err == 0 && w == 0) {
        err = cool_output_fill(out10, texts, &o, &e, st);
    }
    free(o.p);
    free(e.p);
    if (err == 0 && w == -2) {
        return COOL_RUN_TAKEN;
    }
    if (err != 0 || w != 0) {
        out10[7] = err != 0 ? err : w;
        out10[8] = COOL_STAGE_OUTPUT;
        return COOL_RUN_OS;
    }
    return COOL_RUN_OK;
}

/* ---- the process's own ids ---- */

/** This process's id. */
int64_t cool_proc_id(void) {
    return (int64_t)getpid();
}

/** The parent process's id. */
int64_t cool_proc_parent_id(void) {
    return (int64_t)getppid();
}

/** The real user id. */
int64_t cool_proc_uid(void) {
    return (int64_t)getuid();
}

/** The effective user id. */
int64_t cool_proc_euid(void) {
    return (int64_t)geteuid();
}
