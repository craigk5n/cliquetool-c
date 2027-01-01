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

#include "deadline.h"
#include "matrix.h"

/* Look for a large clique until `max_work` nodes have been looked at, or one of
 * `enough` nodes is found. A different `seed`, which must not be 0, gives a
 * different search. Returns the parts for its nodes. */
NodeList sample_cliques(const Matrix *matrix, uint64_t seed, uint64_t max_work, size_t enough,
                        Deadline *deadline);

#endif
