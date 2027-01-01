/* Growing a group by adding the nodes that link to it. */
#ifndef EXPAND_H
#define EXPAND_H

#include "group.h"
#include "params.h"

/* A node outside a group, and how many of the group's members it links to. */
typedef struct {
    NodeId id;
    size_t group_links;
} Candidate;

typedef struct {
    Candidate *items;
    size_t len;
    size_t capacity;
} CandidateList;

void candidate_list_free(CandidateList *list);

/* Nodes outside the group with at least `min_links` links into it.
 *
 * Those with the most links come first; of those, the ones with the fewest
 * links overall, since more of their links are to this group. */
CandidateList find_candidates(const Graph *graph, const NodeList *members, size_t min_links);

/* Like find_candidates, but those tied for the most links are ordered by how
 * many of each other they link to. Adding a well-connected one first leaves
 * more of the others eligible. */
NodeList ranked_candidates(const Graph *graph, const NodeList *members, size_t min_links);

/* Add the best candidate to a clique. Returns false if there is none. */
bool add_best(const Graph *graph, NodeList *clique);
/* Grow a clique by repeatedly adding the best candidate until none is left. */
void add_all_best(const Graph *graph, NodeList *clique);

/* Every way of growing a group, following each eligible candidate in turn until
 * no more can be added. Empty if the group cannot grow. */
GroupList grow_all_ways(const Graph *graph, const Group *group, const GroupParams *params);

#endif
