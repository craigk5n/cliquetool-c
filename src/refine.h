/* Turning cliques into dense groups. These are normally run in this order.
 * Each replaces the contents of `groups`. */
#ifndef REFINE_H
#define REFINE_H

#include "group.h"
#include "params.h"

/* Merge groups that share at least 60% of their members by default. */
#define DEFAULT_MERGE_RATIO 0.6

/* Expand groups by adding nodes that meet the requirements in `params`.
 *
 * Every way of expanding a group is kept, so the results overlap heavily; use
 * merge_groups to combine them. Expanded groups are named after the group they
 * came from. */
void build_groups(const Graph *graph, GroupList *groups, const GroupParams *params);

/* Merge groups that overlap.
 *
 * Two groups are merged when the number of members they share, divided by the
 * size of the larger one, is at least `min_ratio`. A merged group can go on to
 * absorb more groups, and one group can be merged into several others. Merged
 * groups may not meet the GroupParams. */
void merge_groups(GroupList *groups, double min_ratio);

/* Remove members that link to too few of the others, then drop groups smaller
 * than `min_size` and groups contained in another. */
void prune_groups(const Graph *graph, GroupList *groups, const GroupParams *params,
                  size_t min_size);

#endif
