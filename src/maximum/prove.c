#include "prove.h"

#include <stdlib.h>
#include <string.h>

#include "../memory.h"

/* How many words of bits to look at between each time. This takes about a
 * millisecond. */
enum { WORK_PER_STOP_CHECK = 1 << 20 };

typedef struct {
    uint64_t *items;
    size_t capacity;
} Words;

/* A candidate to add, and the most nodes that could be added from that one and
 * those before it. */
typedef struct {
    uint32_t node;
    uint32_t most;
} Option;

/* The nodes that could be added to the clique at one point in the search. */
typedef struct {
    Words candidates;
    /* Those that must be tried, last first. The rest need not be. */
    Option *to_try;
    size_t len;
    size_t capacity;
} Level;

struct Prover {
    const Matrix *matrix;
    /* The clique being grown. */
    uint32_t *clique;
    size_t clique_len;
    Level *levels;
    size_t level_count;
    /* Classes of nodes in which no two are linked, one after another. */
    Words classes;
    size_t class_count;
    /* Classes that can no longer change, as they have been used in a proof. */
    bool *used;
    size_t used_capacity;
    Words unassigned;
    Words available;
    /* How many words have been looked at since the last check of whether to
     * stop. */
    size_t work;
    bool (*should_stop)(void *context);
    void *context;
};

Prover *prover_new(void) {
    return xcalloc(1, sizeof(Prover));
}

void prover_free(Prover *prover) {
    for (size_t i = 0; i < prover->level_count; i++) {
        free(prover->levels[i].candidates.items);
        free(prover->levels[i].to_try);
    }
    free(prover->levels);
    free(prover->clique);
    free(prover->classes.items);
    free(prover->used);
    free(prover->unassigned.items);
    free(prover->available.items);
    free(prover);
}

/* Make room for this many words. This does not keep the contents. */
static uint64_t *reserve(Words *words, size_t count) {
    if (count > words->capacity) {
        free(words->items);
        words->capacity = grown_capacity(words->capacity, count);
        words->items = xreallocarray(NULL, words->capacity, sizeof(uint64_t));
    }
    return words->items;
}

static void reserve_level(Prover *prover, size_t depth) {
    if (depth >= prover->level_count) {
        size_t count = grown_capacity(prover->level_count, depth + 1);
        prover->levels = xreallocarray(prover->levels, count, sizeof(Level));
        memset(prover->levels + prover->level_count, 0,
               (count - prover->level_count) * sizeof(Level));
        prover->clique = xreallocarray(prover->clique, count, sizeof(uint32_t));
        prover->level_count = count;
    }
    /* The size of the matrix can differ from last time. */
    reserve(&prover->levels[depth].candidates, prover->matrix->words);
}

static void clear_classes(Prover *prover, size_t count) {
    size_t words = count * prover->matrix->words;
    prover->class_count = count;
    reserve(&prover->classes, words);
    if (words != 0) {
        memset(prover->classes.items, 0, words * sizeof(uint64_t));
    }
    if (count > prover->used_capacity) {
        prover->used_capacity = grown_capacity(prover->used_capacity, count);
        prover->used = xreallocarray(prover->used, prover->used_capacity, sizeof(bool));
    }
    if (count != 0) {
        memset(prover->used, 0, count * sizeof(bool));
    }
}

static uint64_t *get_class(Prover *prover, size_t class) {
    return prover->classes.items + class * prover->matrix->words;
}

static const size_t SEVERAL = NO_BIT - 1;

/* The number that is in both sets, NO_BIT if there are none, or SEVERAL. */
static size_t only_common(const uint64_t *a, const uint64_t *b, size_t words) {
    size_t found = NO_BIT;
    for (size_t i = 0; i < words; i++) {
        uint64_t both = a[i] & b[i];
        if (both == 0) {
            continue;
        }
        if ((both & (both - 1)) != 0 || found != NO_BIT) {
            return SEVERAL;
        }
        found = i * WORD_BITS + first_in_word(both);
    }
    return found;
}

typedef enum { SHARE_NONE, SHARE_TWO, SHARE_THREE } Sharing;

/* Is anything in both `a` and `b`, and is anything in all three? */
static Sharing find_sharing(const uint64_t *a, const uint64_t *b, const uint64_t *c,
                            size_t words) {
    uint64_t any = 0;
    for (size_t i = 0; i < words; i++) {
        uint64_t both = a[i] & b[i];
        any |= both;
        if ((both & c[i]) != 0) {
            return SHARE_THREE;
        }
    }
    return any != 0 ? SHARE_TWO : SHARE_NONE;
}

/* `other` is all that stops `node` from being in `class`. Try to move it. If
 * that is not possible, this may find a `proof` instead: if a clique with both
 * can have none from another class, it has at most two of these three. */
static bool make_room(Prover *prover, size_t node, size_t other, size_t class, size_t *proof) {
    const Matrix *matrix = prover->matrix;
    const uint64_t *row = matrix_row(matrix, node);
    const uint64_t *other_row = matrix_row(matrix, other);
    for (size_t target = 0; target < prover->class_count; target++) {
        if (target == class || prover->used[target]) {
            continue;
        }
        prover->work += matrix->words;
        uint64_t *bits = get_class(prover, target);
        Sharing sharing = find_sharing(bits, other_row, row, matrix->words);
        if (sharing == SHARE_NONE) {
            clear_bit(get_class(prover, class), other);
            set_bit(get_class(prover, class), node);
            set_bit(bits, other);
            return true;
        }
        if (sharing == SHARE_TWO && proof[0] == NO_BIT) {
            proof[0] = class;
            proof[1] = target;
        }
    }
    return false;
}

/* Try to show that a node can be included without needing another class. */
static bool absorb(Prover *prover, size_t node) {
    const Matrix *matrix = prover->matrix;
    size_t proof[2] = {NO_BIT, NO_BIT};
    for (size_t class = 0; class < prover->class_count; class++) {
        if (prover->used[class]) {
            continue;
        }
        prover->work += matrix->words;
        size_t other =
            only_common(get_class(prover, class), matrix_row(matrix, node), matrix->words);
        if (other == NO_BIT) {
            set_bit(get_class(prover, class), node);
            return true;
        }
        if (other != SEVERAL && make_room(prover, node, other, class, proof)) {
            return true;
        }
    }
    if (proof[0] == NO_BIT) {
        return false;
    }
    prover->used[proof[0]] = true;
    prover->used[proof[1]] = true;
    return true;
}

/* Ask whether to stop, if it has been long enough since the last time. */
static bool must_stop(Prover *prover) {
    prover->work += prover->matrix->words;
    if (prover->work < WORK_PER_STOP_CHECK) {
        return false;
    }
    prover->work = 0;
    return prover->should_stop(prover->context);
}

static void push_option(Level *level, size_t node, size_t most) {
    if (level->len == level->capacity) {
        level->capacity = grown_capacity(level->capacity, level->len + 1);
        level->to_try = xreallocarray(level->to_try, level->capacity, sizeof(Option));
    }
    level->to_try[level->len++] = (Option){(uint32_t)node, (uint32_t)most};
}

/* Choose which candidates to try adding to the clique, to get one of more than
 * `largest`. Returns false if it stopped early. */
static bool choose_what_to_try(Prover *prover, size_t largest) {
    const Matrix *matrix = prover->matrix;
    size_t words = matrix->words;
    Level *level = &prover->levels[prover->clique_len];
    level->len = 0;
    if (words == 0) {
        return true;
    }
    /* Without anything that needs more classes than this, it is no larger. */
    size_t spare = largest - prover->clique_len;
    clear_classes(prover, spare);
    uint64_t *unassigned = reserve(&prover->unassigned, words);
    uint64_t *available = reserve(&prover->available, words);
    memcpy(unassigned, level->candidates.items, words * sizeof(uint64_t));
    size_t extra = 0;
    for (size_t class = 0; first_bit(unassigned, words) != NO_BIT; class++) {
        memcpy(available, unassigned, words * sizeof(uint64_t));
        size_t before = level->len;
        size_t node;
        while ((node = first_bit(available, words)) != NO_BIT) {
            clear_bit(available, node);
            clear_bit(unassigned, node);
            if (must_stop(prover)) {
                return false;
            }
            if (class < spare) {
                set_bit(get_class(prover, class), node);
            } else if (absorb(prover, node)) {
                continue;
            } else {
                push_option(level, node, spare + extra + 1);
            }
            const uint64_t *row = matrix_row(matrix, node);
            for (size_t i = 0; i < words; i++) {
                available[i] &= ~row[i];
            }
        }
        extra += level->len > before;
    }
    return true;
}

/* Add a node to the clique, and open a level for what can be added next. */
static void grow_clique(Prover *prover, size_t node) {
    size_t depth = prover->clique_len;
    clear_bit(prover->levels[depth].candidates.items, node);
    reserve_level(prover, depth + 1);
    prover->clique[prover->clique_len++] = (uint32_t)node;
    const uint64_t *old = prover->levels[depth].candidates.items;
    uint64_t *new = prover->levels[depth + 1].candidates.items;
    const uint64_t *row = matrix_row(prover->matrix, node);
    for (size_t i = 0; i < prover->matrix->words; i++) {
        new[i] = old[i] & row[i];
    }
}

bool find_larger_clique(Prover *prover, const Matrix *matrix, size_t smallest,
                        bool (*should_stop)(void *context), void *context, NodeList *members) {
    size_t start = members->len;
    size_t largest = smallest;
    prover->matrix = matrix;
    prover->should_stop = should_stop;
    prover->context = context;
    prover->clique_len = 0;
    reserve_level(prover, 0);
    matrix_fill_all(matrix, prover->levels[0].candidates.items);
    bool go_on = choose_what_to_try(prover, largest);
    while (go_on) {
        size_t depth = prover->clique_len;
        Level *level = &prover->levels[depth];
        if (level->len == 0 || depth + level->to_try[--level->len].most <= largest) {
            if (depth == 0) {
                break;
            }
            prover->clique_len--;
            continue;
        }
        grow_clique(prover, level->to_try[level->len].node);
        if (prover->clique_len > largest) {
            largest = prover->clique_len;
            members->len = start;
            for (size_t i = 0; i < largest; i++) {
                node_list_push(members, matrix->parts.items[prover->clique[i]]);
            }
        }
        go_on = choose_what_to_try(prover, largest);
    }
    return largest > smallest;
}
