/* Unit tests for finding the largest clique. */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "find.h"
#include "maximum.h"
#include "maximum/parts.h"
#include "maximum/sample.h"

static int failures = 0;

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            failures++;                                                           \
        }                                                                         \
    } while (0)

#define COUNT(array) (sizeof(array) / sizeof *(array))

/* A graph with roughly `percent_linked` of the possible links. */
static Graph random_graph(size_t size, uint32_t percent_linked, uint32_t *state) {
    Graph graph = {0};
    for (NodeId a = 0; a < size; a++) {
        Str name = str_format("%zu", a);
        graph_add_node(&graph, str_slice(&name));
        str_free(&name);
        for (NodeId b = 0; b < a; b++) {
            *state = *state * 1103515245u + 12345u;
            if ((*state >> 16) % 100 < percent_linked) {
                graph_add_link(&graph, a, b);
            }
        }
    }
    return graph;
}

static LargestClique find_with(size_t threads, const Graph *graph, double time_limit) {
    Pool *pool = pool_start(threads);
    LargestClique largest = find_largest_clique(pool, graph, time_limit);
    pool_stop(pool);
    return largest;
}

static bool is_clique(const Graph *graph, const NodeList *ids) {
    for (size_t i = 0; i < ids->len; i++) {
        if (graph_links_into(graph, ids->items[i], ids) != ids->len - 1) {
            return false;
        }
    }
    return true;
}

static bool same_ids(const NodeList *a, const NodeList *b) {
    for (size_t i = 0; i < a->len && i < b->len; i++) {
        if (a->items[i] != b->items[i]) {
            return false;
        }
    }
    return a->len == b->len;
}

static size_t largest_of_every_clique(const Graph *graph) {
    Pool *pool = pool_start(2);
    GroupList all = find_all_cliques(pool, graph, 2);
    size_t size = all.len == 0 ? 1 : all.items[0].members.len;
    group_list_free(&all);
    pool_stop(pool);
    return size;
}

static void test_it_is_as_large_as_when_finding_every_clique(void) {
    const size_t sizes[] = {1, 3, 12, 40, 64, 70};
    const uint32_t percents[] = {0, 5, 30, 60, 75};
    const size_t threads[] = {1, 2, 5};
    uint32_t state = 5;
    for (size_t s = 0; s < COUNT(sizes); s++) {
        for (size_t p = 0; p < COUNT(percents); p++) {
            Graph graph = random_graph(sizes[s], percents[p], &state);
            LargestClique first = find_with(1, &graph, NO_TIME_LIMIT);
            CHECK(first.members.len == largest_of_every_clique(&graph));
            CHECK(first.is_proven && is_clique(&graph, &first.members));
            for (size_t t = 1; t < COUNT(threads); t++) {
                LargestClique other = find_with(threads[t], &graph, NO_TIME_LIMIT);
                CHECK(same_ids(&first.members, &other.members));
                node_list_free(&other.members);
            }
            node_list_free(&first.members);
            graph_free(&graph);
        }
    }
}

static void test_a_planted_clique_is_found(void) {
    uint32_t state = 8;
    Graph graph = random_graph(150, 50, &state);
    /* Link every tenth node to the others. */
    for (NodeId a = 0; a < graph.len; a += 10) {
        for (NodeId b = 0; b < a; b += 10) {
            graph_add_link(&graph, a, b);
        }
    }
    LargestClique one = find_with(1, &graph, NO_TIME_LIMIT);
    LargestClique four = find_with(4, &graph, NO_TIME_LIMIT);
    CHECK(one.members.len >= 15 && is_clique(&graph, &one.members));
    CHECK(same_ids(&one.members, &four.members));
    node_list_free(&one.members);
    node_list_free(&four.members);
    graph_free(&graph);
}

static void test_an_empty_graph_has_no_clique(void) {
    Graph graph = {0};
    LargestClique largest = find_with(2, &graph, NO_TIME_LIMIT);
    CHECK(largest.members.len == 0 && largest.is_proven);
    node_list_free(&largest.members);
}

static void test_running_out_of_time_still_gives_a_clique(void) {
    uint32_t state = 7;
    Graph graph = random_graph(200, 90, &state);
    LargestClique largest = find_with(2, &graph, 0.001);
    CHECK(!largest.is_proven);
    CHECK(largest.members.len > 2 && is_clique(&graph, &largest.members));
    node_list_free(&largest.members);
    graph_free(&graph);
}

/* Every step takes a long time for this, so each must watch the time. */
static void test_a_time_limit_is_kept_for_a_large_dense_graph(void) {
    uint32_t state = 9;
    Graph graph = random_graph(1000, 99, &state);
    time_t start = time(NULL);
    LargestClique largest = find_with(2, &graph, 0.001);
    /* This would be far longer without any limit. */
    CHECK(time(NULL) - start < 30);
    CHECK(is_clique(&graph, &largest.members));
    node_list_free(&largest.members);
    graph_free(&graph);
}

static void test_a_hub_is_handled(void) {
    uint32_t state = 10;
    Graph graph = random_graph(1000, 1, &state);
    for (NodeId id = 1; id < graph.len; id++) {
        graph_add_link(&graph, 0, id);
    }
    LargestClique largest = find_with(2, &graph, NO_TIME_LIMIT);
    CHECK(largest.members.len == largest_of_every_clique(&graph));
    CHECK(largest.members.len > 2 && largest.members.items[0] == 0);
    node_list_free(&largest.members);
    graph_free(&graph);
}

static LargestClique hunt_with(size_t threads, const Graph *graph, double seconds, uint64_t seed) {
    Pool *pool = pool_start(threads);
    LargestClique largest = hunt_for_clique(pool, graph, seconds, seed);
    pool_stop(pool);
    return largest;
}

static void test_a_hunt_finds_the_largest_in_small_graphs(void) {
    const uint32_t percents[] = {30, 60, 85};
    uint32_t state = 11;
    for (size_t p = 0; p < COUNT(percents); p++) {
        Graph graph = random_graph(70, percents[p], &state);
        LargestClique expected = find_with(2, &graph, NO_TIME_LIMIT);
        for (size_t threads = 1; threads <= 3; threads += 2) {
            /* Checks for races make this far slower. */
            LargestClique hunted = hunt_with(threads, &graph, 0.5, 0);
            CHECK(hunted.members.len == expected.members.len);
            CHECK(is_clique(&graph, &hunted.members));
            node_list_free(&hunted.members);
        }
        node_list_free(&expected.members);
        graph_free(&graph);
    }
}

static void test_a_hunt_stops_once_nothing_larger_is_possible(void) {
    time_t start = time(NULL);
    uint32_t state = 12;
    const size_t sizes[] = {0, 1, 90};
    for (size_t s = 0; s < COUNT(sizes); s++) {
        Graph graph = random_graph(sizes[s], 100, &state);
        LargestClique hunted = hunt_with(3, &graph, 600, 1);
        CHECK(hunted.is_proven && hunted.members.len == sizes[s]);
        node_list_free(&hunted.members);
        graph_free(&graph);
    }
    CHECK(time(NULL) - start < 300);
}

/* The clique is among the nodes with the fewest links, so it is not in the part of
 * the graph that could be sampled at once. */
static void test_a_hunt_finds_a_clique_anywhere_in_a_large_graph(void) {
    enum { CLIQUE = 12, CORE = MAX_SAMPLED + 100 };
    Graph graph = {0};
    for (NodeId id = 0; id < CLIQUE + CORE; id++) {
        Str name = str_format("%zu", id);
        graph_add_node(&graph, str_slice(&name));
        str_free(&name);
    }
    /* Only odd and even nodes are linked, so there are no triangles. */
    for (size_t i = 0; i < CORE; i++) {
        for (size_t offset = 1; offset < 16; offset += 2) {
            graph_add_link(&graph, CLIQUE + i, CLIQUE + (i + offset) % CORE);
        }
    }
    for (NodeId id = 0; id < CLIQUE; id++) {
        for (NodeId other = 0; other < id; other++) {
            graph_add_link(&graph, id, other);
        }
        /* These mislead the simple way to grow a clique. */
        graph_add_link(&graph, id, CLIQUE + id * 50);
    }
    /* Checks for races make this far slower. */
    LargestClique hunted = hunt_with(2, &graph, 4, 1);
    CHECK(hunted.members.len == CLIQUE && hunted.members.items[CLIQUE - 1] == CLIQUE - 1);
    CHECK(is_clique(&graph, &hunted.members));
    node_list_free(&hunted.members);
    graph_free(&graph);
}

static bool never_stop(void *context) {
    (void)context;
    return false;
}

/* The limit is only for speed and memory, so it must not change the result. */
static void test_samples_are_the_same_with_or_without_lists(void) {
    uint32_t state = 15;
    Graph graph = random_graph(150, 80, &state);
    Parts parts = split_graph(&graph);
    Matrix matrix;
    CHECK(matrix_to_sample(&parts, 0, &matrix));
    size_t size = matrix.parts.len;
    Unlinked with = unlinked_new(&matrix, size);
    Unlinked without = unlinked_new(&matrix, size - 1);
    CHECK(with.starts != NULL && without.starts == NULL);
    SampleCalls calls = {.should_stop = never_stop};
    NodeList first = sample_cliques(&with, 9, 2000000, 150, calls);
    NodeList second = sample_cliques(&without, 9, 2000000, 150, calls);
    CHECK(first.len > 2 && same_ids(&first, &second));
    node_list_free(&first);
    node_list_free(&second);
    unlinked_free(&with);
    unlinked_free(&without);
    matrix_free(&matrix);
    free_parts(&parts);
    graph_free(&graph);
}

static void test_a_short_hunt_still_gives_a_clique(void) {
    uint32_t state = 13;
    Graph graph = random_graph(300, 90, &state);
    LargestClique hunted = hunt_with(2, &graph, 0.001, 3);
    CHECK(!hunted.is_proven);
    CHECK(hunted.members.len > 2 && is_clique(&graph, &hunted.members));
    node_list_free(&hunted.members);
    graph_free(&graph);
}

int main(void) {
    test_samples_are_the_same_with_or_without_lists();
    test_a_hunt_finds_the_largest_in_small_graphs();
    test_a_hunt_stops_once_nothing_larger_is_possible();
    test_a_short_hunt_still_gives_a_clique();
    test_a_hunt_finds_a_clique_anywhere_in_a_large_graph();
    test_a_time_limit_is_kept_for_a_large_dense_graph();
    test_a_hub_is_handled();
    test_it_is_as_large_as_when_finding_every_clique();
    test_a_planted_clique_is_found();
    test_an_empty_graph_has_no_clique();
    test_running_out_of_time_still_gives_a_clique();
    if (failures != 0) {
        fprintf(stderr, "%d checks failed\n", failures);
        return EXIT_FAILURE;
    }
    puts("All tests of the largest clique passed");
    return EXIT_SUCCESS;
}
