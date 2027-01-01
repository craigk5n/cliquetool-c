/* Reports on how well a set of groups fits the graph. */
#ifndef REPORT_H
#define REPORT_H

#include "../group.h"
#include "document.h"

typedef enum {
    /* Largest groups first. */
    ORDER_SIZE,
    /* Groups most likely to have the wrong members first. */
    ORDER_CONCERN,
} Order;

/* Describe the groups overall, and then each one along with nodes that might
 * belong in it and other groups that it overlaps. */
Str render_report(const Graph *graph, const GroupList *groups, Format format, Order order);

/* The rest is for use within the report. */

typedef struct {
    const Graph *graph;
    const GroupList *groups;
    /* How many groups each node belongs to. */
    size_t *memberships;
} ReportData;

/* The part of the report covering all groups. */
void describe_all(Document *document, const ReportData *data);
/* The part covering a single group. Returns a number that is higher when the
 * group is more likely to have the wrong members. */
size_t describe_group(Document *document, const ReportData *data, size_t index);

/* Percentage, or 0 when there is nothing to take a percentage of. */
double percent(size_t part, size_t whole);
/* Links that a group would have, counted from both ends, if it were a clique. */
size_t possible_links(size_t size);

#endif
