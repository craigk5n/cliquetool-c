/* Stable sorting by up to two numbers. */
#ifndef SORT_H
#define SORT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    /* Sorted by the first key, then the second, both ascending. */
    uint64_t key;
    uint64_t next_key;
    size_t value;
} SortItem;

/* Up to this many items are sorted without allocating memory, by using about 4
 * KB of stack. Rust's stable sort does the same. */
enum { STACK_SORT_ITEMS = 170 };

/* Items with the same keys keep their order. */
void stable_sort(SortItem *items, size_t count);

/* Turns a key around so that the largest sorts first. */
static inline uint64_t descending(uint64_t key) {
    return ~key;
}

#endif
