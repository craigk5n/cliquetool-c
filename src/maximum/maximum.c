#include "../maximum.h"

#include <stdlib.h>

#include "../find.h"
#include "../log.h"
#include "../memory.h"
#include "../progress.h"
#include "deadline.h"
#include "prove.h"
#include "sample.h"

/* Sampling needs memory for the square of this. At this limit, it is 32 MB. */
enum { MAX_SAMPLED = 16 * 1024 };
/* Each has a different seed, and they are shared between the threads. */
enum { SAMPLES = 8 };
/* How many nodes each sample looks at, for each pair of nodes that could be in
 * the largest part. Small parts can be searched in full quickly anyway. */
enum { SAMPLE_WORK = 128 };

#define NO_PART SIZE_MAX

/* A graph split into a part for each node: the later nodes that it links to, in
 * an order that keeps the parts small. Every clique is in the part for its
 * first node.
 *
 * Here, cliques are kept as the numbers of the parts for their nodes. */
typedef struct {
    const Graph *graph;
    /* The node for each part. */
    NodeList order;
    /* The later nodes that each links to, as the numbers of their parts, highest
     * first. Using these avoids going through every link of a hub repeatedly. */
    NodeList *later;
    size_t highest_most;
} Parts;

/* The size of the largest clique that could be in a part. */
static size_t most_in_part(const Parts *parts, size_t part) {
    return 1 + parts->later[part].len;
}

static Parts split_graph(const Graph *graph) {
    Parts parts = {
        .graph = graph,
        .order = fewest_links_first(graph),
        .later = xcalloc(graph->len, sizeof(NodeList)),
    };
    size_t *position = xcalloc(graph->len, sizeof *position);
    for (size_t i = 0; i < graph->len; i++) {
        position[parts.order.items[i]] = i;
    }
    for (size_t i = graph->len; i-- > 0;) {
        const NodeList *links = graph_links(graph, parts.order.items[i]);
        for (size_t j = 0; j < links->len; j++) {
            if (position[links->items[j]] < i) {
                node_list_push(&parts.later[position[links->items[j]]], i);
            }
        }
    }
    free(position);
    for (size_t i = 0; i < graph->len; i++) {
        size_t most = most_in_part(&parts, i);
        parts.highest_most = most > parts.highest_most ? most : parts.highest_most;
    }
    return parts;
}

static void free_parts(Parts *parts) {
    for (size_t i = 0; i < parts->order.len; i++) {
        node_list_free(&parts->later[i]);
    }
    free(parts->later);
    node_list_free(&parts->order);
}

static int compare_ids(const void *a, const void *b) {
    NodeId left = *(const NodeId *)a;
    NodeId right = *(const NodeId *)b;
    return (left > right) - (left < right);
}

/* Sort the parts by how large a clique they could have, largest first. Those
 * that are equal keep their order. */
static size_t *largest_parts_first(const Parts *parts) {
    size_t count = parts->order.len;
    size_t *starts = xcalloc(parts->highest_most + 2, sizeof *starts);
    for (size_t i = 0; i < count; i++) {
        starts[parts->highest_most - most_in_part(parts, i) + 1]++;
    }
    for (size_t i = 1; i <= parts->highest_most; i++) {
        starts[i] += starts[i - 1];
    }
    size_t *sorted = xcalloc(count, sizeof *sorted);
    for (size_t i = 0; i < count; i++) {
        sorted[starts[parts->highest_most - most_in_part(parts, i)]++] = i;
    }
    free(starts);
    return sorted;
}

static bool links_to_all(const Parts *parts, size_t part, const NodeList *others) {
    NodeId id = parts->order.items[part];
    for (size_t i = 0; i < others->len; i++) {
        if (!graph_are_linked(parts->graph, id, parts->order.items[others->items[i]])) {
            return false;
        }
    }
    return true;
}

static void replace_if_larger(NodeList *best, NodeList *found) {
    if (found->len > best->len) {
        NodeList old = *best;
        *best = *found;
        *found = old;
    }
    node_list_free(found);
}

/* Grow a clique from each node by adding the last one that links to it all. This
 * is fast, and is often enough for sparse graphs. */
static NodeList grow_simply(const Parts *parts, Deadline *deadline) {
    NodeList best = {0};
    size_t *sorted = largest_parts_first(parts);
    for (size_t i = 0; i < parts->order.len; i++) {
        size_t part = sorted[i];
        /* There must be something to return, even if time is already up. */
        bool must_stop = best.len != 0 && deadline_has_passed(deadline);
        if (most_in_part(parts, part) <= best.len || must_stop) {
            break;
        }
        const NodeList *later = &parts->later[part];
        NodeList clique = {0};
        for (size_t j = 0; j < later->len; j++) {
            if (links_to_all(parts, later->items[j], &clique)) {
                node_list_push(&clique, later->items[j]);
            }
        }
        /* Everything in the part links to this. */
        node_list_push(&clique, part);
        replace_if_larger(&best, &clique);
    }
    free(sorted);
    return best;
}

typedef struct {
    const Matrix *matrix;
    size_t enough;
    Deadline *deadline;
    NodeList found[SAMPLES];
} Sampling;

static void run_sample(void *context, size_t index) {
    Sampling *sampling = context;
    uint64_t work = (uint64_t)SAMPLE_WORK * sampling->enough * sampling->enough;
    sampling->found[index] = sample_cliques(sampling->matrix, index + 1, work, sampling->enough,
                                            sampling->deadline);
}

static NodeList sample_parts(Pool *pool, const Parts *parts, Deadline *deadline) {
    NodeList best = grow_simply(parts, deadline);
    /* Anything before the first node that could be in a larger clique is not
     * needed. */
    size_t count = parts->order.len;
    size_t first = 0;
    while (first < count && most_in_part(parts, first) <= best.len) {
        first++;
    }
    if (first == count) {
        return best;
    }
    if (count - first > MAX_SAMPLED) {
        first = count - MAX_SAMPLED;
    }
    NodeList to_sample = node_list_with_capacity(count - first);
    for (size_t i = first; i < count; i++) {
        node_list_push(&to_sample, i);
    }
    uint32_t *numbers = xcalloc(count, sizeof *numbers);
    Matrix matrix = matrix_new(parts->later, to_sample, numbers);
    free(numbers);
    Sampling sampling = {&matrix, parts->highest_most, deadline, {{0}}};
    pool_run(pool, SAMPLES, run_sample, &sampling);
    for (size_t i = 0; i < SAMPLES; i++) {
        replace_if_larger(&best, &sampling.found[i]);
    }
    matrix_free(&matrix);
    return best;
}

/* A search of many parts for a clique of more than `size` nodes. */
typedef struct {
    const Parts *parts;
    size_t size;
    Deadline *deadline;
    /* The parts to search. */
    NodeList to_search;
    atomic_size_t next;
    /* The earliest part with a larger clique so far, or NO_PART. */
    atomic_size_t earliest;
    Progress progress;
    /* This protects `found`, which is from the part `found_in`. */
    pthread_mutex_t lock;
    NodeList found;
    size_t found_in;
} PartSearch;

typedef struct {
    PartSearch *search;
    size_t part;
} StopCheck;

static bool should_stop(void *context) {
    const StopCheck *check = context;
    return atomic_load_explicit(&check->search->earliest, memory_order_relaxed) < check->part ||
           deadline_has_passed(check->search->deadline);
}

/* Use a clique if it is from an earlier part than any other. */
static void record_found(PartSearch *search, size_t part, NodeList *members) {
    pthread_mutex_lock(&search->lock);
    if (part < search->found_in) {
        node_list_free(&search->found);
        search->found = *members;
        search->found_in = part;
        *members = (NodeList){0};
        atomic_store_explicit(&search->earliest, part, memory_order_relaxed);
    }
    pthread_mutex_unlock(&search->lock);
}

static void search_part(PartSearch *search, size_t part, Prover *prover, uint32_t *numbers) {
    const Parts *parts = search->parts;
    Matrix matrix = matrix_new(parts->later, node_list_clone(&parts->later[part]), numbers);
    StopCheck check = {search, part};
    NodeList members = {0};
    /* The node that the part is for is always in the clique too. */
    node_list_push(&members, part);
    if (find_larger_clique(prover, &matrix, search->size - 1, should_stop, &check, &members)) {
        record_found(search, part, &members);
    }
    node_list_free(&members);
    matrix_free(&matrix);
}

/* Each thread does this once. */
static void search_parts(void *context, size_t index) {
    (void)index;
    PartSearch *search = context;
    Prover *prover = prover_new();
    uint32_t *numbers = xcalloc(search->parts->order.len, sizeof *numbers);
    size_t next;
    while ((next = atomic_fetch_add_explicit(&search->next, 1, memory_order_relaxed)) <
           search->to_search.len) {
        size_t part = search->to_search.items[next];
        StopCheck check = {search, part};
        if (should_stop(&check)) {
            break;
        }
        search_part(search, part, prover, numbers);
        progress_step(&search->progress);
    }
    free(numbers);
    prover_free(prover);
}

/* Find the largest clique in the first part, from `first`, that has one of more
 * nodes than `best`, and replace `best`. Returns that part, or NO_PART. */
static size_t find_larger(Pool *pool, const Parts *parts, size_t first, Deadline *deadline,
                          NodeList *best) {
    PartSearch search = {
        .parts = parts,
        .size = best->len,
        .deadline = deadline,
        .earliest = NO_PART,
        .lock = PTHREAD_MUTEX_INITIALIZER,
        .found_in = NO_PART,
    };
    for (size_t part = first; part < parts->order.len; part++) {
        if (most_in_part(parts, part) > best->len) {
            node_list_push(&search.to_search, part);
        }
    }
    progress_start(&search.progress, search.to_search.len);
    pool_run(pool, pool_threads(pool), search_parts, &search);
    progress_finish(&search.progress, "Search");
    replace_if_larger(best, &search.found);
    node_list_free(&search.to_search);
    return search.found_in;
}

LargestClique find_largest_clique(Pool *pool, const Graph *graph, double time_limit) {
    Deadline deadline = {.end = time_limit > 0.0 ? seconds_now() + time_limit : INFINITY};
    Parts parts = split_graph(graph);
    NodeList best = sample_parts(pool, &parts, &deadline);
    log_info("Found a clique of %zu nodes", best.len);
    /* Use the earliest part with a larger clique, even if another thread finds
     * one in a later part sooner, then continue from there. This keeps the
     * result the same. */
    size_t part = NO_PART;
    while ((part = find_larger(pool, &parts, part + 1, &deadline, &best)) != NO_PART) {
        log_info("Found a clique of %zu nodes", best.len);
    }
    bool is_proven = !atomic_load(&deadline.was_used) || best.len >= parts.highest_most;
    for (size_t i = 0; i < best.len; i++) {
        best.items[i] = parts.order.items[best.items[i]];
    }
    free_parts(&parts);
    if (best.len != 0) {
        qsort(best.items, best.len, sizeof(NodeId), compare_ids);
    }
    return (LargestClique){best, is_proven};
}
