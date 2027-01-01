/* The part of the report covering a single group. */

#include <stdlib.h>
#include <string.h>

#include "../expand.h"
#include "../memory.h"
#include "../sort.h"
#include "report.h"

/* Candidates linked to this percentage of a group are always worth showing. */
#define NOTABLE_PERCENT 50.0
/* A related group with this percentage of its members shared is a concern. */
#define OVERLAP_CONCERN_PERCENT 80.0

/* Show at least this many candidates, however few links they have. */
enum { MIN_CANDIDATES_SHOWN = 5 };
enum { MAX_CANDIDATES_SHOWN = 10 };
/* Groups sharing fewer members than this are not listed as related. */
enum { MIN_SHARED_MEMBERS = 3 };
enum { MAX_RELATED_SHOWN = 10 };

enum { UNLINKED_MEMBER_CONCERN = 100 };
enum { SUBSET_CONCERN = 100 };

/* Includes the two characters of any mark before the name. */
enum { NAME_LENGTH = 20 };

static const Column NODE_COLUMNS[] = {
    {"NodeID", ALIGN_LEFT, 25, NAME_LENGTH},
    {"Group Links", ALIGN_RIGHT, 14, 0},
    {"Grp/Total Lnks", ALIGN_RIGHT, 16, 0},
    {"No. Groups", ALIGN_RIGHT, 10, 0},
};

/* Like `7/11  63.64%`. */
static Str ratio(size_t part, size_t whole) {
    return str_format("%zu/%zu %6.2f%%", part, whole, percent(part, whole));
}

static size_t larger_of(size_t a, size_t b) {
    return a > b ? a : b;
}

static size_t smaller_of(size_t a, size_t b) {
    return a < b ? a : b;
}

/* The number of group links of the member that has the fewest. */
static size_t fewest_links(const Graph *graph, const NodeList *members) {
    size_t fewest = members->len == 0 ? 0 : SIZE_MAX;
    for (size_t i = 0; i < members->len; i++) {
        fewest = smaller_of(fewest, graph_links_into(graph, members->items[i], members));
    }
    return fewest;
}

static void member_table(Document *document, const ReportData *data, const Group *group) {
    const Graph *graph = data->graph;
    const NodeList *members = &group->members;
    table_start(document, NODE_COLUMNS, 4);
    double external_total = 0.0;
    for (size_t i = 0; i < members->len; i++) {
        NodeId id = members->items[i];
        size_t links = graph_links_into(graph, id, members);
        size_t all_links = graph_links(graph, id)->len;
        external_total += percent(links, all_links);
        table_row(document,
                  (Str[]){str_from(graph_name(graph, id)), ratio(links, members->len - 1),
                          ratio(links, all_links), str_format("%zu", data->memberships[id])});
    }
    double average = external_total / (double)larger_of(members->len, 1);
    size_t internal = group_internal_links(group, graph);
    table_row(document, (Str[]){str_format("TOTALS"), ratio(internal, possible_links(members->len)),
                                str_format("AVE %6.2f%%", average), str_format("-")});
    table_end(document);
}

static void more(Document *document, size_t count) {
    Str text = str_format("[%zu more...]", count);
    document_text(document, str_slice(&text));
    str_free(&text);
}

/* How many of the candidates are worth showing. Those are all at the front, as
 * they are sorted by links. */
static size_t count_worth_showing(const CandidateList *found, size_t group_size) {
    size_t notable = 0;
    while (notable < found->len &&
           percent(found->items[notable].group_links, group_size) >= NOTABLE_PERCENT) {
        notable++;
    }
    return smaller_of(larger_of(notable, MIN_CANDIDATES_SHOWN), found->len);
}

/* Write the table of candidates, and return how concerning they are.
 *
 * They are marked `!` if they link to at least as many members as some member
 * does, and to a higher percentage than the group average. They are marked `+`
 * if only the first is true, or they link to half of the group. */
static size_t candidate_table(Document *document, const ReportData *data, const Group *group,
                              const CandidateList *found, size_t shown) {
    const Graph *graph = data->graph;
    size_t size = group->members.len;
    size_t fewest = fewest_links(graph, &group->members);
    double group_percent = percent(group_internal_links(group, graph), possible_links(size));
    size_t concern = 0;
    table_start(document, NODE_COLUMNS, 4);
    for (size_t i = 0; i < shown; i++) {
        NodeId id = found->items[i].id;
        size_t group_links = found->items[i].group_links;
        double node_percent = percent(group_links, size);
        const char *mark = "";
        if (group_links >= fewest && node_percent >= group_percent) {
            concern = larger_of(concern, group_links - fewest);
            mark = "! ";
        } else if (group_links >= fewest || node_percent >= NOTABLE_PERCENT) {
            mark = "+ ";
        }
        Str name = str_from(slice_of(mark));
        str_append(&name, graph_name(graph, id));
        table_row(document, (Str[]){name, ratio(group_links, size),
                                    ratio(group_links, graph_links(graph, id)->len),
                                    str_format("%zu", data->memberships[id])});
    }
    table_end(document);
    return concern;
}

/* Nodes that may have been left out of the group by mistake. */
static size_t describe_candidates(Document *document, const ReportData *data,
                                  const Group *group) {
    CandidateList found = find_candidates(data->graph, &group->members, 1);
    size_t concern = 0;
    if (found.len == 0) {
        document_heading(document, 3, slice_of("No other possible group nodes found"));
    } else {
        size_t worth_showing = count_worth_showing(&found, group->members.len);
        size_t shown = smaller_of(worth_showing, MAX_CANDIDATES_SHOWN);
        document_heading(document, 3, slice_of("Potential group nodes not included"));
        concern = candidate_table(document, data, group, &found, shown);
        if (worth_showing > shown) {
            more(document, worth_showing - shown);
        }
    }
    candidate_list_free(&found);
    return concern;
}

typedef struct {
    const Group *group;
    size_t shared;
} Related;

typedef struct {
    Related *items;
    size_t len;
} RelatedList;

/* The order of positive numbers is the same as that of their bits. */
static uint64_t sortable(double number) {
    uint64_t bits;
    memcpy(&bits, &number, sizeof bits);
    return bits;
}

/* The other groups that share several members with a group, starting with those
 * that have the highest percentage of their own members shared. */
static RelatedList find_related(const GroupList *groups, size_t index) {
    SortItem *order = xcalloc(groups->len, sizeof *order);
    size_t count = 0;
    for (size_t i = 0; i < groups->len; i++) {
        if (i == index) {
            continue;
        }
        size_t shared = group_shared_with(&groups->items[index], &groups->items[i]);
        if (shared >= MIN_SHARED_MEMBERS) {
            double share = percent(shared, groups->items[i].members.len);
            order[count++] = (SortItem){descending(sortable(share)), descending(shared), i};
        }
    }
    stable_sort(order, count);
    RelatedList related = {xcalloc(count, sizeof(Related)), count};
    for (size_t i = 0; i < count; i++) {
        related.items[i] =
            (Related){&groups->items[order[i].value], (size_t)descending(order[i].next_key)};
    }
    free(order);
    return related;
}

/* List the related groups that contain this one, or those that do not. Groups
 * that are entirely contained in this one are marked `=`. */
static void related_table(Document *document, const char *title, const RelatedList *related,
                          size_t group_size, bool supersets) {
    static const Column COLUMNS[] = {
        {"Shared/Total", ALIGN_RIGHT, 25, 0},
        {"Group", ALIGN_LEFT, 14, 0},
    };
    size_t count = 0;
    for (size_t i = 0; i < related->len; i++) {
        size_t shared = related->items[i].shared;
        if ((shared == group_size) != supersets) {
            continue;
        }
        if (count == 0) {
            document_heading(document, 3, slice_of(title));
            table_start(document, COLUMNS, 2);
        }
        if (count++ >= MAX_RELATED_SHOWN) {
            continue;
        }
        const Group *other = related->items[i].group;
        size_t size = other->members.len;
        table_row(document,
                  (Str[]){str_format("%s%zu/%zu (%5.2f%%)", shared == size ? "= " : "", shared,
                                     size, percent(shared, size)),
                          str_from(str_slice(&other->name))});
    }
    if (count != 0) {
        table_end(document);
    }
    if (count > MAX_RELATED_SHOWN) {
        more(document, count - MAX_RELATED_SHOWN);
    }
}

/* Other groups that contain this one or share several members with it. */
static size_t describe_related(Document *document, const GroupList *groups, size_t index) {
    RelatedList related = find_related(groups, index);
    size_t size = groups->items[index].members.len;
    size_t concern = 0;
    for (size_t i = 0; i < related.len; i++) {
        size_t shared = related.items[i].shared;
        size_t other_size = related.items[i].group->members.len;
        if (shared == size || shared == other_size) {
            concern += SUBSET_CONCERN;
        }
        concern += percent(shared, other_size) >= OVERLAP_CONCERN_PERCENT;
    }
    if (related.len == 0) {
        document_text(document, slice_of("No related groups"));
    } else {
        related_table(document, "This group is a subset of:", &related, size, true);
        related_table(document, "Related groups (3+ common nodes):", &related, size, false);
    }
    free(related.items);
    return concern;
}

size_t describe_group(Document *document, const ReportData *data, size_t index) {
    const Group *group = &data->groups->items[index];
    Str title = str_from(slice_of("Summary For Group: "));
    str_append(&title, str_slice(&group->name));
    document_heading(document, 2, str_slice(&title));
    str_free(&title);
    member_table(document, data, group);
    size_t candidate_concern = describe_candidates(document, data, group);
    size_t related_concern = describe_related(document, data->groups, index);
    size_t member_concern =
        fewest_links(data->graph, &group->members) == 0 ? UNLINKED_MEMBER_CONCERN : 0;
    return larger_of(member_concern, candidate_concern) + related_concern;
}
