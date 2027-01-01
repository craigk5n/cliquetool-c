/* Growing cliques from many starting points, using several threads. */
#ifndef GROW_H
#define GROW_H

#include "group.h"
#include "pool.h"
#include "progress.h"

typedef struct {
    NodeList *items;
    size_t len;
    size_t capacity;
} StartList;

/* Takes ownership of `start`. */
void start_list_push(StartList *list, NodeList start);

/* The things to start growing from, such as nodes. */
typedef struct {
    const void *items;
    size_t count;
    /* Returns the starting points for the item at `index`. */
    StartList (*starts)(const Graph *graph, const void *items, size_t index);
} StartSource;

/* Grow a clique from each of the starting points in `source`, adding those of
 * at least `min_kept` nodes to `known`. Once a clique is found to be part of a
 * known group, it is dropped. This keeps the search fast, but means some
 * cliques can be missed.
 *
 * The result is the same as growing them one at a time in order, whatever the
 * number of threads. This is possible because known groups affect only whether
 * a clique is dropped, not how it grows. A clique that is part of a known group
 * was already part of it after its first step, so that is the only time to
 * check. */
void grow_cliques(Pool *pool, const Graph *graph, StartSource source, size_t min_kept,
                  GroupList *known, Progress *progress);

#endif
