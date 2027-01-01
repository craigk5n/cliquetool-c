/* Quickly finding a clique that is likely to be one of the largest.
 *
 * This is a tabu search: it changes one clique over and over, adding a node if
 * it can, or else swapping one for another. Nodes that were just removed cannot
 * come back for a while, so that it does not go around in circles. It cannot
 * tell if there is anything larger than what it finds.
 *
 * It follows "Multi-neighborhood tabu search for the maximum weight clique
 * problem" by Wu, Hao and Glover (2012). */
#ifndef SAMPLE_H
#define SAMPLE_H

#include "matrix.h"

/* The nodes that each node is not linked to. Samples can share this. */
typedef struct {
    const Matrix *matrix;
    /* Those for each node, in order: from `starts` for it, up to `starts` for the
     * next. Both are NULL if there are too many nodes. */
    size_t *starts;
    uint32_t *items;
} Unlinked;

/* Listing the nodes that each is not linked to is about twice as fast for dense
 * graphs, but needs more memory. At this limit, it could be 64 MB. */
enum { MAX_LISTED = 4096 };

/* The matrix must outlive this. Nodes are listed if there are at most
 * `max_listed`. */
Unlinked unlinked_new(const Matrix *matrix, size_t max_listed);
void unlinked_free(Unlinked *unlinked);

/* What a sample calls as it runs. */
typedef struct {
    /* The sample ends if this returns true. */
    bool (*should_stop)(void *context);
    /* This has the parts for a clique that is larger than any before it. It can
     * be NULL. */
    void (*on_larger)(void *context, const NodeList *clique);
    void *context;
} SampleCalls;

/* Look for a large clique until `max_work` nodes have been looked at, or one of
 * `enough` nodes is found. A different `seed`, which must not be 0, gives a
 * different search. Returns the parts for its nodes. */
NodeList sample_cliques(const Unlinked *unlinked, uint64_t seed, uint64_t max_work, size_t enough,
                        SampleCalls calls);

#endif
