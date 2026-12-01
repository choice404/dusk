#define _GNU_SOURCE
/* process.c: the spawn core std.command runs on, children started from an argv
   list with no shell and kept in a table of handles. It is listed in
   runtime/SOURCES ahead of its contents, so the list does not change again when
   they land; until then it compiles to an object that defines nothing. */

#include "ctext.h"
#include "handle_table.h"
