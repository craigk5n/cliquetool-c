/* Reading graphs, and reading and writing groups.
 *
 * Functions that return bool describe the problem in `error` on failure. */
#ifndef INPUT_H
#define INPUT_H

#include "group.h"

typedef struct {
    size_t groups;
    size_t largest;
} WriteSummary;

/* Read a graph from a CSV file with no header, where each line is the names of
 * two linked nodes. Other lines are skipped with a warning. */
bool read_csv_graph(const char *path, Graph *graph, Str *error);

/* Read a graph from a file in DIMACS ASCII format. Only edge lines, such as
 * `e 1 2`, are used. */
bool read_dimacs_graph(const char *path, Graph *graph, Str *error);

/* Read groups from a file written by write_groups. Members that are not in the
 * graph are skipped with a warning. */
bool read_groups(const char *path, const Graph *graph, GroupList *groups, Str *error);

/* Write groups with at least `min_size` members to a CSV file, one line per
 * member. */
bool write_groups(const char *path, const Graph *graph, const GroupList *groups, size_t min_size,
                  WriteSummary *summary, Str *error);

/* Split a line into fields. Each line is parsed separately so that a stray
 * quote cannot affect the lines after it. */
StrList split_csv_line(Slice line);

#endif
