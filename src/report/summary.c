/* The part of the report covering all groups. */

#include <stdlib.h>

#include "../memory.h"
#include "../sort.h"
#include "report.h"

/* Ungrouped nodes with fewer links than this are not worth listing. */
enum { MIN_UNGROUPED_LINKS = 4 };
enum { MAX_UNGROUPED_SHOWN = 40 };
enum { UNGROUPED_NAME_LENGTH = 30 };

static void heading(Document *document, const char *text) {
    document_heading(document, 2, slice_of(text));
}

/* Takes ownership of `label`. Adds `count` to the running total. */
static void cumulative_row(Document *document, Str label, size_t count, size_t *total) {
    *total += count;
    table_row(document, (Str[]){label, str_format("%zu", count), str_format("%zu", *total)});
}

static void size_table(Document *document, const GroupList *groups) {
    static const Column COLUMNS[] = {
        {"Group Size", ALIGN_LEFT, 15, 0},
        {"Count (=)", ALIGN_RIGHT, 15, 0},
        {"Count (>=)", ALIGN_RIGHT, 15, 0},
    };
    size_t largest = 0;
    for (size_t i = 0; i < groups->len; i++) {
        size_t size = groups->items[i].members.len;
        largest = size > largest ? size : largest;
    }
    size_t *counts = xcalloc(largest + 1, sizeof *counts);
    for (size_t i = 0; i < groups->len; i++) {
        counts[groups->items[i].members.len]++;
    }
    heading(document, "Group Size Summary");
    table_start(document, COLUMNS, 3);
    size_t total = 0;
    for (size_t size = largest + 1; size-- > 0;) {
        if (counts[size] != 0) {
            cumulative_row(document, str_format("%zu", size), counts[size], &total);
        }
    }
    table_end(document);
    free(counts);
}

static void density_table(Document *document, const ReportData *data) {
    static const Column COLUMNS[] = {
        {"Group Density", ALIGN_LEFT, 15, 0},
        {"Count (=)", ALIGN_RIGHT, 15, 0},
        {"Count (>=)", ALIGN_RIGHT, 15, 0},
    };
    size_t counts[11] = {0};
    for (size_t i = 0; i < data->groups->len; i++) {
        const Group *group = &data->groups->items[i];
        size_t possible = possible_links(group->members.len);
        counts[possible == 0 ? 0 : 10 * group_internal_links(group, data->graph) / possible]++;
    }
    heading(document, "Group Density Summary");
    table_start(document, COLUMNS, 3);
    size_t total = 0;
    for (size_t tenths = 11; tenths-- > 0;) {
        Str label = tenths == 10 ? str_format("100%%")
                                 : str_format("%zu0.0-%zu9.9%%", tenths, tenths);
        cumulative_row(document, label, counts[tenths], &total);
    }
    table_end(document);
}

/* Takes ownership of `label`. */
static void membership_row(Document *document, Str label, size_t count, size_t nodes) {
    table_row(document, (Str[]){label, str_format("%zu (%.2f%%)", count, percent(count, nodes))});
}

static void membership_table(Document *document, const ReportData *data) {
    static const Column COLUMNS[] = {
        {"No. Groups", ALIGN_RIGHT, 15, 0},
        {"No. Nodes", ALIGN_RIGHT, 15, 0},
    };
    size_t nodes = data->graph->len;
    size_t most = 2;
    for (NodeId id = 0; id < nodes; id++) {
        most = data->memberships[id] > most ? data->memberships[id] : most;
    }
    size_t *counts = xcalloc(most + 1, sizeof *counts);
    for (NodeId id = 0; id < nodes; id++) {
        counts[data->memberships[id]]++;
    }
    heading(document, "Node Group Membership Counts");
    table_start(document, COLUMNS, 2);
    membership_row(document, str_format("1+ Groups"), nodes - counts[0], nodes);
    membership_row(document, str_format("No Groups"), counts[0], nodes);
    for (size_t groups = 1; groups <= most; groups++) {
        if (counts[groups] > 0 || groups <= 2) {
            membership_row(document, str_format("%zu", groups), counts[groups], nodes);
        }
    }
    table_end(document);
    free(counts);
}

static void ungrouped_table(Document *document, const ReportData *data) {
    static const Column COLUMNS[] = {
        {"NodeId", ALIGN_RIGHT, UNGROUPED_NAME_LENGTH, UNGROUPED_NAME_LENGTH},
        {"No. Links", ALIGN_RIGHT, 15, 0},
    };
    const Graph *graph = data->graph;
    SortItem *ungrouped = xcalloc(graph->len, sizeof *ungrouped);
    size_t count = 0;
    for (NodeId id = 0; id < graph->len; id++) {
        size_t links = graph_links(graph, id)->len;
        if (data->memberships[id] == 0 && links >= MIN_UNGROUPED_LINKS) {
            ungrouped[count++] = (SortItem){descending(links), 0, id};
        }
    }
    stable_sort(ungrouped, count);
    heading(document, "Ungrouped Nodes");
    if (count == 0) {
        document_text(document, slice_of("None"));
    } else {
        table_start(document, COLUMNS, 2);
        for (size_t i = 0; i < count && i < MAX_UNGROUPED_SHOWN; i++) {
            NodeId id = ungrouped[i].value;
            table_row(document, (Str[]){str_from(graph_name(graph, id)),
                                        str_format("%zu", graph_links(graph, id)->len)});
        }
        table_end(document);
    }
    free(ungrouped);
}

static void statistics_table(Document *document, const ReportData *data) {
    static const Column COLUMNS[] = {
        {"Name", ALIGN_LEFT, 25, 0},         {"Size", ALIGN_RIGHT, 8, 0},
        {"Group Links", ALIGN_RIGHT, 12, 0}, {"Total Links", ALIGN_RIGHT, 12, 0},
        {"Density", ALIGN_RIGHT, 9, 0},
    };
    heading(document, "Group Statistics");
    table_start(document, COLUMNS, 5);
    for (size_t i = 0; i < data->groups->len; i++) {
        const Group *group = &data->groups->items[i];
        size_t size = group->members.len;
        size_t internal = group_internal_links(group, data->graph);
        size_t total = 0;
        for (size_t j = 0; j < size; j++) {
            total += graph_links(data->graph, group->members.items[j])->len;
        }
        table_row(document,
                  (Str[]){str_from(str_slice(&group->name)), str_format("%zu", size),
                          str_format("%zu", internal), str_format("%zu", total),
                          str_format("%.2f", percent(internal, possible_links(size)))});
    }
    table_end(document);
}

void describe_all(Document *document, const ReportData *data) {
    size_table(document, data->groups);
    density_table(document, data);
    membership_table(document, data);
    ungrouped_table(document, data);
    statistics_table(document, data);
}
