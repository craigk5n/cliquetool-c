#include "find.h"

#include <stdlib.h>

#include "expand.h"
#include "grow.h"
#include "log.h"
#include "memory.h"
#include "progress.h"

/* One starting point for each link of a node. */
static StartList links_of(const Graph *graph, const void *items, size_t index) {
    const NodeId *nodes = items;
    NodeId id = nodes[index];
    const NodeList *links = graph_links(graph, id);
    StartList starts = {0};
    for (size_t i = 0; i < links->len; i++) {
        NodeList start = node_list_with_capacity(2);
        node_list_push(&start, id);
        node_list_push(&start, links->items[i]);
        start_list_push(&starts, start);
    }
    return starts;
}

/* Grow a clique from every link of every node that could be in a clique of
 * `min_size`. */
static GroupList search_all_links(Pool *pool, const Graph *graph, size_t min_size) {
    NodeList nodes = {0};
    for (NodeId id = 0; id < graph->len; id++) {
        /* Each member of a clique of size n has at least n-1 links. */
        if (graph_links(graph, id)->len + 1 >= min_size) {
            node_list_push(&nodes, id);
        }
    }
    /* A lone link is only of interest if pairs were asked for. */
    size_t min_kept = min_size <= 2 ? 0 : 3;
    GroupList found = {0};
    Progress progress;
    progress_start(&progress, nodes.len);
    StartSource source = {nodes.items, nodes.len, links_of};
    grow_cliques(pool, graph, source, min_kept, &found, &progress);
    progress_finish(&progress, "Find");
    node_list_free(&nodes);
    return found;
}

/* Swap out each member in turn for every other node that links to all the rest.
 * Each result might lead to a new clique. */
static StartList with_one_swapped(const Graph *graph, const void *items, size_t index) {
    const NodeList *members = &((const NodeList *)items)[index];
    StartList swapped = {0};
    for (size_t i = 0; i < members->len; i++) {
        NodeId removed = members->items[i];
        NodeList rest = node_list_clone(members);
        node_list_remove(&rest, i);
        CandidateList found = find_candidates(graph, &rest, rest.len);
        for (size_t j = 0; j < found.len; j++) {
            if (found.items[j].id != removed) {
                NodeList start = node_list_clone(&rest);
                node_list_push(&start, found.items[j].id);
                start_list_push(&swapped, start);
            }
        }
        candidate_list_free(&found);
        node_list_free(&rest);
    }
    return swapped;
}

static bool all_in_other_groups(const NodeList *members, const size_t *memberships) {
    for (size_t i = 0; i < members->len; i++) {
        if (memberships[members->items[i]] < 2) {
            return false;
        }
    }
    return true;
}

/* Copy the members of the groups from `start` onwards whose members all belong
 * to other groups too. */
static StartList groups_to_check(const Graph *graph, const GroupList *groups, size_t start) {
    size_t *memberships = xcalloc(graph->len, sizeof *memberships);
    for (size_t i = 0; i < groups->len; i++) {
        const NodeList *members = &groups->items[i].members;
        for (size_t j = 0; j < members->len; j++) {
            memberships[members->items[j]]++;
        }
    }
    StartList to_check = {0};
    for (size_t i = start; i < groups->len; i++) {
        const NodeList *members = &groups->items[i].members;
        if (all_in_other_groups(members, memberships)) {
            start_list_push(&to_check, node_list_clone(members));
        }
    }
    free(memberships);
    return to_check;
}

/* Look for missed cliques near the groups from `start` onwards.
 *
 * Only groups whose members all belong to other groups too are checked, as
 * those are where a clique can be missed. */
static void recheck_groups(Pool *pool, const Graph *graph, GroupList *groups, size_t start,
                           uint32_t pass) {
    log_info("Searching for missed complete groups (pass %u)...", pass);
    StartList to_check = groups_to_check(graph, groups, start);
    log_debug("%zu groups to recheck", to_check.len);

    size_t before = groups->len;
    Progress progress;
    progress_start(&progress, to_check.len);
    StartSource source = {to_check.items, to_check.len, with_one_swapped};
    grow_cliques(pool, graph, source, 0, groups, &progress);
    progress_finish(&progress, "Recheck");
    log_debug("Found %zu missing groups on pass %u", groups->len - before, pass);

    for (size_t i = 0; i < to_check.len; i++) {
        node_list_free(&to_check.items[i]);
    }
    free(to_check.items);
}

void search_for_missed(Pool *pool, const Graph *graph, GroupList *found, uint32_t passes) {
    size_t first_pass_count = found->len;
    size_t start = 0;
    uint32_t pass = 2;
    while (passes == PASSES_UNTIL_DONE || pass <= passes) {
        size_t before = found->len;
        recheck_groups(pool, graph, found, start, pass);
        if (found->len == before) {
            break;
        }
        start = before;
        pass++;
    }
    /* Later cliques may have made groups that were skipped earlier eligible. */
    if (passes == PASSES_UNTIL_DONE && found->len != first_pass_count) {
        recheck_groups(pool, graph, found, 0, pass + 1);
    }
}

GroupList find_cliques(Pool *pool, const Graph *graph, size_t min_size, uint32_t passes) {
    log_info("Finding complete groups...");
    GroupList found = search_all_links(pool, graph, min_size);
    search_for_missed(pool, graph, &found, passes);
    size_t large = 0;
    for (size_t i = 0; i < found.len; i++) {
        large += found.items[i].members.len >= min_size;
    }
    log_debug("Found %zu groups of size %zu or larger", large, min_size);
    sort_by_size(&found);
    rename_groups(&found, slice_of("cliquetoolDense"));
    return found;
}
