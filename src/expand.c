#include "expand.h"

#include <stdlib.h>

#include "memory.h"
#include "sort.h"

void candidate_list_free(CandidateList *list) {
    free(list->items);
    *list = (CandidateList){0};
}

static void candidate_list_push(CandidateList *list, Candidate candidate) {
    if (list->len == list->capacity) {
        list->capacity = grown_capacity(list->capacity, list->len + 1);
        list->items = xreallocarray(list->items, list->capacity, sizeof(Candidate));
    }
    list->items[list->len++] = candidate;
}

/* Count the links from each node outside the group, in the order found. */
static CandidateList count_links(const Graph *graph, const NodeList *members) {
    IdSet member_set = {0};
    id_set_reserve(&member_set, members->len);
    for (size_t i = 0; i < members->len; i++) {
        id_set_add(&member_set, members->items[i]);
    }
    IdMap positions = {0};
    CandidateList found = {0};
    for (size_t i = 0; i < members->len; i++) {
        const NodeList *links = graph_links(graph, members->items[i]);
        for (size_t j = 0; j < links->len; j++) {
            NodeId id = links->items[j];
            if (id_set_contains(&member_set, id)) {
                continue;
            }
            size_t position = id_map_get_or_add(&positions, id, found.len);
            if (position == found.len) {
                candidate_list_push(&found, (Candidate){id, 0});
            }
            found.items[position].group_links++;
        }
    }
    id_map_free(&positions);
    id_set_free(&member_set);
    return found;
}

#ifdef OPTIMIZED
/* The same as count_links, but only for nodes that link to every member. Each
 * links to the first, so those are the only ones to try. */
static CandidateList find_linked_to_all(const Graph *graph, const NodeList *members) {
    CandidateList found = {0};
    const NodeList *links = graph_links(graph, members->items[0]);
    for (size_t i = 0; i < links->len; i++) {
        size_t linked = 1;
        while (linked < members->len &&
               graph_are_linked(graph, members->items[linked], links->items[i])) {
            linked++;
        }
        if (linked == members->len) {
            candidate_list_push(&found, (Candidate){links->items[i], linked});
        }
    }
    return found;
}
#endif

static void sort_candidates(const Graph *graph, CandidateList *found) {
    if (found->len < 2) {
        return;
    }
    /* This runs at every step of growing a clique, so avoid allocating. */
    SortItem small[STACK_SORT_ITEMS];
    bool is_small = found->len <= STACK_SORT_ITEMS;
    SortItem *order = is_small ? small : xreallocarray(NULL, found->len, sizeof(SortItem));
    for (size_t i = 0; i < found->len; i++) {
        Candidate candidate = found->items[i];
        order[i] = (SortItem){descending(candidate.group_links),
                              graph_links(graph, candidate.id)->len, candidate.id};
    }
    stable_sort(order, found->len);
    for (size_t i = 0; i < found->len; i++) {
        found->items[i] = (Candidate){order[i].value, descending(order[i].key)};
    }
    if (!is_small) {
        free(order);
    }
}

CandidateList find_candidates(const Graph *graph, const NodeList *members, size_t min_links) {
#ifdef OPTIMIZED
    if (min_links == members->len && members->len != 0) {
        CandidateList linked = find_linked_to_all(graph, members);
        sort_candidates(graph, &linked);
        return linked;
    }
#endif
    CandidateList found = count_links(graph, members);
    size_t kept = 0;
    for (size_t i = 0; i < found.len; i++) {
        if (found.items[i].group_links >= min_links) {
            found.items[kept++] = found.items[i];
        }
    }
    found.len = kept;
    sort_candidates(graph, &found);
    return found;
}

/* Put the first `count` ids in order of how many of each other they link to. */
static void rank_tied(const Graph *graph, NodeList *ids, size_t count) {
    /* A copy is not needed, but the Rust version makes one. Leaving it out would
     * make this an unfair comparison. */
    NodeList tied = node_list_clone(&(NodeList){ids->items, count, count});
    if (count < 2) {
        node_list_free(&tied);
        return;
    }
    SortItem *order = xreallocarray(NULL, count, sizeof(SortItem));
    for (size_t i = 0; i < count; i++) {
        NodeId id = ids->items[i];
        order[i] = (SortItem){descending(graph_links_into(graph, id, &tied)), 0, id};
    }
    stable_sort(order, count);
    for (size_t i = 0; i < count; i++) {
        ids->items[i] = order[i].value;
    }
    free(order);
    node_list_free(&tied);
}

NodeList ranked_candidates(const Graph *graph, const NodeList *members, size_t min_links) {
    CandidateList found = find_candidates(graph, members, min_links);
    NodeList ids = node_list_with_capacity(found.len);
    size_t tied = 0;
    for (size_t i = 0; i < found.len; i++) {
        node_list_push(&ids, found.items[i].id);
        /* Sorted by links, so those tied for the most are all at the front. */
        tied += found.items[i].group_links == found.items[0].group_links;
    }
    candidate_list_free(&found);
    rank_tied(graph, &ids, tied);
    return ids;
}

bool add_best(const Graph *graph, NodeList *clique) {
    NodeList ranked = ranked_candidates(graph, clique, clique->len);
    bool is_found = ranked.len != 0;
    if (is_found) {
        node_list_push(clique, ranked.items[0]);
    }
    node_list_free(&ranked);
    return is_found;
}

void add_all_best(const Graph *graph, NodeList *clique) {
    while (add_best(graph, clique)) {
    }
}

/* Returns false if the group has no eligible candidates. */
static bool grow_into(const Graph *graph, const Group *group, const GroupParams *params,
                      GroupList *found) {
    size_t min_links = params_min_links(params, group->members.len + 1);
    NodeList next = ranked_candidates(graph, &group->members, min_links);
    bool can_grow = next.len != 0;
    for (size_t i = 0; i < next.len; i++) {
        NodeList members = node_list_with_capacity(group->members.len + 1);
        for (size_t j = 0; j < group->members.len; j++) {
            node_list_push(&members, group->members.items[j]);
        }
        node_list_push(&members, next.items[i]);
        if (is_covered(found->items, found->len, &members)) {
            node_list_free(&members);
            continue;
        }
        Group larger = {str_from(str_slice(&group->name)), members};
        if (grow_into(graph, &larger, params, found)) {
            group_free(&larger);
        } else {
            group_list_push(found, larger);
        }
    }
    node_list_free(&next);
    return can_grow;
}

GroupList grow_all_ways(const Graph *graph, const Group *group, const GroupParams *params) {
    GroupList found = {0};
    grow_into(graph, group, params, &found);
    return found;
}
