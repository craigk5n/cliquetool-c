/* Named sets of nodes. */
#ifndef GROUP_H
#define GROUP_H

#include "graph.h"

typedef struct {
    Str name;
    /* Unique. */
    NodeList members;
} Group;

typedef struct {
    Group *items;
    size_t len;
    size_t capacity;
} GroupList;

void group_free(Group *group);
size_t group_shared_with(const Group *group, const Group *other);
/* Links between members, counted once from each end. */
size_t group_internal_links(const Group *group, const Graph *graph);

/* Takes ownership of `group`. */
void group_list_push(GroupList *list, Group group);
void group_list_free(GroupList *list);

bool contains_id(const NodeList *list, NodeId id);
/* Is `members` equal to, or a subset of, any of `groups`? Searches backwards,
 * since a new group usually resembles the most recently added ones. */
bool is_covered(const Group *groups, size_t count, const NodeList *members);

/* These change the list in place. */

/* Largest first. Groups of equal size keep their order. */
void sort_by_size(GroupList *groups);
/* Name each group with `prefix` and its position, starting from 00000. */
void rename_groups(GroupList *groups, Slice prefix);
/* Remove every group whose members all belong to another group. Of several
 * identical groups, the first is kept. */
void remove_subsets(GroupList *groups);
/* Make names unique by adding -1, -2, ... to repeated ones. */
void uniquify_names(GroupList *groups);

#endif
