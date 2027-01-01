#include "sort.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "memory.h"

/* Up to this many are sorted by insertion, as in Rust's stable sort. */
enum { SMALL_SORT = 20 };

static inline bool sorts_before(const SortItem *a, const SortItem *b) {
    return a->key < b->key || (a->key == b->key && a->next_key < b->next_key);
}

static void insertion_sort(SortItem *items, size_t count) {
    for (size_t i = 1; i < count; i++) {
        SortItem item = items[i];
        size_t hole = i;
        while (hole > 0 && sorts_before(&item, &items[hole - 1])) {
            items[hole] = items[hole - 1];
            hole--;
        }
        items[hole] = item;
    }
}

static void merge_sort(SortItem *items, size_t count, SortItem *spare) {
    if (count <= SMALL_SORT) {
        insertion_sort(items, count);
        return;
    }
    size_t middle = count / 2;
    merge_sort(items, middle, spare);
    merge_sort(items + middle, count - middle, spare);
    if (!sorts_before(&items[middle], &items[middle - 1])) {
        return;
    }
    memcpy(spare, items, middle * sizeof(SortItem));
    size_t left = 0;
    size_t right = middle;
    size_t out = 0;
    while (left < middle && right < count) {
        items[out++] = sorts_before(&items[right], &spare[left]) ? items[right++] : spare[left++];
    }
    memcpy(items + out, spare + left, (middle - left) * sizeof(SortItem));
}

void stable_sort(SortItem *items, size_t count) {
    if (count <= SMALL_SORT) {
        insertion_sort(items, count);
        return;
    }
    if (count / 2 <= STACK_SORT_ITEMS) {
        SortItem spare[STACK_SORT_ITEMS];
        merge_sort(items, count, spare);
        return;
    }
    SortItem *spare = xreallocarray(NULL, count / 2, sizeof(SortItem));
    merge_sort(items, count, spare);
    free(spare);
}
