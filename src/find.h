/* Finding cliques: groups in which every node links to every other node. */
#ifndef FIND_H
#define FIND_H

#include <stdint.h>

#include "group.h"
#include "pool.h"

/* Repeat the search until a pass finds nothing new, then recheck everything
 * once. */
#define PASSES_UNTIL_DONE 0

/* Find most of the cliques in a graph, largest first.
 *
 * `min_size` rules out nodes with too few links; smaller cliques found along
 * the way are still returned. This is not an exhaustive search. A clique can be
 * missed when all its members belong to other cliques; extra passes look for
 * those. The search stops after `passes`, or sooner if one finds nothing new.
 *
 * The result does not depend on the number of threads. */
GroupList find_cliques(Pool *pool, const Graph *graph, size_t min_size, uint32_t passes);

/* Look for cliques that were missed when finding `found`, and add them. */
void search_for_missed(Pool *pool, const Graph *graph, GroupList *found, uint32_t passes);

/* Find every clique of at least `min_size` nodes that is not part of a larger
 * one, largest first, using the Bron-Kerbosch algorithm. A clique has at least
 * two nodes.
 *
 * This is fast for sparse graphs. The number of cliques can grow exponentially
 * with the number of links though, so a dense graph may take too long or need
 * too much memory; find_cliques may cope better.
 *
 * The result does not depend on the number of threads. */
GroupList find_all_cliques(Pool *pool, const Graph *graph, size_t min_size);

/* Order nodes by repeatedly taking the one with the fewest links to those not
 * yet taken. This leaves few later nodes to try for each, even for hubs. */
NodeList fewest_links_first(const Graph *graph);

#endif
