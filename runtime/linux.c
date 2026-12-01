#define _GNU_SOURCE
/* linux.c: the system calls std.linux and std.term reach, each behind a
   cool_linux_ or cool_term_ name. It is listed in runtime/SOURCES ahead of its
   contents, so the list does not change again when they land; until then it
   compiles to an object that defines nothing. */

#include "ctext.h"
#include "handle_table.h"
