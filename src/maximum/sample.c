#include "sample.h"

#include <stdlib.h>

#include "../memory.h"

/* Start again from another node after this many steps with no improvement. */
enum { MAX_IDLE_STEPS = 10000 };
/* How many steps a removed node must stay out for, at least. */
enum { MIN_TABU_STEPS = 7 };
enum { STEPS_PER_CHECK = 1024 };

Unlinked unlinked_new(const Matrix *matrix, size_t max_listed) {
    Unlinked unlinked = {.matrix = matrix};
    size_t size = matrix->parts.len;
    if (size > max_listed) {
        return unlinked;
    }
    size_t links = 0;
    for (size_t i = 0; i < size * matrix->words; i++) {
        links += (size_t)__builtin_popcountll(matrix->rows[i]);
    }
    unlinked.starts = xcalloc(size + 1, sizeof(size_t));
    /* This has room for each node too, which keeps it from being empty. */
    unlinked.items = xcalloc(size * size - links + 1, sizeof(uint32_t));
    size_t len = 0;
    for (size_t node = 0; node < size; node++) {
        const uint64_t *row = matrix_row(matrix, node);
        for (size_t other = 0; other < size; other++) {
            bool is_linked = row[other / WORD_BITS] >> other % WORD_BITS & 1;
            if (!is_linked && other != node) {
                unlinked.items[len++] = (uint32_t)other;
            }
        }
        unlinked.starts[node + 1] = len;
    }
    return unlinked;
}

void unlinked_free(Unlinked *unlinked) {
    free(unlinked->starts);
    free(unlinked->items);
}

/* A set that can quickly add, remove, and choose at random. */
typedef struct {
    uint32_t *items;
    size_t len;
    /* Where each number is in `items`, if it is. */
    uint32_t *positions;
} Choices;

/* A clique being changed, and how every other node relates to it. */
typedef struct {
    const Unlinked *unlinked;
    Choices clique;
    /* Nodes that link to all of the clique. */
    Choices addable;
    /* Nodes that link to all of the clique but one. */
    Choices swappable;
    /* How many members of the clique each node does not link to. */
    uint32_t *missing;
    /* Those members combined with exclusive or. If there is one, this is it. */
    uint32_t *missing_members;
    /* The step at which each node can be added again. */
    uint64_t *allowed_from;
    uint64_t step;
    uint64_t random;
    /* How many nodes have been looked at, as a measure of time. */
    uint64_t work;
} Walk;

/* A number below `limit`, which must be below 2^32. These are the same each time
 * (xorshift64*). */
static size_t random_below(Walk *walk, size_t limit) {
    walk->random ^= walk->random >> 12;
    walk->random ^= walk->random << 25;
    walk->random ^= walk->random >> 27;
    uint64_t high = walk->random * UINT64_C(0x2545f4914f6cdd1d) >> 32;
    return (size_t)(high * limit >> 32);
}

static Choices choices_new(size_t size) {
    return (Choices){
        .items = xcalloc(size, sizeof(uint32_t)),
        .positions = xcalloc(size, sizeof(uint32_t)),
    };
}

static void choices_free(Choices *choices) {
    free(choices->items);
    free(choices->positions);
}

static void choices_insert(Choices *choices, size_t item) {
    choices->positions[item] = (uint32_t)choices->len;
    choices->items[choices->len++] = (uint32_t)item;
}

static void choices_remove(Choices *choices, size_t item) {
    uint32_t position = choices->positions[item];
    uint32_t moved = choices->items[--choices->len];
    choices->items[position] = moved;
    choices->positions[moved] = position;
}

static Walk walk_new(const Unlinked *unlinked, uint64_t seed) {
    size_t size = unlinked->matrix->parts.len;
    Walk walk = {
        .unlinked = unlinked,
        .clique = choices_new(size),
        .addable = choices_new(size),
        .swappable = choices_new(size),
        .missing = xcalloc(size, sizeof(uint32_t)),
        .missing_members = xcalloc(size, sizeof(uint32_t)),
        .allowed_from = xcalloc(size, sizeof(uint64_t)),
        .random = seed,
    };
    for (size_t i = 0; i < size; i++) {
        choices_insert(&walk.addable, i);
    }
    return walk;
}

static void walk_free(Walk *walk) {
    choices_free(&walk->clique);
    choices_free(&walk->addable);
    choices_free(&walk->swappable);
    free(walk->missing);
    free(walk->missing_members);
    free(walk->allowed_from);
}

static void now_missing(Walk *walk, size_t other, size_t node) {
    walk->missing_members[other] ^= (uint32_t)node;
    switch (++walk->missing[other]) {
    case 1:
        choices_remove(&walk->addable, other);
        choices_insert(&walk->swappable, other);
        break;
    case 2:
        choices_remove(&walk->swappable, other);
        break;
    default:
        break;
    }
}

static void no_longer_missing(Walk *walk, size_t other, size_t node) {
    walk->missing_members[other] ^= (uint32_t)node;
    switch (--walk->missing[other]) {
    case 0:
        choices_remove(&walk->swappable, other);
        choices_insert(&walk->addable, other);
        break;
    case 1:
        choices_insert(&walk->swappable, other);
        break;
    default:
        break;
    }
}

/* Call `update` for each node that `node` does not link to. */
static inline void for_each_unlinked(Walk *walk, size_t node,
                                     void (*update)(Walk *, size_t, size_t)) {
    const Unlinked *unlinked = walk->unlinked;
    const Matrix *matrix = unlinked->matrix;
    walk->work += matrix->words;
    if (unlinked->starts != NULL) {
        size_t start = unlinked->starts[node];
        size_t end = unlinked->starts[node + 1];
        for (size_t i = start; i < end; i++) {
            update(walk, unlinked->items[i], node);
        }
        walk->work += end - start;
        return;
    }
    const uint64_t *row = matrix_row(matrix, node);
    for (size_t i = 0; i < matrix->words; i++) {
        for (uint64_t bits = ~row[i]; bits != 0; bits &= bits - 1) {
            size_t other = i * WORD_BITS + first_in_word(bits);
            if (other != node && other < matrix->parts.len) {
                update(walk, other, node);
                walk->work++;
            }
        }
    }
}

static void add_node(Walk *walk, size_t node) {
    choices_remove(&walk->addable, node);
    choices_insert(&walk->clique, node);
    for_each_unlinked(walk, node, now_missing);
}

static void remove_node(Walk *walk, size_t node) {
    choices_remove(&walk->clique, node);
    choices_insert(&walk->addable, node);
    for_each_unlinked(walk, node, no_longer_missing);
}

/* Choose one that is allowed now, starting the search from a random place.
 * Returns NO_BIT if there are none. */
static size_t choose(Walk *walk, const Choices *from) {
    if (from->len == 0) {
        return NO_BIT;
    }
    size_t start = random_below(walk, from->len);
    for (size_t i = 0; i < from->len; i++) {
        size_t position = start + i < from->len ? start + i : start + i - from->len;
        uint32_t node = from->items[position];
        if (walk->allowed_from[node] <= walk->step) {
            return node;
        }
    }
    return NO_BIT;
}

static void change_clique(Walk *walk) {
    walk->step++;
    size_t node = choose(walk, &walk->addable);
    if (node != NO_BIT) {
        add_node(walk, node);
        return;
    }
    node = choose(walk, &walk->swappable);
    if (node != NO_BIT) {
        size_t other = walk->missing_members[node];
        size_t extra = random_below(walk, walk->swappable.len);
        walk->allowed_from[other] = walk->step + MIN_TABU_STEPS + extra;
        remove_node(walk, other);
        add_node(walk, node);
    } else if (walk->clique.len != 0) {
        node = walk->clique.items[random_below(walk, walk->clique.len)];
        walk->allowed_from[node] = walk->step + MIN_TABU_STEPS;
        remove_node(walk, node);
    }
}

static void restart(Walk *walk) {
    while (walk->clique.len != 0) {
        remove_node(walk, walk->clique.items[walk->clique.len - 1]);
    }
    add_node(walk, random_below(walk, walk->unlinked->matrix->parts.len));
}

static void copy_clique(const Walk *walk, NodeList *best) {
    const NodeList *parts = &walk->unlinked->matrix->parts;
    best->len = 0;
    for (size_t i = 0; i < walk->clique.len; i++) {
        node_list_push(best, parts->items[walk->clique.items[i]]);
    }
}

/* Change the clique until there is no improvement for a while. Returns false if
 * the whole search is over. */
static bool improve(Walk *walk, NodeList *best, uint64_t max_work, size_t enough,
                    const SampleCalls *calls) {
    size_t largest = 0;
    size_t idle = 0;
    while (idle < MAX_IDLE_STEPS && walk->work < max_work) {
        if (walk->clique.len > largest) {
            largest = walk->clique.len;
            idle = 0;
            if (largest > best->len) {
                copy_clique(walk, best);
                if (calls->on_larger != NULL) {
                    calls->on_larger(calls->context, best);
                }
                if (largest >= enough) {
                    return false;
                }
            }
        }
        idle++;
        change_clique(walk);
        if (walk->step % STEPS_PER_CHECK == 0 && calls->should_stop(calls->context)) {
            return false;
        }
    }
    return walk->work < max_work;
}

NodeList sample_cliques(const Unlinked *unlinked, uint64_t seed, uint64_t max_work, size_t enough,
                        SampleCalls calls) {
    NodeList best = {0};
    if (unlinked->matrix->parts.len == 0 || max_work == 0 || enough == 0) {
        return best;
    }
    Walk walk = walk_new(unlinked, seed);
    do {
        restart(&walk);
    } while (improve(&walk, &best, max_work, enough, &calls));
    walk_free(&walk);
    return best;
}
