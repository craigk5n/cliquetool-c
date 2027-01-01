/* Allocation that ends the program if memory runs out, as Rust and Go do. */
#ifndef MEMORY_H
#define MEMORY_H

#include <stddef.h>

void *xmalloc(size_t size);
void *xcalloc(size_t count, size_t size);
void *xreallocarray(void *old, size_t count, size_t size);

/* The capacity to grow a list to so that it can hold `needed` items. */
size_t grown_capacity(size_t capacity, size_t needed);

#endif
