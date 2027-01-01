/* Finding every clique, using the Bron-Kerbosch algorithm. */

#include <stdlib.h>

#include "find.h"
#include "log.h"
#include "memory.h"
#include "progress.h"

/* Nodes by number of remaining links. A node is added again each time its
 * number drops, so it can also be in higher buckets that are out of date. */
typedef struct {
    NodeList *lists;
    size_t count;
} Buckets;

static Buckets fill_buckets(const Graph *graph, size_t *remaining) {
    size_t most = 0;
    for (NodeId id = 0; id < graph->len; id++) {
        remaining[id] = graph_links(graph, id)->len;
        most = remaining[id] > most ? remaining[id] : most;
    }
    Buckets buckets = {xcalloc(most + 1, sizeof(NodeList)), most + 1};
    for (NodeId id = 0; id < graph->len; id++) {
        node_list_push(&buckets.lists[remaining[id]], id);
    }
    return buckets;
}

/* Order nodes by repeatedly taking the one with the fewest links to those not
 * yet taken. This leaves few later nodes to try for each, even for hubs. */
static NodeList fewest_links_first(const Graph *graph) {
    size_t *remaining = xcalloc(graph->len, sizeof *remaining);
    bool *taken = xcalloc(graph->len, sizeof *taken);
    Buckets buckets = fill_buckets(graph, remaining);
    NodeList order = node_list_with_capacity(graph->len);
    size_t fewest = 0;
    while (fewest < buckets.count) {
        NodeList *bucket = &buckets.lists[fewest];
        if (bucket->len == 0) {
            fewest++;
            continue;
        }
        NodeId id = bucket->items[--bucket->len];
        if (taken[id]) {
            continue;
        }
        taken[id] = true;
        node_list_push(&order, id);
        const NodeList *links = graph_links(graph, id);
        for (size_t i = 0; i < links->len; i++) {
            NodeId linked = links->items[i];
            if (!taken[linked]) {
                remaining[linked]--;
                node_list_push(&buckets.lists[remaining[linked]], linked);
            }
        }
        fewest = fewest == 0 ? 0 : fewest - 1;
    }
    for (size_t i = 0; i < buckets.count; i++) {
        node_list_free(&buckets.lists[i]);
    }
    free(buckets.lists);
    free(taken);
    free(remaining);
    return order;
}

/* The nodes that link to all of a clique, while finding the ways to grow it. */
typedef struct {
    /* Nodes in `untried` that are to be added to the clique in turn. */
    NodeList to_try;
    /* The position in `to_try` of the next one. */
    size_t next;
    NodeList untried;
    /* Cliques that include any of these have already been found. */
    NodeList tried;
} Level;

/* The search for the cliques found from one node.
 *
 * This keeps its own stack of levels, one for each node added. Recursion could
 * overflow the stack of a thread for a large clique. */
typedef struct {
    const Graph *graph;
    size_t min_size;
    /* The clique being grown. */
    NodeList clique;
    GroupList found;
    Level *levels;
    size_t level_count;
    size_t level_capacity;
} Search;

/* The node that links to the most of `untried`, or NO_ID if there are no nodes.
 * Stops early at one that links to all it can, which saves a lot of time in
 * large cliques. */
static NodeId most_linked(const Graph *graph, const NodeList *untried, const NodeList *tried) {
    NodeId best = NO_ID;
    size_t most = 0;
    for (size_t i = 0; i < untried->len + tried->len; i++) {
        bool is_untried = i < untried->len;
        NodeId id = is_untried ? untried->items[i] : tried->items[i - untried->len];
        size_t links = graph_links_into(graph, id, untried);
        if (best == NO_ID || links > most) {
            best = id;
            most = links;
        }
        if (links + is_untried == untried->len) {
            break;
        }
    }
    return best;
}

/* The nodes among `ids` that link to `id`, or those that do not. */
static NodeList filter_linked(const Graph *graph, NodeId id, const NodeList *ids, bool is_linked) {
    NodeList result = {0};
    for (size_t i = 0; i < ids->len; i++) {
        if (graph_are_linked(graph, id, ids->items[i]) == is_linked) {
            node_list_push(&result, ids->items[i]);
        }
    }
    return result;
}

static void push_level(Search *search, Level level) {
    if (search->level_count == search->level_capacity) {
        search->level_capacity = grown_capacity(search->level_capacity, search->level_count + 1);
        search->levels = xreallocarray(search->levels, search->level_capacity, sizeof(Level));
    }
    search->levels[search->level_count++] = level;
}

static void free_level(Level *level) {
    node_list_free(&level->to_try);
    node_list_free(&level->untried);
    node_list_free(&level->tried);
}

/* Choose which nodes to add to the current clique. Returns false if there is
 * nothing to add, after recording the clique if it is complete. Takes ownership
 * of the lists. */
static bool open_level(Search *search, NodeList untried, NodeList tried) {
    Level level = {.untried = untried, .tried = tried};
    if (search->clique.len + untried.len < search->min_size) {
        free_level(&level);
        return false;
    }
    /* A clique without the pivot or any node it is not linked to could still
     * have the pivot added, so only those need to be tried. */
    NodeId pivot = most_linked(search->graph, &untried, &tried);
    if (pivot == NO_ID) {
        /* Cliques are named once all are found and sorted. */
        group_list_push(&search->found, (Group){.members = node_list_clone(&search->clique)});
        free_level(&level);
        return false;
    }
    level.to_try = filter_linked(search->graph, pivot, &untried, false);
    push_level(search, level);
    return true;
}

static void remove_id(NodeList *list, NodeId id) {
    size_t kept = 0;
    for (size_t i = 0; i < list->len; i++) {
        if (list->items[i] != id) {
            list->items[kept++] = list->items[i];
        }
    }
    list->len = kept;
}

/* Find every way of growing the clique, given the nodes that link to it. */
static void run_search(Search *search, NodeList untried, NodeList tried) {
    open_level(search, untried, tried);
    while (search->level_count != 0) {
        Level *level = &search->levels[search->level_count - 1];
        if (level->next == level->to_try.len) {
            free_level(level);
            search->level_count--;
            search->clique.len--;
            continue;
        }
        NodeId id = level->to_try.items[level->next++];
        NodeList next_untried = filter_linked(search->graph, id, &level->untried, true);
        NodeList next_tried = filter_linked(search->graph, id, &level->tried, true);
        remove_id(&level->untried, id);
        node_list_push(&level->tried, id);
        node_list_push(&search->clique, id);
        /* This can move the levels, so `level` is no longer valid. */
        if (!open_level(search, next_untried, next_tried)) {
            search->clique.len--;
        }
    }
}

typedef struct {
    const Graph *graph;
    size_t min_size;
    const NodeList *order;
    /* Where each node is in `order`. */
    const size_t *position;
    /* The cliques found from each node in `order`. */
    GroupList *found;
    Progress *progress;
} ExactSearch;

static void search_from(void *context, size_t index) {
    const ExactSearch *exact = context;
    NodeId id = exact->order->items[index];
    /* Each clique is found from whichever member comes first in the order. */
    const NodeList *links = graph_links(exact->graph, id);
    NodeList later = {0};
    NodeList earlier = {0};
    for (size_t i = 0; i < links->len; i++) {
        bool is_later = exact->position[links->items[i]] > index;
        node_list_push(is_later ? &later : &earlier, links->items[i]);
    }
    Search search = {.graph = exact->graph, .min_size = exact->min_size};
    node_list_push(&search.clique, id);
    run_search(&search, later, earlier);
    node_list_free(&search.clique);
    free(search.levels);
    exact->found[index] = search.found;
    progress_step(exact->progress);
}

/* Join lists in order, taking ownership of their contents. */
static GroupList join_lists(GroupList *lists, size_t count) {
    size_t total = 0;
    for (size_t i = 0; i < count; i++) {
        total += lists[i].len;
    }
    GroupList joined = {xreallocarray(NULL, total, sizeof(Group)), 0, total};
    for (size_t i = 0; i < count; i++) {
        for (size_t j = 0; j < lists[i].len; j++) {
            group_list_push(&joined, lists[i].items[j]);
        }
        free(lists[i].items);
    }
    return joined;
}

GroupList find_all_cliques(Pool *pool, const Graph *graph, size_t min_size) {
    log_info("Finding all complete groups...");
    NodeList order = fewest_links_first(graph);
    size_t *position = xcalloc(graph->len, sizeof *position);
    for (size_t i = 0; i < order.len; i++) {
        position[order.items[i]] = i;
    }
    Progress progress;
    progress_start(&progress, order.len);
    ExactSearch exact = {
        .graph = graph,
        .min_size = min_size < 2 ? 2 : min_size,
        .order = &order,
        .position = position,
        .found = xcalloc(order.len, sizeof(GroupList)),
        .progress = &progress,
    };
    pool_run(pool, order.len, search_from, &exact);
    GroupList found = join_lists(exact.found, order.len);
    progress_finish(&progress, "Find");
    log_debug("Found %zu groups", found.len);
    free(exact.found);
    free(position);
    node_list_free(&order);
    sort_by_size(&found);
    rename_groups(&found, slice_of("cliquetoolDense"));
    return found;
}
