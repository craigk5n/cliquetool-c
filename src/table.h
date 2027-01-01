/* Hash tables: a set of ids, a map from ids, and a map from strings.
 *
 * All use open addressing with linear probing. Start with a zeroed struct.
 * Nothing is allocated until something is added. */
#ifndef TABLE_H
#define TABLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hash.h"
#include "str.h"

/* Marks an unused slot, so it cannot be used as an id. */
#define NO_ID SIZE_MAX

typedef struct {
    size_t *slots;
    size_t count;
    size_t mask;
    /* Turns a hash into a slot by keeping its highest bits. */
    unsigned shift;
} IdSet;

/* Make room for `count` ids in an empty set. */
void id_set_reserve(IdSet *set, size_t count);
/* Returns false if the id was already in the set. */
bool id_set_add(IdSet *set, size_t id);
void id_set_free(IdSet *set);

/* This is where most of the time goes, so it is worth inlining. */
static inline bool id_set_contains(const IdSet *set, size_t id) {
    if (set->count == 0) {
        return false;
    }
    size_t slot = (size_t)(hash_id(id) >> set->shift);
    while (set->slots[slot] != NO_ID) {
        if (set->slots[slot] == id) {
            return true;
        }
        slot = (slot + 1) & set->mask;
    }
    return false;
}

typedef struct {
    size_t key;
    size_t value;
} IdMapSlot;

typedef struct {
    IdMapSlot *slots;
    size_t count;
    size_t mask;
    unsigned shift;
} IdMap;

/* The value for an id, after adding it with `new_value` if it is missing. */
size_t id_map_get_or_add(IdMap *map, size_t id, size_t new_value);
void id_map_free(IdMap *map);

typedef struct {
    Str key;
    size_t value;
    bool used;
} StrMapSlot;

typedef struct {
    StrMapSlot *slots;
    size_t count;
    size_t mask;
    unsigned shift;
} StrMap;

/* The value for a key, or NULL. Valid until the map next changes. */
const size_t *str_map_get(const StrMap *map, Slice key);
/* Returns false, changing nothing, if the key was already in the map. */
bool str_map_add(StrMap *map, Slice key, size_t value);
void str_map_free(StrMap *map);

#endif
