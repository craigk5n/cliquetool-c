#include "../maximum.h"

#include <stdlib.h>

#include "../log.h"
#include "../memory.h"
#include "../progress.h"
#include "deadline.h"
#include "parts.h"
#include "prove.h"
#include "sample.h"

/* Each has a different seed, and they are shared between the threads. */
enum { SAMPLES = 8 };
/* How many nodes each sample looks at, for each pair of nodes that could be in
 * the largest part. Small parts can be searched in full quickly anyway. */
enum { SAMPLE_WORK = 128 };

#define NO_PART SIZE_MAX

typedef struct {
    const Unlinked *unlinked;
    size_t enough;
    Deadline *deadline;
    NodeList found[SAMPLES];
} Sampling;

static bool is_out_of_time(void *context) {
    const Sampling *sampling = context;
    return deadline_has_passed(sampling->deadline);
}

static void run_sample(void *context, size_t index) {
    Sampling *sampling = context;
    uint64_t work = (uint64_t)SAMPLE_WORK * sampling->enough * sampling->enough;
    SampleCalls calls = {.should_stop = is_out_of_time, .context = sampling};
    sampling->found[index] =
        sample_cliques(sampling->unlinked, index + 1, work, sampling->enough, calls);
}

static NodeList sample_parts(Pool *pool, const Parts *parts, Deadline *deadline) {
    NodeList best = grow_simply(parts, deadline);
    Matrix matrix;
    if (!matrix_to_sample(parts, best.len, &matrix)) {
        return best;
    }
    Unlinked unlinked = unlinked_new(&matrix, MAX_LISTED);
    Sampling sampling = {&unlinked, parts->highest_most, deadline, {{0}}};
    pool_run(pool, SAMPLES, run_sample, &sampling);
    for (size_t i = 0; i < SAMPLES; i++) {
        replace_if_larger(&best, &sampling.found[i]);
    }
    unlinked_free(&unlinked);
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
    LargestClique largest = largest_clique(&parts, best, is_proven);
    free_parts(&parts);
    return largest;
}
