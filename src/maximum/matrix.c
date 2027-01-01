#include "matrix.h"

#include <stdlib.h>
#include <string.h>

#include "../memory.h"

Matrix matrix_new(const NodeList *later, NodeList parts, uint32_t *numbers) {
    Matrix matrix = {.parts = parts, .words = (parts.len + WORD_BITS - 1) / WORD_BITS};
    matrix.rows = xcalloc(parts.len * matrix.words, sizeof(uint64_t));
    for (size_t i = 0; i < parts.len; i++) {
        numbers[parts.items[i]] = (uint32_t)(i + 1);
    }
    for (size_t i = 0; i < parts.len; i++) {
        const NodeList *links = &later[parts.items[i]];
        for (size_t j = 0; j < links->len; j++) {
            size_t number = numbers[links->items[j]];
            if (number != 0) {
                set_bit(matrix.rows + i * matrix.words, number - 1);
                set_bit(matrix.rows + (number - 1) * matrix.words, i);
            }
        }
    }
    for (size_t i = 0; i < parts.len; i++) {
        numbers[parts.items[i]] = 0;
    }
    return matrix;
}

void matrix_free(Matrix *matrix) {
    node_list_free(&matrix->parts);
    free(matrix->rows);
    *matrix = (Matrix){0};
}

void matrix_fill_all(const Matrix *matrix, uint64_t *bits) {
    if (matrix->words == 0) {
        return;
    }
    memset(bits, 0xff, matrix->words * sizeof(uint64_t));
    bits[matrix->words - 1] >>= matrix->words * WORD_BITS - matrix->parts.len;
}
