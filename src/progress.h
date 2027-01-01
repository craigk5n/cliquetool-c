/* Logs percent complete and estimated time remaining, at most once a second. */
#ifndef PROGRESS_H
#define PROGRESS_H

#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>

/* Can be shared between threads. */
typedef struct {
    size_t total;
    atomic_size_t done;
    double started;
    pthread_mutex_t lock;
    double updated; /* Protected by the lock. */
} Progress;

void progress_start(Progress *progress, size_t total);
/* Record that one more item is complete. */
void progress_step(Progress *progress);
void progress_finish(Progress *progress, const char *phase);

#endif
