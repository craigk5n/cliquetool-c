#include <stdlib.h>

#include "expand.h"
#include "log.h"
#include "progress.h"
#include "refine.h"

/* Add a group to `built`, or free it if it is part of one already there. */
static void add_unless_covered(GroupList *built, Group group) {
    if (is_covered(built->items, built->len, &group.members)) {
        group_free(&group);
    } else {
        group_list_push(built, group);
    }
}

/* Takes ownership of `group`. */
static void build_group(const Graph *graph, Group group, const GroupParams *params,
                        GroupList *built) {
    if (is_covered(built->items, built->len, &group.members)) {
        group_free(&group);
        return;
    }
    GroupList grown = grow_all_ways(graph, &group, params);
    if (grown.len == 0) {
        group_list_push(built, group);
    } else {
        sort_by_size(&grown);
        for (size_t i = 0; i < grown.len; i++) {
            add_unless_covered(built, grown.items[i]);
        }
        group_free(&group);
    }
    free(grown.items);
}

void build_groups(const Graph *graph, GroupList *groups, const GroupParams *params) {
    log_debug("Building groups...");
    sort_by_size(groups);
    Progress progress;
    progress_start(&progress, groups->len);
    GroupList built = {0};
    for (size_t i = 0; i < groups->len; i++) {
        Group group = groups->items[i];
        log_debug("Building group %.*s (size=%zu)", SLICE_ARGS(str_slice(&group.name)),
                  group.members.len);
        build_group(graph, group, params, &built);
        progress_step(&progress);
    }
    progress_finish(&progress, "Build");
    free(groups->items);
    *groups = built;
    /* A group may have been added before a larger one that contains it. */
    remove_subsets(groups);
    sort_by_size(groups);
    uniquify_names(groups);
}
