#include "group.h"

#include <stdlib.h>

#include "log.h"
#include "memory.h"
#include "sort.h"

/* Two ids that are compared at once. Can be at any address that an id can. */
typedef size_t IdPair __attribute__((vector_size(2 * sizeof(size_t)), aligned(sizeof(size_t)),
                                     may_alias));

/* How many ids contains_id compares before checking if any matched. */
enum { SEARCH_BLOCK = 8 };

void group_free(Group *group) {
    str_free(&group->name);
    node_list_free(&group->members);
}

size_t group_shared_with(const Group *group, const Group *other) {
    size_t shared = 0;
    for (size_t i = 0; i < group->members.len; i++) {
        shared += contains_id(&other->members, group->members.items[i]);
    }
    return shared;
}

size_t group_internal_links(const Group *group, const Graph *graph) {
    size_t links = 0;
    for (size_t i = 0; i < group->members.len; i++) {
        links += graph_links_into(graph, group->members.items[i], &group->members);
    }
    return links;
}

void group_list_push(GroupList *list, Group group) {
    if (list->len == list->capacity) {
        list->capacity = grown_capacity(list->capacity, list->len + 1);
        list->items = xreallocarray(list->items, list->capacity, sizeof(Group));
    }
    list->items[list->len++] = group;
}

void group_list_free(GroupList *list) {
    for (size_t i = 0; i < list->len; i++) {
        group_free(&list->items[i]);
    }
    free(list->items);
    *list = (GroupList){0};
}

/* Compares a block at a time without leaving early, which allows the use of
 * vector instructions. Rust's `contains` does the same. LLVM vectorizes that by
 * itself, but GCC needs to be told to. */
bool contains_id(const NodeList *list, NodeId id) {
    const IdPair wanted = {id, id};
    size_t i = 0;
    for (; i + SEARCH_BLOCK <= list->len; i += SEARCH_BLOCK) {
        const IdPair *pairs = (const IdPair *)(list->items + i);
        IdPair found = (IdPair)(pairs[0] == wanted) | (IdPair)(pairs[1] == wanted) |
                       (IdPair)(pairs[2] == wanted) | (IdPair)(pairs[3] == wanted);
        if ((found[0] | found[1]) != 0) {
            return true;
        }
    }
    for (; i < list->len; i++) {
        if (list->items[i] == id) {
            return true;
        }
    }
    return false;
}

/* Does `superset` contain every node of `subset`? */
static bool contains_all(const NodeList *superset, const NodeList *subset) {
    if (superset->len < subset->len) {
        return false;
    }
    for (size_t i = 0; i < subset->len; i++) {
        if (!contains_id(superset, subset->items[i])) {
            return false;
        }
    }
    return true;
}

bool is_covered(const Group *groups, size_t count, const NodeList *members) {
    for (size_t i = count; i-- > 0;) {
        if (contains_all(&groups[i].members, members)) {
            return true;
        }
    }
    return false;
}

void sort_by_size(GroupList *groups) {
    if (groups->len < 2) {
        return;
    }
    SortItem *order = xreallocarray(NULL, groups->len, sizeof(SortItem));
    for (size_t i = 0; i < groups->len; i++) {
        order[i] = (SortItem){descending(groups->items[i].members.len), 0, i};
    }
    stable_sort(order, groups->len);
    Group *sorted = xreallocarray(NULL, groups->len, sizeof(Group));
    for (size_t i = 0; i < groups->len; i++) {
        sorted[i] = groups->items[order[i].value];
    }
    free(order);
    free(groups->items);
    groups->items = sorted;
    groups->capacity = groups->len;
}

void rename_groups(GroupList *groups, Slice prefix) {
    for (size_t i = 0; i < groups->len; i++) {
        Str name = str_from(prefix);
        str_append_format(&name, "%05zu", i);
        str_free(&groups->items[i].name);
        groups->items[i].name = name;
    }
}

static bool is_redundant(const GroupList *groups, size_t index) {
    const NodeList *members = &groups->items[index].members;
    for (size_t j = 0; j < groups->len; j++) {
        const NodeList *other = &groups->items[j].members;
        if (j != index && contains_all(other, members) &&
            (other->len > members->len || j < index)) {
            return true;
        }
    }
    return false;
}

void remove_subsets(GroupList *groups) {
    size_t before = groups->len;
    bool *redundant = xcalloc(before, sizeof *redundant);
    for (size_t i = 0; i < before; i++) {
        redundant[i] = is_redundant(groups, i);
    }
    groups->len = 0;
    for (size_t i = 0; i < before; i++) {
        if (redundant[i]) {
            group_free(&groups->items[i]);
        } else {
            groups->items[groups->len++] = groups->items[i];
        }
    }
    free(redundant);
    log_debug("Removed subsets: %zu -> %zu groups", before, groups->len);
}

static Str unused_name(const StrMap *reserved, Slice base) {
    for (size_t n = 1;; n++) {
        Str name = str_from(base);
        str_append_format(&name, "-%zu", n);
        if (str_map_get(reserved, str_slice(&name)) == NULL) {
            return name;
        }
        str_free(&name);
    }
}

void uniquify_names(GroupList *groups) {
    StrMap reserved = {0};
    StrMap seen = {0};
    for (size_t i = 0; i < groups->len; i++) {
        str_map_add(&reserved, str_slice(&groups->items[i].name), 0);
    }
    for (size_t i = 0; i < groups->len; i++) {
        Str *name = &groups->items[i].name;
        if (str_map_add(&seen, str_slice(name), 0)) {
            continue;
        }
        Str unique = unused_name(&reserved, str_slice(name));
        str_map_add(&reserved, str_slice(&unique), 0);
        str_map_add(&seen, str_slice(&unique), 0);
        str_free(name);
        *name = unique;
    }
    str_map_free(&reserved);
    str_map_free(&seen);
}
