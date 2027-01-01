/* Unit tests. Run from the top directory, as they use testdata. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "expand.h"
#include "find.h"
#include "input.h"
#include "memory.h"
#include "number.h"
#include "pool.h"
#include "refine.h"
#include "report/report.h"
#include "sort.h"

static int failures = 0;

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            failures++;                                                           \
        }                                                                         \
    } while (0)

#define COUNT(array) (sizeof(array) / sizeof *(array))

/* Helpers. */

static void link_all(Graph *graph, const NodeId *ids, size_t count) {
    for (size_t i = 0; i < count; i++) {
        for (size_t j = i + 1; j < count; j++) {
            graph_add_link(graph, ids[i], ids[j]);
        }
    }
}

static NodeId add_node(Graph *graph, const char *name) {
    return graph_add_node(graph, slice_of(name));
}

static void add_numbered_nodes(Graph *graph, size_t count) {
    for (size_t i = 0; i < count; i++) {
        Str name = str_format("%zu", i);
        graph_add_node(graph, str_slice(&name));
        str_free(&name);
    }
}

/* Add a node linked to the first `count` of `targets`. */
static NodeId attach(Graph *graph, const char *name, const NodeId *targets, size_t count) {
    NodeId id = add_node(graph, name);
    for (size_t i = 0; i < count; i++) {
        graph_add_link(graph, id, targets[i]);
    }
    return id;
}

static Group make_group(const char *name, const NodeId *ids, size_t count) {
    Group group = {.name = str_from(slice_of(name))};
    for (size_t i = 0; i < count; i++) {
        node_list_push(&group.members, ids[i]);
    }
    return group;
}

/* A group of the ids from `first` up to but not including `end`. */
static Group range_group(const char *name, NodeId first, NodeId end) {
    Group group = {.name = str_from(slice_of(name))};
    for (NodeId id = first; id < end; id++) {
        node_list_push(&group.members, id);
    }
    return group;
}

/* Add separate cliques of the given sizes, and return a group for each. */
static GroupList add_cliques(Graph *graph, const size_t *sizes, size_t count) {
    GroupList groups = {0};
    for (size_t c = 0; c < count; c++) {
        Group group = {.name = str_format("group%zu", c)};
        for (size_t i = 0; i < sizes[c]; i++) {
            Str name = str_format("group%zunode%03zu", c, i);
            node_list_push(&group.members, graph_add_node(graph, str_slice(&name)));
            str_free(&name);
        }
        link_all(graph, group.members.items, group.members.len);
        group_list_push(&groups, group);
    }
    return groups;
}

/* A graph with roughly `percent_linked` of the possible links. */
static Graph random_graph(size_t size, uint32_t percent_linked, uint32_t *state) {
    Graph graph = {0};
    add_numbered_nodes(&graph, size);
    for (NodeId a = 0; a < size; a++) {
        for (NodeId b = 0; b < a; b++) {
            *state = *state * 1103515245u + 12345u;
            if ((*state >> 16) % 100 < percent_linked) {
                graph_add_link(&graph, a, b);
            }
        }
    }
    return graph;
}

static GroupList clone_groups(const GroupList *groups) {
    GroupList clone = {0};
    for (size_t i = 0; i < groups->len; i++) {
        const Group *group = &groups->items[i];
        group_list_push(&clone, (Group){str_from(str_slice(&group->name)),
                                        node_list_clone(&group->members)});
    }
    return clone;
}

static bool same_groups(const GroupList *a, const GroupList *b) {
    if (a->len != b->len) {
        return false;
    }
    for (size_t i = 0; i < a->len; i++) {
        const Group *x = &a->items[i];
        const Group *y = &b->items[i];
        if (!slice_equals(str_slice(&x->name), str_slice(&y->name)) ||
            x->members.len != y->members.len ||
            (x->members.len != 0 && memcmp(x->members.items, y->members.items,
                                           x->members.len * sizeof(NodeId)) != 0)) {
            return false;
        }
    }
    return true;
}

static bool has_name(const Group *group, const char *name) {
    return slice_equals(str_slice(&group->name), slice_of(name));
}

static bool has_members(const Group *group, const NodeId *ids, size_t count) {
    bool all = group->members.len == count;
    for (size_t i = 0; i < count; i++) {
        all = all && contains_id(&group->members, ids[i]);
    }
    return all;
}

static bool contains_group(const GroupList *groups, const NodeId *ids, size_t count) {
    for (size_t i = 0; i < groups->len; i++) {
        if (has_members(&groups->items[i], ids, count)) {
            return true;
        }
    }
    return false;
}

static GroupParams read_params(const char *path) {
    GroupParams params;
    Str error = {0};
    if (!params_read(path, &params, &error)) {
        fprintf(stderr, "%s\n", error.data);
        exit(EXIT_FAILURE);
    }
    return params;
}

static GroupList find_with(size_t threads, const Graph *graph, size_t min_size, uint32_t passes) {
    Pool *pool = pool_start(threads);
    GroupList found = find_cliques(pool, graph, min_size, passes);
    pool_stop(pool);
    return found;
}

static GroupList find_all_with(size_t threads, const Graph *graph, size_t min_size) {
    Pool *pool = pool_start(threads);
    GroupList found = find_all_cliques(pool, graph, min_size);
    pool_stop(pool);
    return found;
}

/* Tables, sorting and text. */

static void test_tables_hold_what_was_added(void) {
    IdSet set = {0};
    IdMap map = {0};
    StrMap names = {0};
    CHECK(!id_set_contains(&set, 0));
    CHECK(str_map_get(&names, slice_of("1")) == NULL);
    for (size_t i = 0; i < 1000; i++) {
        Str name = str_format("%zu", i * 7);
        CHECK(id_set_add(&set, i * 7));
        CHECK(!id_set_add(&set, i * 7));
        CHECK(id_map_get_or_add(&map, i * 7, i) == i);
        CHECK(id_map_get_or_add(&map, i * 7, 5555) == i);
        CHECK(str_map_add(&names, str_slice(&name), i));
        CHECK(!str_map_add(&names, str_slice(&name), 5555));
        str_free(&name);
    }
    for (size_t i = 0; i < 7000; i++) {
        CHECK(id_set_contains(&set, i) == (i % 7 == 0));
        Str name = str_format("%zu", i);
        const size_t *value = str_map_get(&names, str_slice(&name));
        CHECK(i % 7 == 0 ? value != NULL && *value == i / 7 : value == NULL);
        str_free(&name);
    }
    id_set_free(&set);
    id_map_free(&map);
    str_map_free(&names);
}

/* From the reference implementation's test vectors, which use the same key. */
static void test_hash_is_siphash_1_3(void) {
    CHECK(hash_bytes("", 0) == UINT64_C(0xabac0158050fc4dc));
    CHECK(hash_bytes("\0", 1) == UINT64_C(0xc9f49bf37d57ca93));
    char bytes[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    CHECK(hash_bytes(bytes, 8) == hash_bytes(bytes, 8));
#ifndef FAST_HASH
    size_t id;
    memcpy(&id, bytes, sizeof id);
    CHECK(hash_id(id) == hash_bytes(bytes, 8));
#endif
}

static void test_sorting_is_stable(void) {
    uint32_t state = 5;
    for (size_t count = 0; count < 200; count++) {
        SortItem items[200];
        for (size_t i = 0; i < count; i++) {
            state = state * 1103515245u + 12345u;
            items[i] = (SortItem){(state >> 16) % 5, (state >> 20) % 3, i};
        }
        stable_sort(items, count);
        for (size_t i = 1; i < count; i++) {
            SortItem a = items[i - 1];
            SortItem b = items[i];
            CHECK(a.key < b.key ||
                  (a.key == b.key && (a.next_key < b.next_key ||
                                      (a.next_key == b.next_key && a.value < b.value))));
        }
    }
}

static void test_utf8(void) {
    CHECK(utf8_is_valid(slice_of("José €𝄞")));
    CHECK(utf8_length(slice_of("José €𝄞")) == 7);
    const char *const invalid[] = {"\xe9",         "\xc0\x80",         "\xe0\x80\x80",
                                   "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf0\x80\x80\x80",
                                   "\xff",         "\xe2\x82"};
    for (size_t i = 0; i < COUNT(invalid); i++) {
        CHECK(!utf8_is_valid(slice_of(invalid[i])));
    }
    CHECK(slice_equals(utf8_prefix(slice_of("née"), 2), slice_of("né")));
    CHECK(slice_equals(utf8_prefix(slice_of("née"), 9), slice_of("née")));
    CHECK(slice_equals(utf8_trim(slice_of(" \t\u00a0\u2003a é\u3000\r")), slice_of("a é")));
    CHECK(utf8_trim(slice_of(" \u2028 ")).len == 0);
    Str decoded = utf8_from_latin1(slice_of("Jos\xe9"));
    CHECK(slice_equals(str_slice(&decoded), slice_of("José")));
    str_free(&decoded);
}

static void test_numbers_are_parsed_strictly(void) {
    size_t size;
    CHECK(parse_size(slice_of("+12"), &size) && size == 12);
    CHECK(parse_size(slice_of("18446744073709551615"), &size) && size == SIZE_MAX);
    const char *const bad_sizes[] = {"", "+", "-1", "1x", " 1", "18446744073709551616", "0x1"};
    for (size_t i = 0; i < COUNT(bad_sizes); i++) {
        CHECK(!parse_size(slice_of(bad_sizes[i]), &size));
    }
    int64_t number;
    CHECK(parse_int64(slice_of("-9223372036854775808"), &number) && number == INT64_MIN);
    CHECK(parse_int64(slice_of("9223372036854775807"), &number) && number == INT64_MAX);
    CHECK(parse_int64(slice_of("-0"), &number) && number == 0);
    CHECK(!parse_int64(slice_of("9223372036854775808"), &number));
    CHECK(!parse_int64(slice_of("-"), &number));
    double value;
    const char *const good[] = {"1", "-1.5", ".5", "5.", "1e3", "1E-3", "inf", "NaN", "+Infinity"};
    for (size_t i = 0; i < COUNT(good); i++) {
        CHECK(parse_double(slice_of(good[i]), &value));
    }
    const char *const bad[] = {"", ".", "e5", "1e", "0x10", "1 ", "nan(1)", "--1", "1.2.3"};
    for (size_t i = 0; i < COUNT(bad); i++) {
        CHECK(!parse_double(slice_of(bad[i]), &value));
    }
}

static void check_csv(const char *line, size_t count, const char *const *expected) {
    StrList fields = split_csv_line(slice_of(line));
    bool same = fields.len == count;
    for (size_t i = 0; same && i < count; i++) {
        same = slice_equals(str_slice(&fields.items[i]), slice_of(expected[i]));
    }
    if (!same) {
        fprintf(stderr, "CSV line: %s\n", line);
    }
    CHECK(same);
    str_list_free(&fields);
}

static void test_csv_lines_are_split_leniently(void) {
    check_csv("a,b", 2, (const char *[]){"a", "b"});
    check_csv("\"a, b\" , c", 2, (const char *[]){"a, b", "c"});
    check_csv("\"a \"\"x\"\"\",b", 2, (const char *[]){"a \"x\"", "b"});
    check_csv("\"a,b", 2, (const char *[]){"a", "b"});
    check_csv("a,", 2, (const char *[]){"a", ""});
    check_csv("\" a \", b ", 2, (const char *[]){"a", "b"});
    check_csv("\"\",b", 2, (const char *[]){"", "b"});
    check_csv("a, \"b\"", 2, (const char *[]){"a", "\"b\""});
    check_csv("\ufeff\r\"a\",b\rc", 2, (const char *[]){"a", "b"});
    check_csv("\"a\"x\"\",b", 2, (const char *[]){"ax\"\"", "b"});
}

/* Graphs and groups. */

static void test_graph_links_are_symmetric_and_unique(void) {
    Graph graph = {0};
    NodeId a = add_node(&graph, "a");
    NodeId b = add_node(&graph, "b");
    CHECK(a == 0 && b == 1 && add_node(&graph, "a") == a && graph.len == 2);
    CHECK(graph_id_of(&graph, slice_of("missing")) == NO_ID);
    CHECK(graph_add_link(&graph, a, b));
    CHECK(!graph_add_link(&graph, b, a));
    CHECK(!graph_add_link(&graph, a, a));
    CHECK(graph_are_linked(&graph, a, b) && graph_are_linked(&graph, b, a));
    CHECK(graph_links(&graph, a)->len == 1 && graph_links(&graph, b)->len == 1);
    graph_free(&graph);
}

static void test_ids_are_found_anywhere_in_a_list(void) {
    for (size_t size = 0; size < 40; size++) {
        Group group = range_group("g", 100, 100 + size);
        for (NodeId id = 99; id <= 100 + size; id++) {
            CHECK(contains_id(&group.members, id) == (id >= 100 && id < 100 + size));
        }
        group_free(&group);
    }
}

static void test_sorting_and_renaming_groups(void) {
    GroupList groups = {0};
    group_list_push(&groups, range_group("small", 1, 2));
    group_list_push(&groups, range_group("big1", 1, 3));
    group_list_push(&groups, range_group("big2", 3, 5));
    sort_by_size(&groups);
    CHECK(has_name(&groups.items[0], "big1") && has_name(&groups.items[1], "big2") &&
          has_name(&groups.items[2], "small"));
    rename_groups(&groups, slice_of("testing"));
    CHECK(has_name(&groups.items[0], "testing00000") && has_name(&groups.items[2], "testing00002"));
    group_list_free(&groups);
}

static void test_subsets_are_removed(void) {
    GroupList groups = {0};
    group_list_push(&groups, make_group("sub", (NodeId[]){2, 1}, 2));
    group_list_push(&groups, range_group("super", 1, 4));
    group_list_push(&groups, make_group("other", (NodeId[]){3, 4}, 2));
    group_list_push(&groups, make_group("same", (NodeId[]){4, 3}, 2));
    remove_subsets(&groups);
    CHECK(groups.len == 2 && has_name(&groups.items[0], "super") &&
          has_name(&groups.items[1], "other"));
    group_list_free(&groups);
}

static void test_repeated_names_get_unused_suffixes(void) {
    const char *const before[] = {"a", "a", "a-1", "a"};
    const char *const after[] = {"a", "a-2", "a-1", "a-3"};
    GroupList groups = {0};
    for (size_t i = 0; i < 4; i++) {
        group_list_push(&groups, range_group(before[i], 0, 0));
    }
    uniquify_names(&groups);
    for (size_t i = 0; i < 4; i++) {
        CHECK(has_name(&groups.items[i], after[i]));
    }
    group_list_free(&groups);
}

/* Parameters. */

static void check_links(const char *path, const size_t (*expected)[2], size_t count) {
    GroupParams params = read_params(path);
    for (size_t i = 0; i < count; i++) {
        CHECK(params_min_links(&params, expected[i][0]) == expected[i][1]);
    }
    params_free(&params);
}

static void test_params_files(void) {
    const size_t densities[][2] = {{2, 1},  {3, 2},  {4, 3},  {9, 6}, {10, 6},
                                   {13, 7}, {16, 8}, {17, 9}, {40, 20}};
    check_links("testdata/test_params.txt", densities, COUNT(densities));
    const size_t links[][2] = {{2, 1}, {3, 2}, {4, 3}, {9, 6}, {10, 7}, {13, 7}, {16, 8}};
    check_links("testdata/test_params2.txt", links, COUNT(links));
    GroupParams params;
    Str error = {0};
    CHECK(!params_read("testdata/none.txt", &params, &error));
    CHECK(strstr(error.data, "testdata/none.txt: ") == error.data);
    str_free(&error);
}

static void test_params_lines(void) {
    Requirement a;
    Requirement b;
    Str error = {0};
    for (size_t size = 2; size < 200; size++) {
        for (size_t links = 2; links < size; links++) {
            Str count = str_format("%zu %zu", size, links);
            Str density = str_format("%zu %.17g", size, (double)links / (double)size);
            CHECK(params_parse_line(str_slice(&count), &a, &error) && a.min_links == links);
            CHECK(params_parse_line(str_slice(&density), &b, &error) && b.min_links == links);
            str_free(&count);
            str_free(&density);
        }
    }
    const char *const bad[] = {"5", "5 1 2", "x 1", "0 1", "5 x", "5 -1", "5 NaN"};
    for (size_t i = 0; i < COUNT(bad); i++) {
        CHECK(!params_parse_line(slice_of(bad[i]), &a, &error));
        str_free(&error);
    }
}

/* Candidates and growth. */

static void test_candidates_need_enough_links_and_best_come_first(void) {
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){10, 10}, 2);
    const NodeList *members = &groups.items[0].members;
    NodeId five = attach(&graph, "five", members->items, 5);
    NodeId seven = attach(&graph, "seven", members->items, 7);
    CandidateList found = find_candidates(&graph, members, 5);
    CHECK(found.len == 2 && found.items[0].id == seven && found.items[1].id == five);
    CHECK(found.items[0].group_links == 7);
    candidate_list_free(&found);
    found = find_candidates(&graph, members, 6);
    CHECK(found.len == 1 && found.items[0].id == seven);
    candidate_list_free(&found);
    group_list_free(&groups);
    graph_free(&graph);
}

static void test_ties_between_candidates(void) {
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){3, 3}, 2);
    const NodeList *members = &groups.items[0].members;
    NodeId loner = attach(&graph, "loner", members->items, 3);
    NodeId a = attach(&graph, "a", members->items, 3);
    NodeId b = attach(&graph, "b", members->items, 3);
    graph_add_link(&graph, a, b);
    NodeList ranked = ranked_candidates(&graph, members, 3);
    /* Those that link to each other come first. */
    CHECK(ranked.len == 3 && ranked.items[0] == a && ranked.items[1] == b &&
          ranked.items[2] == loner);
    node_list_free(&ranked);
    /* Without that, those with fewer links overall come first. */
    CandidateList found = find_candidates(&graph, members, 3);
    CHECK(found.len == 3 && found.items[0].id == loner);
    candidate_list_free(&found);
    group_list_free(&groups);
    graph_free(&graph);
}

static void test_groups_grow_to_include_dense_neighbors_only(void) {
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){10, 10}, 2);
    attach(&graph, "five", groups.items[0].members.items, 5);
    NodeId eight = attach(&graph, "eight", groups.items[0].members.items, 8);
    GroupParams params = read_params("testdata/test_params.txt");
    GroupList grown = grow_all_ways(&graph, &groups.items[0], &params);
    CHECK(grown.len == 1 && grown.items[0].members.len == 11 &&
          contains_id(&grown.items[0].members, eight));
    group_list_free(&grown);
    grown = grow_all_ways(&graph, &groups.items[1], &params);
    CHECK(grown.len == 0);
    group_list_free(&grown);
    params_free(&params);
    group_list_free(&groups);
    graph_free(&graph);
}

/* Finding cliques. */

static void test_small_cliques_are_found_only_on_request(void) {
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){3, 2}, 2);
    const size_t expected[] = {2, 2, 2, 1, 0};
    for (size_t min_size = 0; min_size < COUNT(expected); min_size++) {
        GroupList found = find_with(1, &graph, min_size, 1);
        CHECK(found.len == expected[min_size]);
        CHECK(found.len == 0 || has_name(&found.items[0], "cliquetoolDense00000"));
        group_list_free(&found);
    }
    group_list_free(&groups);
    graph_free(&graph);
}

static void test_an_empty_graph_has_no_cliques(void) {
    Graph graph = {0};
    GroupList found = find_with(2, &graph, 3, PASSES_UNTIL_DONE);
    CHECK(found.len == 0);
    group_list_free(&found);
    found = find_all_with(2, &graph, 3);
    CHECK(found.len == 0);
    group_list_free(&found);
}

static void test_rechecking_finds_a_clique_hidden_by_others(void) {
    /* The middle triangle 0-1-2 shares each of its links with an outer one. */
    const NodeId triangles[][3] = {{0, 1, 3}, {1, 2, 4}, {0, 2, 5}, {1, 3, 4}, {2, 4, 5}, {0, 3, 5}};
    Graph graph = {0};
    add_numbered_nodes(&graph, 6);
    GroupList found = {0};
    for (size_t i = 0; i < COUNT(triangles); i++) {
        link_all(&graph, triangles[i], 3);
        group_list_push(&found, make_group("", triangles[i], 3));
    }
    Pool *pool = pool_start(2);
    search_for_missed(pool, &graph, &found, PASSES_UNTIL_DONE);
    pool_stop(pool);
    CHECK(found.len == 8);
    CHECK(contains_group(&found, (NodeId[]){0, 1, 2}, 3));
    CHECK(contains_group(&found, (NodeId[]){3, 4, 5}, 3));
    group_list_free(&found);
    graph_free(&graph);
}

/* Grow a clique in the plainest way, checking against what is known at every
 * step. Takes ownership of `clique`. */
static void grow_plainly(const Graph *graph, NodeList clique, GroupList *found, size_t smallest) {
    while (add_best(graph, &clique)) {
        if (is_covered(found->items, found->len, &clique)) {
            node_list_free(&clique);
            return;
        }
    }
    if (clique.len < smallest || is_covered(found->items, found->len, &clique)) {
        node_list_free(&clique);
        return;
    }
    group_list_push(found, (Group){.members = clique});
}

static bool all_in_two_groups(const GroupList *groups, size_t count, const NodeList *members) {
    for (size_t i = 0; i < members->len; i++) {
        size_t memberships = 0;
        for (size_t j = 0; j < count; j++) {
            memberships += contains_id(&groups->items[j].members, members->items[i]);
        }
        if (memberships < 2) {
            return false;
        }
    }
    return true;
}

static void recheck_plainly(const Graph *graph, const NodeList *members, GroupList *found) {
    for (size_t i = 0; i < members->len; i++) {
        NodeList rest = node_list_clone(members);
        node_list_remove(&rest, i);
        CandidateList others = find_candidates(graph, &rest, rest.len);
        for (size_t j = 0; j < others.len; j++) {
            if (others.items[j].id != members->items[i]) {
                NodeList start = node_list_clone(&rest);
                node_list_push(&start, others.items[j].id);
                grow_plainly(graph, start, found, 0);
            }
        }
        candidate_list_free(&others);
        node_list_free(&rest);
    }
}

static GroupList find_plainly(const Graph *graph, size_t min_size, uint32_t passes) {
    GroupList found = {0};
    for (NodeId id = 0; id < graph->len; id++) {
        const NodeList *links = graph_links(graph, id);
        for (size_t i = 0; links->len + 1 >= min_size && i < links->len; i++) {
            NodeList start = {0};
            node_list_push(&start, id);
            node_list_push(&start, links->items[i]);
            grow_plainly(graph, start, &found, min_size < 3 ? min_size : 3);
        }
    }
    size_t start = 0;
    for (uint32_t pass = 1; pass < passes; pass++) {
        size_t count = found.len;
        for (size_t i = start; i < count; i++) {
            /* Copied because the list can move as it grows. */
            NodeList members = node_list_clone(&found.items[i].members);
            if (all_in_two_groups(&found, count, &members)) {
                recheck_plainly(graph, &members, &found);
            }
            node_list_free(&members);
        }
        start = count;
    }
    sort_by_size(&found);
    rename_groups(&found, slice_of("cliquetoolDense"));
    return found;
}

static void test_any_number_of_threads_finds_the_same_as_one_at_a_time(void) {
    const uint32_t graphs[][2] = {{12, 50}, {40, 15}, {40, 40}, {60, 25}, {30, 80}};
    const size_t min_sizes[] = {0, 1, 2, 3, 5};
    const size_t threads[] = {1, 2, 3, 8};
    uint32_t state = 3;
    for (size_t g = 0; g < COUNT(graphs); g++) {
        for (size_t m = 0; m < COUNT(min_sizes); m++) {
            Graph graph = random_graph(graphs[g][0], graphs[g][1], &state);
            for (uint32_t passes = 1; passes <= 3; passes++) {
                GroupList expected = find_plainly(&graph, min_sizes[m], passes);
                for (size_t t = 0; t < COUNT(threads); t++) {
                    GroupList found = find_with(threads[t], &graph, min_sizes[m], passes);
                    CHECK(same_groups(&found, &expected));
                    group_list_free(&found);
                }
                group_list_free(&expected);
            }
            graph_free(&graph);
        }
    }
}

static bool is_maximal_clique(const Graph *graph, const NodeList *ids) {
    for (NodeId id = 0; id < graph->len; id++) {
        size_t links = graph_links_into(graph, id, ids);
        if (contains_id(ids, id) ? links != ids->len - 1 : links == ids->len) {
            return false;
        }
    }
    return true;
}

/* Check every subset of the nodes, for comparison. */
static void check_against_brute_force(const Graph *graph, size_t min_size) {
    GroupList found = find_all_with(2, graph, min_size);
    size_t expected = 0;
    for (uint32_t bits = 0; bits < 1u << graph->len; bits++) {
        NodeList ids = {0};
        for (NodeId id = 0; id < graph->len; id++) {
            if (bits >> id & 1) {
                node_list_push(&ids, id);
            }
        }
        if (ids.len >= min_size && is_maximal_clique(graph, &ids)) {
            expected++;
            CHECK(contains_group(&found, ids.items, ids.len));
        }
        node_list_free(&ids);
    }
    CHECK(found.len == expected);
    group_list_free(&found);
}

static void test_exact_finds_the_same_as_brute_force(void) {
    const uint32_t percents[] = {10, 30, 50, 70, 90, 100};
    uint32_t state = 1;
    for (size_t p = 0; p < COUNT(percents); p++) {
        for (size_t size = 2; size <= 10; size++) {
            Graph graph = random_graph(size, percents[p], &state);
            for (size_t min_size = 2; min_size <= 4; min_size++) {
                check_against_brute_force(&graph, min_size);
            }
            graph_free(&graph);
        }
    }
}

static void test_threads_do_not_affect_exact(void) {
    uint32_t state = 7;
    Graph graph = random_graph(60, 40, &state);
    GroupList expected = find_all_with(1, &graph, 3);
    CHECK(expected.len > 100);
    for (size_t threads = 2; threads <= 8; threads *= 2) {
        GroupList found = find_all_with(threads, &graph, 3);
        CHECK(same_groups(&found, &expected));
        group_list_free(&found);
    }
    group_list_free(&expected);
    graph_free(&graph);
}

/* Building, merging and pruning. */

static void test_alternative_expansions_get_unique_names(void) {
    /* Size 5 needs 4 links, and each of these two links to all 4 members but
     * not to the other, so they cannot both be added. */
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){4}, 1);
    attach(&graph, "a", groups.items[0].members.items, 4);
    attach(&graph, "b", groups.items[0].members.items, 4);
    GroupParams params = read_params("testdata/2002_NCAAF-params.txt");
    build_groups(&graph, &groups, &params);
    CHECK(groups.len == 2 && has_name(&groups.items[0], "group0") &&
          has_name(&groups.items[1], "group0-1"));
    CHECK(has_members(&groups.items[0], (NodeId[]){0, 1, 2, 3, 4}, 5));
    CHECK(has_members(&groups.items[1], (NodeId[]){0, 1, 2, 3, 5}, 5));
    params_free(&params);
    group_list_free(&groups);
    graph_free(&graph);
}

static void check_merge(double ratio, NodeId b_first, NodeId b_end, NodeId c_first, NodeId c_end,
                        size_t expected) {
    GroupList groups = {0};
    group_list_push(&groups, range_group("a", 0, 10));
    group_list_push(&groups, range_group("b", b_first, b_end));
    group_list_push(&groups, range_group("c", c_first, c_end));
    merge_groups(&groups, ratio);
    CHECK(groups.len == expected);
    CHECK(has_name(&groups.items[0], "a"));
    group_list_free(&groups);
}

static void test_merging(void) {
    check_merge(0.6, 5, 15, 100, 105, 3); /* Half shared is not enough. */
    check_merge(0.5, 5, 15, 100, 105, 2); /* A ratio met exactly is. */
    check_merge(0.7, 3, 13, 100, 105, 2);
    /* c overlaps a too little, but overlaps a and b together enough. */
    check_merge(0.65, 2, 12, 4, 13, 1);
}

static void test_pruning(void) {
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){8, 3, 8}, 3);
    GroupList expected = clone_groups(&groups);
    group_free(&expected.items[1]);
    expected.items[1] = expected.items[2];
    expected.len = 2;
    for (size_t i = 0; i < groups.len; i++) {
        Str name = str_format("weak%zu", i);
        NodeList *members = &groups.items[i].members;
        node_list_push(members, attach(&graph, name.data, members->items, 1));
        str_free(&name);
    }
    GroupParams params = read_params("testdata/test_params.txt");
    prune_groups(&graph, &groups, &params, 4);
    CHECK(same_groups(&groups, &expected));
    params_free(&params);
    group_list_free(&expected);
    group_list_free(&groups);
    graph_free(&graph);
}

/* Reports. */

static bool report_has(const Graph *graph, const GroupList *groups, Format format, Order order,
                       const char *text) {
    Str report = render_report(graph, groups, format, order);
    bool has = strstr(report.data, text) != NULL;
    str_free(&report);
    return has;
}

static void test_related_groups_are_listed(void) {
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){6}, 1);
    group_list_push(&groups, make_group("inner", groups.items[0].members.items, 4));
    const char *const expected[] = {
        "### Related groups (3+ common nodes):", "= 4/4 (100.00%) |          inner |",
        "### This group is a subset of:", "4/6 (66.67%) |         group0 |"};
    for (size_t i = 0; i < COUNT(expected); i++) {
        CHECK(report_has(&graph, &groups, FORMAT_MARKDOWN, ORDER_SIZE, expected[i]));
    }
    group_list_free(&groups);
    graph_free(&graph);
}

static void test_long_candidate_lists_are_cut_short(void) {
    Graph graph = {0};
    GroupList groups = add_cliques(&graph, (size_t[]){4}, 1);
    for (size_t i = 0; i < 13; i++) {
        Str name = str_format("extra%zu", i);
        attach(&graph, name.data, groups.items[0].members.items, 2);
        str_free(&name);
    }
    CHECK(report_has(&graph, &groups, FORMAT_MARKDOWN, ORDER_SIZE, "+ extra9 "));
    CHECK(!report_has(&graph, &groups, FORMAT_MARKDOWN, ORDER_SIZE, "extra10"));
    CHECK(report_has(&graph, &groups, FORMAT_MARKDOWN, ORDER_SIZE, "[3 more...]"));
    group_list_free(&groups);
    graph_free(&graph);
}

static void test_odd_groups_do_not_break_the_report(void) {
    Graph graph = {0};
    NodeId loner = add_node(&graph, "<löner|with-a-very-long-näme>");
    GroupList groups = {0};
    group_list_push(&groups, make_group("one", &loner, 1));
    group_list_push(&groups, range_group("none", 0, 0));
    CHECK(report_has(&graph, &groups, FORMAT_MARKDOWN, ORDER_CONCERN,
                     "|     <löner\\|with-a-very-l |"));
    CHECK(report_has(&graph, &groups, FORMAT_HTML, ORDER_SIZE,
                     "<td>&lt;löner|with-a-very-long-näme&gt;</td>"));
    CHECK(!report_has(&graph, &groups, FORMAT_MARKDOWN, ORDER_SIZE, "nan"));
    group_list_free(&groups);
    graph_free(&graph);
}

int main(void) {
    test_tables_hold_what_was_added();
    test_hash_is_siphash_1_3();
    test_sorting_is_stable();
    test_utf8();
    test_numbers_are_parsed_strictly();
    test_csv_lines_are_split_leniently();
    test_graph_links_are_symmetric_and_unique();
    test_ids_are_found_anywhere_in_a_list();
    test_sorting_and_renaming_groups();
    test_subsets_are_removed();
    test_repeated_names_get_unused_suffixes();
    test_params_files();
    test_params_lines();
    test_candidates_need_enough_links_and_best_come_first();
    test_ties_between_candidates();
    test_groups_grow_to_include_dense_neighbors_only();
    test_small_cliques_are_found_only_on_request();
    test_an_empty_graph_has_no_cliques();
    test_rechecking_finds_a_clique_hidden_by_others();
    test_any_number_of_threads_finds_the_same_as_one_at_a_time();
    test_exact_finds_the_same_as_brute_force();
    test_threads_do_not_affect_exact();
    test_alternative_expansions_get_unique_names();
    test_merging();
    test_pruning();
    test_related_groups_are_listed();
    test_long_candidate_lists_are_cut_short();
    test_odd_groups_do_not_break_the_report();
    if (failures != 0) {
        fprintf(stderr, "%d checks failed\n", failures);
        return EXIT_FAILURE;
    }
    puts("All unit tests passed");
    return EXIT_SUCCESS;
}
