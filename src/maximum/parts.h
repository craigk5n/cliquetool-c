/* A graph split up so that each part is small enough to search for a clique. */
#ifndef PARTS_H
#define PARTS_H

#include "../maximum.h"
#include "deadline.h"
#include "matrix.h"

/* A graph split into a part for each node: the later nodes that it links to, in
 * an order that keeps the parts small. Every clique is in the part for its
 * first node.
 *
 * Here, cliques are kept as the numbers of the parts for their nodes. */
typedef struct {
    const Graph *graph;
    /* The node for each part. */
    NodeList order;
    /* The later nodes that each links to, as the numbers of their parts, highest
     * first. Using these avoids going through every link of a hub repeatedly. */
    NodeList *later;
    size_t highest_most;
} Parts;

/* The size of the largest clique that could be in a part. */
static inline size_t most_in_part(const Parts *parts, size_t part) {
    return 1 + parts->later[part].len;
}

Parts split_graph(const Graph *graph);
void free_parts(Parts *parts);

/* Every part, starting with those that could have the largest cliques. Those that
 * are equal keep their order. */
size_t *largest_parts_first(const Parts *parts);
/* The first node that could be in a clique of more than `size`, or the number of
 * nodes if there is none. Anything before it is not needed to find one. */
size_t first_needed(const Parts *parts, size_t size);

/* Grow a clique from each node by adding the last one that links to it all. This
 * is fast, and is often enough for sparse graphs. */
NodeList grow_simply(const Parts *parts, Deadline *deadline);

/* Sampling needs memory for the square of this. At this limit, it is 32 MB. */
enum { MAX_SAMPLED = 16 * 1024 };

/* Get the nodes that could be in a clique of more than `size`, or the last of
 * them if there are too many to sample. Returns false if there are none. */
bool matrix_to_sample(const Parts *parts, size_t size, Matrix *matrix);

/* Keep the larger clique in `best`, and free the other. */
void replace_if_larger(NodeList *best, NodeList *found);

/* Convert a clique from parts to nodes, and take ownership of it. */
LargestClique largest_clique(const Parts *parts, NodeList clique, bool is_proven);

#endif
