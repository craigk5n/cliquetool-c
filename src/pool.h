/* A pool of threads that share out numbered items of work. */
#ifndef POOL_H
#define POOL_H

#include <stddef.h>

typedef struct Pool Pool;

/* Does the work for one item. Called from several threads at once. */
typedef void (*PoolTask)(void *context, size_t index);

/* The number of processors this program may use. */
size_t processor_count(void);

/* Returns NULL and sets errno if the threads cannot be started. The thread
 * that calls pool_run is one of them, so one fewer is created. */
Pool *pool_start(size_t threads);
size_t pool_threads(const Pool *pool);
/* Call `task` for each index below `count`, and wait until all are done. */
void pool_run(Pool *pool, size_t count, PoolTask task, void *context);
void pool_stop(Pool *pool);

#endif
