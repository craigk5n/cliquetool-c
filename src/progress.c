#include "progress.h"

#include <stdio.h>
#include <time.h>

#include "log.h"

#define UPDATE_SECONDS 1.0

/* Large enough for any number of hours. */
typedef struct {
    char text[32];
} DurationText;

static double now(void) {
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (double)time.tv_sec + (double)time.tv_nsec / 1e9;
}

static DurationText format_duration(double duration) {
    unsigned long long secs = (unsigned long long)duration;
    DurationText result;
    snprintf(result.text, sizeof result.text, "%02llu:%02llu:%02llu", secs / 3600, secs / 60 % 60,
             secs % 60);
    return result;
}

void progress_start(Progress *progress, size_t total) {
    progress->total = total;
    atomic_init(&progress->done, 0);
    progress->started = now();
    progress->updated = progress->started;
    pthread_mutex_init(&progress->lock, NULL);
}

void progress_step(Progress *progress) {
    size_t done = atomic_fetch_add_explicit(&progress->done, 1, memory_order_relaxed) + 1;
    /* Checking the time for each of millions of items would be slow. */
    if (done % (progress->total / 1000 + 1) != 0) {
        return;
    }
    /* If another thread holds the lock, it is already doing this. */
    if (pthread_mutex_trylock(&progress->lock) != 0) {
        return;
    }
    double time = now();
    if (time - progress->updated >= UPDATE_SECONDS) {
        progress->updated = time;
        size_t remaining = progress->total > done ? progress->total - done : 0;
        double eta = (time - progress->started) * (double)remaining / (double)done;
        size_t total = progress->total == 0 ? 1 : progress->total;
        log_info("%zu%% (%zu of %zu) %s remaining", 100 * done / total, done, progress->total,
                 format_duration(eta).text);
    }
    pthread_mutex_unlock(&progress->lock);
}

void progress_finish(Progress *progress, const char *phase) {
    log_debug("%s processing time: %s", phase, format_duration(now() - progress->started).text);
    pthread_mutex_destroy(&progress->lock);
}
