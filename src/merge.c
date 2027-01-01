#include <stdlib.h>

#include "log.h"
#include "progress.h"
#include "refine.h"

/* The unused group with the largest fraction of its members in `current`, or
 * the most members if tied, among those that overlap enough. Returns NO_ID if
 * there is none. */
static size_t most_overlapping(const GroupList *groups, const Group *current, const IdSet *used,
                               double min_ratio) {
    size_t best = NO_ID;
    double best_fraction = 0.0;
    size_t best_shared = 0;
    for (size_t i = 0; i < groups->len; i++) {
        const Group *other = &groups->items[i];
        size_t size = other->members.len;
        if (id_set_contains(used, i) || size == 0) {
            continue;
        }
        size_t shared = group_shared_with(other, current);
        size_t larger = current->members.len > size ? current->members.len : size;
        if ((double)shared / (double)larger < min_ratio) {
            continue;
        }
        double fraction = (double)shared / (double)size;
        if (best == NO_ID || fraction > best_fraction ||
            (fraction == best_fraction && shared > best_shared)) {
            best = i;
            best_fraction = fraction;
            best_shared = shared;
        }
    }
    return best;
}

static int compare_ids(const void *a, const void *b) {
    NodeId x = *(const NodeId *)a;
    NodeId y = *(const NodeId *)b;
    return (x > y) - (x < y);
}

/* Combine two groups, using the name of the larger one. */
static Group merge_pair(const Group *a, const Group *b) {
    const Group *larger = b->members.len > a->members.len ? b : a;
    NodeList members = node_list_with_capacity(a->members.len + b->members.len);
    for (size_t i = 0; i < a->members.len; i++) {
        node_list_push(&members, a->members.items[i]);
    }
    for (size_t i = 0; i < b->members.len; i++) {
        node_list_push(&members, b->members.items[i]);
    }
    qsort(members.items, members.len, sizeof(NodeId), compare_ids);
    size_t unique = 0;
    for (size_t i = 0; i < members.len; i++) {
        if (unique == 0 || members.items[unique - 1] != members.items[i]) {
            members.items[unique++] = members.items[i];
        }
    }
    members.len = unique;
    return (Group){str_from(str_slice(&larger->name)), members};
}

/* Merge the group at `start` with the group that overlaps it most, and repeat
 * with the result until nothing overlaps enough. Adds the positions of the
 * groups that were used to `absorbed`. */
static Group absorb_overlapping(const GroupList *groups, size_t start, double min_ratio,
                                IdSet *absorbed) {
    const Group *first = &groups->items[start];
    Group current = {str_from(str_slice(&first->name)), node_list_clone(&first->members)};
    IdSet used = {0};
    id_set_add(&used, start);
    id_set_add(absorbed, start);
    size_t best;
    while ((best = most_overlapping(groups, &current, &used, min_ratio)) != NO_ID) {
        const Group *other = &groups->items[best];
        log_debug("Merging %.*s into %.*s", SLICE_ARGS(str_slice(&other->name)),
                  SLICE_ARGS(str_slice(&current.name)));
        Group merged = merge_pair(&current, other);
        group_free(&current);
        current = merged;
        id_set_add(&used, best);
        id_set_add(absorbed, best);
    }
    id_set_free(&used);
    return current;
}

void merge_groups(GroupList *groups, double min_ratio) {
    log_debug("Merging groups with %.2f%% overlap...", 100.0 * min_ratio);
    sort_by_size(groups);
    Progress progress;
    progress_start(&progress, groups->len);
    IdSet absorbed = {0};
    GroupList merged = {0};
    for (size_t start = 0; start < groups->len; start++) {
        if (!id_set_contains(&absorbed, start)) {
            Group group = absorb_overlapping(groups, start, min_ratio, &absorbed);
            if (is_covered(merged.items, merged.len, &group.members)) {
                group_free(&group);
            } else {
                group_list_push(&merged, group);
            }
        }
        progress_step(&progress);
    }
    progress_finish(&progress, "Merge");
    log_debug("Merged %zu groups into %zu", groups->len, merged.len);
    id_set_free(&absorbed);
    group_list_free(groups);
    *groups = merged;
    remove_subsets(groups);
    sort_by_size(groups);
    uniquify_names(groups);
}
