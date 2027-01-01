/* Finding the largest clique in part of a graph, by ruling out everything else.
 *
 * This tries every way to grow a clique, except those that cannot beat the
 * largest found. To tell, it splits the nodes that could be added into classes
 * in which no two are linked. A clique has at most one from each, so it cannot
 * grow by more than the number of classes.
 *
 * It is based on "An exact bit-parallel algorithm for the maximum clique
 * problem" by San Segundo and others (2011), and "Infra-chromatic bound for
 * exact maximum clique search" by San Segundo, Nikolaev and Batsyn (2015). */
#ifndef PROVE_H
#define PROVE_H

#include "matrix.h"

/* Space for the search, which can be used again. */
typedef struct Prover Prover;

Prover *prover_new(void);
void prover_free(Prover *prover);

/* Find the largest clique of more than `smallest` nodes, and add the parts for
 * them to `members`. Returns false if there is none. If `should_stop` returns true,
 * this uses the largest so far instead. */
bool find_larger_clique(Prover *prover, const Matrix *matrix, size_t smallest,
                        bool (*should_stop)(void *context), void *context, NodeList *members);

#endif
