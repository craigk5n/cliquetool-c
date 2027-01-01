#include "grow.h"

#include <stdlib.h>

#include "expand.h"
#include "memory.h"

/* How many items to give each thread at a time. Threads do not see what the
 * others find until all are done, so more would mean more repeated work. */
enum { ITEMS_PER_THREAD = 4 };

/* Limits the repeated work if there are far more threads than processors. */
enum { MAX_BATCH_SIZE = 256 };

/* A starting point that is not part of a group known before its batch. */
typedef struct {
    NodeList first_step;
    /* What it grew into. Unused if it is part of a clique found from the same
     * item, in which case it has not been checked against the known groups. */
    NodeList clique;
    bool has_clique;
} Attempt;

typedef struct {
    Attempt *items;
    size_t len;
    size_t capacity;
} AttemptList;

/* The items being worked on, shared by all threads. */
typedef struct {
    const Graph *graph;
    StartSource source;
    size_t min_kept;
    const GroupList *known;
    Progress *progress;
    /* The index of the first item in the batch. */
    size_t first;
    /* The results for each item in the batch. */
    AttemptList *attempts;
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

/* Cliques are named once all are found and sorted. */
static Group unnamed(NodeList members) {
    return (Group){.members = members};
}

/* Try one starting point, taking ownership of it. */
static void try_start(const Batch *batch, NodeList start, GroupList *found,
                      AttemptList *attempts) {
    Attempt attempt = {.first_step = start};
    add_best(batch->graph, &attempt.first_step);
    if (!is_covered(found->items, found->len, &attempt.first_step)) {
        if (is_covered(batch->known->items, batch->known->len, &attempt.first_step)) {
            node_list_free(&attempt.first_step);
            return;
        }
        attempt.clique = node_list_clone(&attempt.first_step);
        attempt.has_clique = true;
        add_all_best(batch->graph, &attempt.clique);
        if (attempt.clique.len < batch->min_kept) {
            node_list_free(&attempt.first_step);
            node_list_free(&attempt.clique);
            return;
        }
        group_list_push(found, unnamed(node_list_clone(&attempt.clique)));
    }
    attempt_list_push(attempts, attempt);
}

static void try_item(void *context, size_t index) {
    const Batch *batch = context;
    const StartSource *source = &batch->source;
    StartList starts = source->starts(batch->graph, source->items, batch->first + index);
    GroupList found = {0};
    AttemptList attempts = {0};
    for (size_t i = 0; i < starts.len; i++) {
        try_start(batch, starts.items[i], &found, &attempts);
    }
    free(starts.items);
    group_list_free(&found);
    batch->attempts[index] = attempts;
    progress_step(batch->progress);
}

/* Add the clique from an attempt to `known`, unless it turns out to be part of
 * a group added before it. The first `already_checked` groups were known before
 * the batch. Takes ownership of the attempt. */
static void accept(const Graph *graph, Attempt attempt, size_t already_checked, size_t min_kept,
                   GroupList *known) {
    NodeList *first_step = &attempt.first_step;
    bool is_dropped = is_covered(known->items + already_checked, known->len - already_checked,
                                 first_step);
    if (!is_dropped && !attempt.has_clique) {
        /* The clique that this was part of has been dropped. */
        is_dropped = is_covered(known->items, already_checked, first_step);
        if (!is_dropped) {
            attempt.clique = *first_step;
            *first_step = (NodeList){0};
            add_all_best(graph, &attempt.clique);
        }
    }
    if (!is_dropped && attempt.clique.len >= min_kept) {
        group_list_push(known, unnamed(attempt.clique));
    } else {
        node_list_free(&attempt.clique);
    }
    node_list_free(first_step);
}

static void accept_batch(const Batch *batch, size_t count, GroupList *known) {
    size_t already_checked = known->len;
    for (size_t i = 0; i < count; i++) {
        AttemptList *attempts = &batch->attempts[i];
        for (size_t j = 0; j < attempts->len; j++) {
            accept(batch->graph, attempts->items[j], already_checked, batch->min_kept, known);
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
    Batch batch = {
        .graph = graph,
        .source = source,
        .min_kept = min_kept,
        .known = known,
        .progress = progress,
        .attempts = xcalloc(batch_size, sizeof(AttemptList)),
    };
    for (; batch.first < source.count; batch.first += batch_size) {
        size_t remaining = source.count - batch.first;
        size_t count = remaining < batch_size ? remaining : batch_size;
        pool_run(pool, count, try_item, &batch);
        accept_batch(&batch, count, known);
    }
    free(batch.attempts);
}
