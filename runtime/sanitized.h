/* sanitized.h: which sanitizer, if any, instruments the runtime source that includes
   it, read from the compiler's own signs. No -D is needed, so a hand build under a
   sanitizer gets the same runtime the driver's does. */

#ifndef COOL_SANITIZED_H
#define COOL_SANITIZED_H

/* AddressSanitizer's sign, which turns the generational heap's real free on, see
   heap_asan.h. */
#if defined(__SANITIZE_ADDRESS__)
#define COOL_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define COOL_ASAN 1
#endif
#endif

/* ThreadSanitizer's sign, which keeps the parking heap but turns the release
   entries' registry test on, as AddressSanitizer and --heap-sites do, see
   heap_registry.h, and makes a mutex's lock again for each tenant of its slot, see
   thread.c. */
#if defined(__SANITIZE_THREAD__)
#define COOL_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define COOL_TSAN 1
#endif
#endif

#endif
