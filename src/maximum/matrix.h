/* Sets of small numbers stored as bits, and a graph stored that way. */
#ifndef MATRIX_H
#define MATRIX_H

#include <stdint.h>

#include "../graph.h"

enum { WORD_BITS = 64 };
#define NO_BIT SIZE_MAX

static inline void set_bit(uint64_t *bits, size_t i) {
    bits[i / WORD_BITS] |= UINT64_C(1) << i % WORD_BITS;
}

static inline void clear_bit(uint64_t *bits, size_t i) {
    bits[i / WORD_BITS] &= ~(UINT64_C(1) << i % WORD_BITS);
}

/* The position of the first bit set in a word, which must not be 0. */
static inline size_t first_in_word(uint64_t word) {
    return (size_t)__builtin_ctzll(word);
}

/* The first number in a set, or NO_BIT if it is empty. */
static inline size_t first_bit(const uint64_t *bits, size_t words) {
    for (size_t i = 0; i < words; i++) {
        if (bits[i] != 0) {
            return i * WORD_BITS + first_in_word(bits[i]);
        }
    }
    return NO_BIT;
}

/* Some of the nodes of a graph, numbered from 0, and which of them are linked. */
typedef struct {
    /* The part that each number stands for. */
    NodeList parts;
    /* The number of words in a row. */
    size_t words;
    /* A row of bits for each node, for the nodes it links to. */
    uint64_t *rows;
} Matrix;

/* Create a matrix for the first nodes of these parts, and take ownership of
 * `parts`. `later` has the later nodes that each links to. `numbers` is space to
 * use, with a 0 for each part. It is left the same. */
Matrix matrix_new(const NodeList *later, NodeList parts, uint32_t *numbers);
void matrix_free(Matrix *matrix);
/* Fill a set with every number. */
void matrix_fill_all(const Matrix *matrix, uint64_t *bits);

static inline const uint64_t *matrix_row(const Matrix *matrix, size_t i) {
    return matrix->rows + i * matrix->words;
}

#endif
