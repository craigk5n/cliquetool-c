#include "pool.h"

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>

#include "memory.h"

struct Pool {
    size_t threads;
    size_t workers;
    pthread_t *handles;

    pthread_mutex_t lock;
    pthread_cond_t work_ready;
    pthread_cond_t workers_done;

    /* These are protected by the lock. */
    unsigned long run;   /* Goes up with each call of pool_run. */
    bool is_open;        /* Can workers still join the current run? */
    size_t busy_workers; /* Workers that joined the current run. */
    bool is_stopping;

    /* These only change while no workers are busy. */
    PoolTask task;
    void *context;
    size_t count;

    atomic_size_t next;
};

size_t processor_count(void) {
    cpu_set_t allowed;
    if (sched_getaffinity(0, sizeof allowed, &allowed) == 0) {
        return (size_t)CPU_COUNT(&allowed);
    }
    long online = sysconf(_SC_NPROCESSORS_ONLN);
    return online > 0 ? (size_t)online : 1;
}

static void do_work(Pool *pool) {
    size_t index;
    while ((index = atomic_fetch_add_explicit(&pool->next, 1, memory_order_relaxed)) <
           pool->count) {
        pool->task(pool->context, index);
    }
}

static void *worker_main(void *argument) {
    Pool *pool = argument;
    unsigned long last_run = 0;
    pthread_mutex_lock(&pool->lock);
    while (true) {
        while (!pool->is_stopping && (!pool->is_open || pool->run == last_run)) {
            pthread_cond_wait(&pool->work_ready, &pool->lock);
        }
        if (pool->is_stopping) {
            break;
        }
        last_run = pool->run;
        pool->busy_workers++;
        pthread_mutex_unlock(&pool->lock);
        do_work(pool);
        pthread_mutex_lock(&pool->lock);
        if (--pool->busy_workers == 0) {
            pthread_cond_signal(&pool->workers_done);
        }
    }
    pthread_mutex_unlock(&pool->lock);
    return NULL;
}

Pool *pool_start(size_t threads) {
    Pool *pool = xcalloc(1, sizeof *pool);
    pool->threads = threads;
    pool->handles = xcalloc(threads, sizeof *pool->handles);
    pthread_mutex_init(&pool->lock, NULL);
    pthread_cond_init(&pool->work_ready, NULL);
    pthread_cond_init(&pool->workers_done, NULL);
    while (pool->workers + 1 < threads) {
        int error = pthread_create(&pool->handles[pool->workers], NULL, worker_main, pool);
        if (error != 0) {
            pool_stop(pool);
            errno = error;
            return NULL;
        }
        pool->workers++;
    }
    return pool;
}

size_t pool_threads(const Pool *pool) {
    return pool->threads;
}

void pool_run(Pool *pool, size_t count, PoolTask task, void *context) {
    if (pool->workers == 0) {
        for (size_t i = 0; i < count; i++) {
            task(context, i);
        }
        return;
    }
    pthread_mutex_lock(&pool->lock);
    pool->task = task;
    pool->context = context;
    pool->count = count;
    atomic_store_explicit(&pool->next, 0, memory_order_relaxed);
    pool->run++;
    pool->is_open = true;
    pthread_cond_broadcast(&pool->work_ready);
    pthread_mutex_unlock(&pool->lock);

    do_work(pool);

    /* Every item has been taken, so there is no need to wait for workers that
     * have not woken up yet. */
    pthread_mutex_lock(&pool->lock);
    pool->is_open = false;
    while (pool->busy_workers != 0) {
        pthread_cond_wait(&pool->workers_done, &pool->lock);
    }
    pthread_mutex_unlock(&pool->lock);
}

void pool_stop(Pool *pool) {
    pthread_mutex_lock(&pool->lock);
    pool->is_stopping = true;
    pthread_cond_broadcast(&pool->work_ready);
    pthread_mutex_unlock(&pool->lock);
    for (size_t i = 0; i < pool->workers; i++) {
        pthread_join(pool->handles[i], NULL);
    }
    pthread_cond_destroy(&pool->workers_done);
    pthread_cond_destroy(&pool->work_ready);
    pthread_mutex_destroy(&pool->lock);
    free(pool->handles);
    free(pool);
}
