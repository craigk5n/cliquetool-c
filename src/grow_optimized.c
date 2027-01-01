/* A faster replacement for grow.c, used by `make OPTIMIZED=1`.
 *
 * This grows the same cliques in the same order as grow.c, so the results are
 * the same. What differs is how it answers two questions:
 *
 * - Is this clique part of a known group? grow.c looks through every group.
 *   This looks only at those that include one of the clique's nodes.
 * - Which node is best to add next? grow.c counts links again at each step. Here
 *   the links between the neighbors of one node are stored as bits, and adding a
 *   node to a clique only removes candidates. */

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "expand.h"
#include "grow.h"
#include "memory.h"

/* These are the same as in grow.c. They do not affect the results. */
enum { ITEMS_PER_THREAD = 4 };
enum { MAX_BATCH_SIZE = 256 };

enum { WORD_BITS = 64 };

/* The most neighbors to store rows for, as they take memory in proportion to
 * the square of this. At this limit, they take 32 MB for each thread. Tests can
 * set it to 0. */
#ifndef MAX_STORED
#define MAX_STORED (16 * 1024)
#endif

/* Use the processor's instruction for counting bits if it has one. */
#if defined(__x86_64__) && !defined(__SANITIZE_THREAD__) && !defined(__SANITIZE_ADDRESS__)
#define COUNTS_BITS __attribute__((target_clones("popcnt", "default")))
#else
#define COUNTS_BITS
#endif

/* The known groups that each node is in, as positions in ascending order. */
typedef struct {
    NodeList *groups_of;
    size_t node_count;
} GroupIndex;

/* The links between the neighbors of one node, and space to grow cliques that
 * include that node. Each thread uses its own. */
typedef struct Neighborhood {
    /* The node, or NO_ID at first. */
    NodeId center;
    /* Its neighbors. A "position" is a place in this list. */
    const NodeList *neighbors;
    /* The position of each node in the graph, or NO_POSITION. */
    uint32_t *positions;
    /* A row of bits for each neighbor, for the neighbors it links to. If there
     * are too many to store, this is space for one, filled in when needed. */
    uint64_t *rows;
    size_t rows_capacity;
    bool is_stored;
    size_t words;
    /* The neighbors that link to every node in the current clique. */
    uint64_t *candidates;
    size_t candidates_capacity;
    /* The next one that is not in use. */
    struct Neighborhood *next;
} Neighborhood;

#define NO_POSITION UINT32_MAX

/* These are the same as in grow.c. */
typedef struct {
    NodeList first_step;
    NodeList clique;
    bool has_clique;
} Attempt;

typedef struct {
    Attempt *items;
    size_t len;
    size_t capacity;
} AttemptList;

typedef struct {
    const Graph *graph;
    StartSource source;
    size_t min_kept;
    const GroupList *known;
    const GroupIndex *index;
    Progress *progress;
    size_t first;
    AttemptList *attempts;
    /* Protects `unused`. */
    pthread_mutex_t lock;
    Neighborhood *unused;
} Batch;

void start_list_push(StartList *list, NodeList start) {
    if (list->len == list->capacity) {
        list->capacity = grown_capacity(list->capacity, list->len + 1);
        list->items = xreallocarray(list->items, list->capacity, sizeof(NodeList));
    }
    list->items[list->len++] = start;
}

static void attempt_list_push(AttemptList *list, Attempt attempt) {
    if (list->len == list->capacity) {
        list->capacity = grown_capacity(list->capacity, list->len + 1);
        list->items = xreallocarray(list->items, list->capacity, sizeof(Attempt));
    }
    list->items[list->len++] = attempt;
}

/* The index of known groups. */

static void index_group(GroupIndex *index, const NodeList *members, size_t group) {
    for (size_t i = 0; i < members->len; i++) {
        node_list_push(&index->groups_of[members->items[i]], group);
    }
}

static GroupIndex index_groups(const Graph *graph, const GroupList *groups) {
    GroupIndex index = {xcalloc(graph->len, sizeof(NodeList)), graph->len};
    for (size_t i = 0; i < groups->len; i++) {
        index_group(&index, &groups->items[i].members, i);
    }
    return index;
}

static void free_index(GroupIndex *index) {
    for (size_t i = 0; i < index->node_count; i++) {
        node_list_free(&index->groups_of[i]);
    }
    free(index->groups_of);
}

static bool has_all(const NodeList *group, const NodeList *members) {
    for (size_t i = 0; i < members->len; i++) {
        if (!contains_id(group, members->items[i])) {
            return false;
        }
    }
    return true;
}

/* Are all of `members` in a known group from position `start` up to `end`? */
static bool is_known(const GroupIndex *index, const GroupList *known, size_t start, size_t end,
                     const NodeList *members) {
    /* Any such group is listed for every member, so use the shortest list. */
    const NodeList *groups = &index->groups_of[members->items[0]];
    for (size_t i = 1; i < members->len; i++) {
        const NodeList *other = &index->groups_of[members->items[i]];
        groups = other->len < groups->len ? other : groups;
    }
    for (size_t i = groups->len; i-- > 0 && groups->items[i] >= start;) {
        size_t group = groups->items[i];
        if (group < end && has_all(&known->items[group].members, members)) {
            return true;
        }
    }
    return false;
}

/* Neighborhoods. */

static void set_bit(uint64_t *bits, size_t position) {
    bits[position / WORD_BITS] |= UINT64_C(1) << position % WORD_BITS;
}

static uint64_t *reserve_words(uint64_t *words, size_t *capacity, size_t needed) {
    if (needed <= *capacity) {
        return words;
    }
    free(words);
    *capacity = grown_capacity(*capacity, needed);
    return xreallocarray(NULL, *capacity, sizeof(uint64_t));
}

static Neighborhood *new_neighborhood(const Graph *graph) {
    Neighborhood *area = xcalloc(1, sizeof *area);
    area->center = NO_ID;
    area->positions = xreallocarray(NULL, graph->len, sizeof *area->positions);
    memset(area->positions, 0xff, graph->len * sizeof *area->positions);
    return area;
}

static void free_neighborhoods(Neighborhood *area) {
    while (area != NULL) {
        Neighborhood *next = area->next;
        free(area->positions);
        free(area->rows);
        free(area->candidates);
        free(area);
        area = next;
    }
}

static Neighborhood *take_neighborhood(Batch *batch) {
    pthread_mutex_lock(&batch->lock);
    Neighborhood *area = batch->unused;
    if (area != NULL) {
        batch->unused = area->next;
    }
    pthread_mutex_unlock(&batch->lock);
    return area != NULL ? area : new_neighborhood(batch->graph);
}

static void return_neighborhood(Batch *batch, Neighborhood *area) {
    pthread_mutex_lock(&batch->lock);
    area->next = batch->unused;
    batch->unused = area;
    pthread_mutex_unlock(&batch->lock);
}

/* Set the bits for the neighbor at `position` in a row of zeros. */
static void fill_row(const Neighborhood *area, const Graph *graph, size_t position,
                     uint64_t *row) {
    const NodeList *links = graph_links(graph, area->neighbors->items[position]);
    for (size_t i = 0; i < links->len; i++) {
        uint32_t linked = area->positions[links->items[i]];
        if (linked != NO_POSITION) {
            set_bit(row, linked);
        }
    }
}

/* Move to the neighbors of another node. */
static void move_to(Neighborhood *area, const Graph *graph, NodeId center) {
    if (area->center == center) {
        return;
    }
    for (size_t i = 0; area->neighbors != NULL && i < area->neighbors->len; i++) {
        area->positions[area->neighbors->items[i]] = NO_POSITION;
    }
    const NodeList *neighbors = graph_links(graph, center);
    area->center = center;
    area->neighbors = neighbors;
    area->words = (neighbors->len + WORD_BITS - 1) / WORD_BITS;
    area->is_stored = neighbors->len <= MAX_STORED;
    size_t total = area->is_stored ? neighbors->len * area->words : area->words;
    area->rows = reserve_words(area->rows, &area->rows_capacity, total);
    area->candidates =
        reserve_words(area->candidates, &area->candidates_capacity, area->words);
    memset(area->rows, 0, total * sizeof(uint64_t));
    for (size_t i = 0; i < neighbors->len; i++) {
        area->positions[neighbors->items[i]] = (uint32_t)i;
    }
    for (size_t i = 0; area->is_stored && i < neighbors->len; i++) {
        fill_row(area, graph, i, area->rows + i * area->words);
    }
}

/* Rule out candidates that do not link to the neighbor at `position`. */
static void require_link(Neighborhood *area, const Graph *graph, size_t position) {
    uint64_t *row = area->rows;
    if (area->is_stored) {
        row += position * area->words;
    } else {
        memset(row, 0, area->words * sizeof(uint64_t));
        fill_row(area, graph, position, row);
    }
    for (size_t i = 0; i < area->words; i++) {
        area->candidates[i] &= row[i];
    }
}

/* Find the candidates for a clique, which must start with a node that links to
 * all the rest. */
static void start_clique(Neighborhood *area, const Graph *graph, const NodeList *clique) {
    move_to(area, graph, clique->items[0]);
    memset(area->candidates, 0xff, area->words * sizeof(uint64_t));
    if (area->words > 0) {
        /* There are no bits for positions after the last. */
        area->candidates[area->words - 1] >>= area->words * WORD_BITS - area->neighbors->len;
    }
    for (size_t i = 1; i < clique->len; i++) {
        require_link(area, graph, area->positions[clique->items[i]]);
    }
}

/* Count the candidates that a node links to, without using its row. */
static size_t count_linked_candidates(const Neighborhood *area, const NodeList *links) {
    size_t count = 0;
    for (size_t i = 0; i < links->len; i++) {
        uint32_t position = area->positions[links->items[i]];
        if (position != NO_POSITION) {
            count += area->candidates[position / WORD_BITS] >> position % WORD_BITS & 1;
        }
    }
    return count;
}

/* The position of the candidate that links to the most others. Of those tied,
 * the one with the fewest links overall, then the first. Returns NO_POSITION if
 * there are none. This is the same choice as ranked_candidates makes. */
COUNTS_BITS
static uint32_t best_position(const Neighborhood *area, const Graph *graph) {
    uint32_t best = NO_POSITION;
    size_t most = 0;
    size_t fewest_overall = 0;
    for (size_t i = 0; i < area->words; i++) {
        for (uint64_t bits = area->candidates[i]; bits != 0; bits &= bits - 1) {
            size_t position = i * WORD_BITS + (size_t)__builtin_ctzll(bits);
            const NodeList *all_links = graph_links(graph, area->neighbors->items[position]);
            size_t links = 0;
            if (area->is_stored) {
                const uint64_t *row = area->rows + position * area->words;
                for (size_t j = 0; j < area->words; j++) {
                    links += (size_t)__builtin_popcountll(row[j] & area->candidates[j]);
                }
            } else {
                links = count_linked_candidates(area, all_links);
            }
            if (best != NO_POSITION && links < most) {
                continue;
            }
            size_t overall = all_links->len;
            if (best == NO_POSITION || links > most || overall < fewest_overall) {
                best = (uint32_t)position;
                most = links;
                fewest_overall = overall;
            }
        }
    }
    return best;
}

/* Add the best candidate to the current clique. Returns false if there is none. */
static bool add_best_neighbor(Neighborhood *area, const Graph *graph, NodeList *clique) {
    uint32_t position = best_position(area, graph);
    if (position == NO_POSITION) {
        return false;
    }
    node_list_push(clique, area->neighbors->items[position]);
    require_link(area, graph, position);
    return true;
}

/* The search. The steps are the same as in grow.c. */

static void try_start(const Batch *batch, Neighborhood *area, NodeList start, GroupList *found,
                      AttemptList *attempts) {
    Attempt attempt = {.first_step = start};
    start_clique(area, batch->graph, &attempt.first_step);
    add_best_neighbor(area, batch->graph, &attempt.first_step);
    if (!is_covered(found->items, found->len, &attempt.first_step)) {
        if (is_known(batch->index, batch->known, 0, batch->known->len, &attempt.first_step)) {
            node_list_free(&attempt.first_step);
            return;
        }
        attempt.clique = node_list_clone(&attempt.first_step);
        attempt.has_clique = true;
        while (add_best_neighbor(area, batch->graph, &attempt.clique)) {
        }
        if (attempt.clique.len < batch->min_kept) {
            node_list_free(&attempt.first_step);
            node_list_free(&attempt.clique);
            return;
        }
        /* Borrowed, as `found` does not outlive the attempts. */
        group_list_push(found, (Group){.members = attempt.clique});
    }
    attempt_list_push(attempts, attempt);
}

static void try_item(void *context, size_t index) {
    Batch *batch = context;
    const StartSource *source = &batch->source;
    StartList starts = source->starts(batch->graph, source->items, batch->first + index);
    Neighborhood *area = take_neighborhood(batch);
    GroupList found = {0};
    AttemptList attempts = {0};
    for (size_t i = 0; i < starts.len; i++) {
        try_start(batch, area, starts.items[i], &found, &attempts);
    }
    return_neighborhood(batch, area);
    free(starts.items);
    free(found.items);
    batch->attempts[index] = attempts;
    progress_step(batch->progress);
}

static void accept(const Batch *batch, Attempt attempt, size_t already_checked, GroupList *known,
                   GroupIndex *index) {
    NodeList *first_step = &attempt.first_step;
    bool is_dropped = is_known(index, known, already_checked, known->len, first_step);
    if (!is_dropped && !attempt.has_clique) {
        /* The clique that this was part of has been dropped. */
        is_dropped = is_known(index, known, 0, already_checked, first_step);
        if (!is_dropped) {
            attempt.clique = *first_step;
            *first_step = (NodeList){0};
            add_all_best(batch->graph, &attempt.clique);
        }
    }
    if (!is_dropped && attempt.clique.len >= batch->min_kept) {
        index_group(index, &attempt.clique, known->len);
        group_list_push(known, (Group){.members = attempt.clique});
    } else {
        node_list_free(&attempt.clique);
    }
    node_list_free(first_step);
}

static void accept_batch(const Batch *batch, size_t count, GroupList *known, GroupIndex *index) {
    size_t already_checked = known->len;
    for (size_t i = 0; i < count; i++) {
        AttemptList *attempts = &batch->attempts[i];
        for (size_t j = 0; j < attempts->len; j++) {
            accept(batch, attempts->items[j], already_checked, known, index);
        }
        free(attempts->items);
        *attempts = (AttemptList){0};
    }
}

static size_t batch_size_for(size_t threads) {
    if (threads == 1) {
        return 1;
    }
    size_t size = threads * ITEMS_PER_THREAD;
    return size < MAX_BATCH_SIZE ? size : MAX_BATCH_SIZE;
}

void grow_cliques(Pool *pool, const Graph *graph, StartSource source, size_t min_kept,
                  GroupList *known, Progress *progress) {
    size_t batch_size = batch_size_for(pool_threads(pool));
    GroupIndex index = index_groups(graph, known);
    Batch batch = {
        .graph = graph,
        .source = source,
        .min_kept = min_kept,
        .known = known,
        .index = &index,
        .progress = progress,
        .attempts = xcalloc(batch_size, sizeof(AttemptList)),
    };
    pthread_mutex_init(&batch.lock, NULL);
    for (; batch.first < source.count; batch.first += batch_size) {
        size_t remaining = source.count - batch.first;
        size_t count = remaining < batch_size ? remaining : batch_size;
        pool_run(pool, count, try_item, &batch);
        accept_batch(&batch, count, known, &index);
    }
    pthread_mutex_destroy(&batch.lock);
    free_neighborhoods(batch.unused);
    free(batch.attempts);
    free_index(&index);
}
