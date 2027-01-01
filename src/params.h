/* How many links a node needs to belong to a group, by group size.
 *
 * The file format is one `size requirement` pair per line, where the
 * requirement is a density (up to 1.0) or a number of links (above 1.0).
 * Lines starting with `#` are comments. */
#ifndef PARAMS_H
#define PARAMS_H

#include <stdbool.h>
#include <stddef.h>

#include "str.h"

typedef struct {
    size_t group_size;
    double density;
    size_t min_links;
} Requirement;

typedef struct {
    /* In order of group size. */
    Requirement *requirements;
    size_t len;
    size_t capacity;
} GroupParams;

/* Returns false and describes the problem in `error` on failure. */
bool params_read(const char *path, GroupParams *params, Str *error);
void params_free(GroupParams *params);

/* The fewest links to other members that a member of a group of this size may
 * have. Sizes above the largest one listed use that entry's density. Other
 * unlisted sizes require a link to every other member. */
size_t params_min_links(const GroupParams *params, size_t group_size);

/* Returns false and describes the problem in `error` if the line is invalid. */
bool params_parse_line(Slice line, Requirement *requirement, Str *error);

#endif
