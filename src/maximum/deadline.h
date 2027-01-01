/* When to give up. */
#ifndef DEADLINE_H
#define DEADLINE_H

#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <time.h>

typedef struct {
    /* In seconds, or infinity. */
    double end;
    /* Something has given up. */
    atomic_bool was_used;
} Deadline;

static inline double seconds_now(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* Whatever calls this must give up if it returns true. */
static inline bool deadline_has_passed(Deadline *deadline) {
    bool has_passed = !isinf(deadline->end) && seconds_now() >= deadline->end;
    if (has_passed) {
        atomic_store_explicit(&deadline->was_used, true, memory_order_relaxed);
    }
    return has_passed;
}

#endif
