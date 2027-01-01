/* Hunting for as large a clique as possible, for as long as there is time. */

#include <pthread.h>
#include <stdlib.h>

#include "../log.h"
#include "../maximum.h"
#include "../memory.h"
#include "deadline.h"
#include "parts.h"
#include "sample.h"

/* How many nodes to look at when first sampling a part, for each pair of nodes in
 * it. This doubles each time that every part has been sampled. */
enum { PART_WORK = 16 };
enum { MAX_DOUBLINGS = 20 };

/* What the threads share. */
typedef struct {
    const Parts *parts;
    Deadline *deadline;
    /* For sampling every node that is needed at once. */
    const Unlinked *unlinked;
    /* For sampling one part at a time: all of them, and how many times one has
     * been taken. */
    const size_t *sorted;
    atomic_uint_fast64_t next;
    uint64_t seed;
    double start;
    /* The size of `best`, which can be checked without waiting for it. */
    atomic_size_t size;
    /* This protects `best`. */
    pthread_mutex_t lock;
    NodeList best;
} Hunt;

/* Make a seed for one thread that is unrelated to any other, and is not 0
 * (splitmix64). */
static uint64_t mix_seed(uint64_t seed, uint64_t thread) {
    uint64_t mixed = seed + (thread + 1) * UINT64_C(0x9e3779b97f4a7c15);
    mixed = (mixed ^ mixed >> 30) * UINT64_C(0xbf58476d1ce4e5b9);
    mixed = (mixed ^ mixed >> 27) * UINT64_C(0x94d049bb133111eb);
    mixed ^= mixed >> 31;
    return mixed != 0 ? mixed : 1;
}

static size_t largest_size(Hunt *hunt) {
    return atomic_load_explicit(&hunt->size, memory_order_relaxed);
}

static bool should_stop(void *context) {
    Hunt *hunt = context;
    return largest_size(hunt) >= hunt->parts->highest_most || deadline_has_passed(hunt->deadline);
}

static void log_clique(const Hunt *hunt, const NodeList *clique) {
    log_info("Found a clique of %zu nodes after %.1f s", clique->len,
             seconds_now() - hunt->start);
    if (!log_is_shown(LOG_DEBUG)) {
        return;
    }
    /* With this, nothing is lost if the program is stopped early. Names can have
     * spaces and commas in them. */
    Str text = {0};
    str_append(&text, slice_of("Its nodes are:"));
    for (size_t i = 0; i < clique->len; i++) {
        NodeId id = hunt->parts->order.items[clique->items[i]];
        str_append(&text, slice_of("\t"));
        str_append(&text, graph_name(hunt->parts->graph, id));
    }
    log_text(LOG_DEBUG, str_slice(&text));
    str_free(&text);
}

/* Keep a clique if it is the largest so far. */
static void record(void *context, const NodeList *clique) {
    Hunt *hunt = context;
    if (clique->len <= largest_size(hunt)) {
        return;
    }
    pthread_mutex_lock(&hunt->lock);
    if (clique->len > hunt->best.len) {
        node_list_free(&hunt->best);
        hunt->best = node_list_clone(clique);
        atomic_store_explicit(&hunt->size, clique->len, memory_order_relaxed);
        log_clique(hunt, clique);
    }
    pthread_mutex_unlock(&hunt->lock);
}

/* Each thread does this once. */
static void sample_together(void *context, size_t index) {
    Hunt *hunt = context;
    SampleCalls calls = {should_stop, record, hunt};
    NodeList found = sample_cliques(hunt->unlinked, mix_seed(hunt->seed, index), UINT64_MAX,
                                    hunt->parts->highest_most, calls);
    /* It has been recorded already. */
    node_list_free(&found);
}

typedef struct {
    Hunt *hunt;
    size_t part;
} PartSample;

static bool should_stop_part(void *context) {
    const PartSample *sample = context;
    return should_stop(sample->hunt);
}

static void record_in_part(void *context, const NodeList *others) {
    const PartSample *sample = context;
    NodeList clique = node_list_clone(others);
    /* The node that the part is for links to all of them. */
    node_list_push(&clique, sample->part);
    record(sample->hunt, &clique);
    node_list_free(&clique);
}

static void sample_part(Hunt *hunt, size_t part, uint64_t round, uint64_t seed,
                        uint32_t *numbers) {
    const NodeList *later = hunt->parts->later;
    Matrix matrix = matrix_new(later, node_list_clone(&later[part]), numbers);
    Unlinked unlinked = unlinked_new(&matrix, MAX_LISTED);
    size_t size = matrix.parts.len;
    uint64_t work = (uint64_t)PART_WORK * size * size
                    << (round < MAX_DOUBLINGS ? round : MAX_DOUBLINGS);
    PartSample sample = {hunt, part};
    SampleCalls calls = {should_stop_part, record_in_part, &sample};
    NodeList found = sample_cliques(&unlinked, seed, work, size, calls);
    node_list_free(&found);
    unlinked_free(&unlinked);
    matrix_free(&matrix);
}

/* Each thread does this once. Every clique is in one of the parts, so this
 * reaches all of a graph that is too large to sample at once. */
static void sample_each_part(void *context, size_t index) {
    (void)index;
    Hunt *hunt = context;
    size_t count = hunt->parts->order.len;
    uint32_t *numbers = xcalloc(count, sizeof *numbers);
    while (!should_stop(hunt)) {
        uint64_t next = atomic_fetch_add_explicit(&hunt->next, 1, memory_order_relaxed);
        size_t part = hunt->sorted[next % count];
        if (most_in_part(hunt->parts, part) > largest_size(hunt)) {
            sample_part(hunt, part, next / count, mix_seed(hunt->seed, next), numbers);
        }
    }
    free(numbers);
}

static void run_hunt(Pool *pool, Hunt *hunt) {
    const Parts *parts = hunt->parts;
    Matrix matrix;
    if (parts->order.len - first_needed(parts, hunt->best.len) > MAX_SAMPLED) {
        size_t *sorted = largest_parts_first(parts);
        hunt->sorted = sorted;
        pool_run(pool, pool_threads(pool), sample_each_part, hunt);
        free(sorted);
    } else if (matrix_to_sample(parts, hunt->best.len, &matrix)) {
        Unlinked unlinked = unlinked_new(&matrix, MAX_LISTED);
        hunt->unlinked = &unlinked;
        pool_run(pool, pool_threads(pool), sample_together, hunt);
        unlinked_free(&unlinked);
        matrix_free(&matrix);
    }
}

LargestClique hunt_for_clique(Pool *pool, const Graph *graph, double seconds, uint64_t seed) {
    Deadline deadline = {.end = seconds_now() + seconds};
    Parts parts = split_graph(graph);
    NodeList grown = grow_simply(&parts, &deadline);
    Hunt hunt = {
        .parts = &parts,
        .deadline = &deadline,
        .seed = seed,
        .start = seconds_now(),
        .size = grown.len,
        .lock = PTHREAD_MUTEX_INITIALIZER,
        .best = grown,
    };
    log_clique(&hunt, &grown);
    run_hunt(pool, &hunt);
    LargestClique largest =
        largest_clique(&parts, hunt.best, hunt.best.len >= parts.highest_most);
    free_parts(&parts);
    return largest;
}
