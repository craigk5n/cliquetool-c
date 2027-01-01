/* Finding the largest clique. */
#ifndef MAXIMUM_H
#define MAXIMUM_H

#include "graph.h"
#include "pool.h"

#define NO_TIME_LIMIT 0.0

/* The largest clique found in a graph. */
typedef struct {
    /* The nodes in it, in order. */
    NodeList members;
    /* There is none larger. This is false if time ran out before that was
     * certain. */
    bool is_proven;
} LargestClique;

/* Find the largest clique, or one of them if there are several.
 *
 * For some graphs this takes longer than anyone could wait, so a time limit in
 * seconds can be given. Without one, the result is always the same, whatever
 * the number of threads. */
LargestClique find_largest_clique(Pool *pool, const Graph *graph, double time_limit);

#endif
