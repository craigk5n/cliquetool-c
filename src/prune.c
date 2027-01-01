#include "log.h"
#include "refine.h"

/* The position of the first member with too few links, or the number of members
 * if all have enough. */
static size_t weakest_position(const Graph *graph, const NodeList *members, size_t min_links) {
    size_t position = 0;
    while (position < members->len &&
           graph_links_into(graph, members->items[position], members) >= min_links) {
        position++;
    }
    return position;
}

/* Members are removed one at a time, since each removal changes both the link
 * counts of the rest and how many links are required. */
static void prune_group(const Graph *graph, Group *group, const GroupParams *params) {
    NodeList *members = &group->members;
    while (true) {
        size_t min_links = params_min_links(params, members->len);
        size_t position = weakest_position(graph, members, min_links);
        if (position == members->len) {
            return;
        }
        log_debug("Pruned %.*s from group %.*s",
                  SLICE_ARGS(graph_name(graph, members->items[position])),
                  SLICE_ARGS(str_slice(&group->name)));
        node_list_remove(members, position);
    }
}

void prune_groups(const Graph *graph, GroupList *groups, const GroupParams *params,
                  size_t min_size) {
    log_debug("Pruning groups...");
    size_t kept = 0;
    for (size_t i = 0; i < groups->len; i++) {
        Group group = groups->items[i];
        if (group.members.len >= min_size) {
            prune_group(graph, &group, params);
        }
        if (group.members.len >= min_size) {
            groups->items[kept++] = group;
        } else {
            group_free(&group);
        }
    }
    groups->len = kept;
    remove_subsets(groups);
}
