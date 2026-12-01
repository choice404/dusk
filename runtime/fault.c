#define _GNU_SOURCE
/* fault.c: the native home of the runtime's fault funnel, the one path every
   fault takes to end the process. It is listed in runtime/SOURCES ahead of its
   contents, so the list does not change again when they land; until then it
   compiles to an object that defines nothing. */

#include <stdint.h>
