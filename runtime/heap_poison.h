/* The generational heap's poison mode, included by runtime.c after the size class
   header. Not a standalone header: it reads the header layout from the file that
   includes it.

   A parked block keeps the bytes its last tenant left in it and stays mapped, so a
   read through a pointer the program kept past the free returns the old text, and a
   program that reads freed memory prints what it would have printed had the block
   still been live. Poison makes that read visible: with DUSK_HEAP_POISON=1 in the
   environment the heap overwrites a payload with COOL_POISON_PARKED as it parks the
   block, and fills a payload it hands out, fresh from malloc or reused from a class
   list, with COOL_POISON_FRESH, so a stale read and a read of memory no store wrote
   both change what the program prints. A build compiled with -DCOOL_HEAP_POISON
   starts with poison on, and DUSK_HEAP_POISON=0 turns it off again.

   Only the payload a tenant asked for is written, never the header, the prefix, or
   the class slack past the size, so the generation check and the parked bit read
   what they always read. Poison is off by default, and off it writes nothing: the
   heap behaves byte for byte as a build that never heard of it. An AddressSanitizer
   build fills the same way, before its real free and after its exact malloc. */

#define COOL_POISON_PARKED 0xDB
#define COOL_POISON_FRESH 0xA5

#ifdef COOL_HEAP_POISON
static int cool_heap_poison = 1;
#else
static int cool_heap_poison = 0;
#endif

/* Reads DUSK_HEAP_POISON once, before main and before any thread starts, so the
   flag is written once and only read after. A value other than 0 or 1 names itself
   on stderr and leaves the flag as the build set it. */
__attribute__((constructor)) static void cool_heap_poison_init(void) {
    const char *v = getenv("DUSK_HEAP_POISON");
    if (!v || !v[0]) {
        return;
    }
    if (strcmp(v, "1") == 0) {
        cool_heap_poison = 1;
        return;
    }
    if (strcmp(v, "0") == 0) {
        cool_heap_poison = 0;
        return;
    }
    fprintf(stderr, "dusk heap: DUSK_HEAP_POISON '%s' is not 0 or 1; poison stays %s\n", v, cool_heap_poison ? "on" : "off");
}

/* Fills the size bytes a tenant asked for with byte, when poison is on. A size
   below one, a negative size from a corrupt header included, writes nothing. */
__attribute__((always_inline)) static inline void cool_poison_fill(void *p, int64_t size, int byte) {
    if (!cool_heap_poison || size <= 0) {
        return;
    }
    memset(p, byte, (size_t)size);
}
