#include "table.h"

#include <stdlib.h>
#include <string.h>

#include "memory.h"

enum { MIN_SLOTS = 4 };

/* Tables are at most three quarters full. */
static bool is_too_full(size_t count, size_t slots) {
    return count > slots - slots / 4;
}

static size_t slots_for(size_t count) {
    size_t slots = MIN_SLOTS;
    while (is_too_full(count, slots)) {
        slots *= 2;
    }
    return slots;
}

static unsigned shift_for(size_t slots) {
    return 64 - (unsigned)__builtin_ctzll(slots);
}

/* Must a table grow before one more is added? */
static bool needs_to_grow(const void *slots, size_t count, size_t mask) {
    return slots == NULL || is_too_full(count + 1, mask + 1);
}

static void id_set_place(IdSet *set, size_t id) {
    size_t slot = (size_t)(hash_id(id) >> set->shift);
    while (set->slots[slot] != NO_ID) {
        slot = (slot + 1) & set->mask;
    }
    set->slots[slot] = id;
}

static void id_set_resize(IdSet *set, size_t slots) {
    IdSet old = *set;
    set->slots = xreallocarray(NULL, slots, sizeof(size_t));
    memset(set->slots, 0xff, slots * sizeof(size_t));
    set->mask = slots - 1;
    set->shift = shift_for(slots);
    if (old.slots != NULL) {
        for (size_t i = 0; i <= old.mask; i++) {
            if (old.slots[i] != NO_ID) {
                id_set_place(set, old.slots[i]);
            }
        }
        free(old.slots);
    }
}

void id_set_reserve(IdSet *set, size_t count) {
    if (set->slots == NULL && count != 0) {
        id_set_resize(set, slots_for(count));
    }
}

bool id_set_add(IdSet *set, size_t id) {
    if (id_set_contains(set, id)) {
        return false;
    }
    if (needs_to_grow(set->slots, set->count, set->mask)) {
        id_set_resize(set, slots_for(set->count + 1));
    }
    id_set_place(set, id);
    set->count++;
    return true;
}

void id_set_free(IdSet *set) {
    free(set->slots);
    *set = (IdSet){0};
}

/* The slot that holds an id, or the unused one where it belongs. */
static size_t id_map_slot(const IdMap *map, size_t id) {
    size_t slot = (size_t)(hash_id(id) >> map->shift);
    while (map->slots[slot].key != NO_ID && map->slots[slot].key != id) {
        slot = (slot + 1) & map->mask;
    }
    return slot;
}

static void id_map_resize(IdMap *map, size_t slots) {
    IdMap old = *map;
    map->slots = xreallocarray(NULL, slots, sizeof(IdMapSlot));
    memset(map->slots, 0xff, slots * sizeof(IdMapSlot));
    map->mask = slots - 1;
    map->shift = shift_for(slots);
    if (old.slots != NULL) {
        for (size_t i = 0; i <= old.mask; i++) {
            if (old.slots[i].key != NO_ID) {
                map->slots[id_map_slot(map, old.slots[i].key)] = old.slots[i];
            }
        }
        free(old.slots);
    }
}

size_t id_map_get_or_add(IdMap *map, size_t id, size_t new_value) {
    if (needs_to_grow(map->slots, map->count, map->mask)) {
        id_map_resize(map, slots_for(map->count + 1));
    }
    IdMapSlot *slot = &map->slots[id_map_slot(map, id)];
    if (slot->key == NO_ID) {
        *slot = (IdMapSlot){id, new_value};
        map->count++;
    }
    return slot->value;
}

void id_map_free(IdMap *map) {
    free(map->slots);
    *map = (IdMap){0};
}

static size_t str_map_slot(const StrMap *map, Slice key) {
    size_t slot = (size_t)(hash_bytes(key.data, key.len) >> map->shift);
    while (map->slots[slot].used && !slice_equals(str_slice(&map->slots[slot].key), key)) {
        slot = (slot + 1) & map->mask;
    }
    return slot;
}

static void str_map_resize(StrMap *map, size_t slots) {
    StrMap old = *map;
    map->slots = xcalloc(slots, sizeof(StrMapSlot));
    map->mask = slots - 1;
    map->shift = shift_for(slots);
    if (old.slots != NULL) {
        for (size_t i = 0; i <= old.mask; i++) {
            if (old.slots[i].used) {
                map->slots[str_map_slot(map, str_slice(&old.slots[i].key))] = old.slots[i];
            }
        }
        free(old.slots);
    }
}

const size_t *str_map_get(const StrMap *map, Slice key) {
    if (map->count == 0) {
        return NULL;
    }
    const StrMapSlot *slot = &map->slots[str_map_slot(map, key)];
    return slot->used ? &slot->value : NULL;
}

bool str_map_add(StrMap *map, Slice key, size_t value) {
    if (str_map_get(map, key) != NULL) {
        return false;
    }
    if (needs_to_grow(map->slots, map->count, map->mask)) {
        str_map_resize(map, slots_for(map->count + 1));
    }
    map->slots[str_map_slot(map, key)] = (StrMapSlot){str_from(key), value, true};
    map->count++;
    return true;
}

void str_map_free(StrMap *map) {
    for (size_t i = 0; map->slots != NULL && i <= map->mask; i++) {
        str_free(&map->slots[i].key);
    }
    free(map->slots);
    *map = (StrMap){0};
}
