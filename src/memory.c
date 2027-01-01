#include "memory.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void *checked(void *memory, size_t size) {
    if (memory == NULL && size != 0) {
        fputs("Error: out of memory\n", stderr);
        abort();
    }
    return memory;
}

void *xmalloc(size_t size) {
    return checked(malloc(size), size);
}

void *xcalloc(size_t count, size_t size) {
    return checked(calloc(count, size), count && size);
}

void *xreallocarray(void *old, size_t count, size_t size) {
    if (size != 0 && count > SIZE_MAX / size) {
        checked(NULL, 1);
    }
    return checked(realloc(old, count * size), count * size);
}

size_t grown_capacity(size_t capacity, size_t needed) {
    size_t grown = capacity < 4 ? 4 : capacity * 2;
    return grown < needed ? needed : grown;
}
