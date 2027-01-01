#include "parts.h"

#include <stdlib.h>

#include "../find.h"
#include "../memory.h"

Parts split_graph(const Graph *graph) {
    Parts parts = {
        .graph = graph,
        .order = fewest_links_first(graph),
        .later = xcalloc(graph->len, sizeof(NodeList)),
    };
    size_t *position = xcalloc(graph->len, sizeof *position);
    for (size_t i = 0; i < graph->len; i++) {
        position[parts.order.items[i]] = i;
    }
    for (size_t i = graph->len; i-- > 0;) {
        const NodeList *links = graph_links(graph, parts.order.items[i]);
        for (size_t j = 0; j < links->len; j++) {
            if (position[links->items[j]] < i) {
                node_list_push(&parts.later[position[links->items[j]]], i);
            }
        }
    }
    free(position);
    for (size_t i = 0; i < graph->len; i++) {
        size_t most = most_in_part(&parts, i);
        parts.highest_most = most > parts.highest_most ? most : parts.highest_most;
    }
    return parts;
}

void free_parts(Parts *parts) {
    for (size_t i = 0; i < parts->order.len; i++) {
        node_list_free(&parts->later[i]);
    }
    free(parts->later);
    node_list_free(&parts->order);
}

size_t *largest_parts_first(const Parts *parts) {
    size_t count = parts->order.len;
    size_t *starts = xcalloc(parts->highest_most + 2, sizeof *starts);
    for (size_t i = 0; i < count; i++) {
        starts[parts->highest_most - most_in_part(parts, i) + 1]++;
    }
    for (size_t i = 1; i <= parts->highest_most; i++) {
        starts[i] += starts[i - 1];
    }
    size_t *sorted = xcalloc(count, sizeof *sorted);
    for (size_t i = 0; i < count; i++) {
        sorted[starts[parts->highest_most - most_in_part(parts, i)]++] = i;
    }
    free(starts);
    return sorted;
}

static bool links_to_all(const Parts *parts, size_t part, const NodeList *others) {
    NodeId id = parts->order.items[part];
    for (size_t i = 0; i < others->len; i++) {
        if (!graph_are_linked(parts->graph, id, parts->order.items[others->items[i]])) {
            return false;
        }
    }
    return true;
}

void replace_if_larger(NodeList *best, NodeList *found) {
    if (found->len > best->len) {
        NodeList old = *best;
        *best = *found;
        *found = old;
    }
    node_list_free(found);
}

NodeList grow_simply(const Parts *parts, Deadline *deadline) {
    NodeList best = {0};
    size_t *sorted = largest_parts_first(parts);
    for (size_t i = 0; i < parts->order.len; i++) {
        size_t part = sorted[i];
        /* There must be something to return, even if time is already up. */
        bool must_stop = best.len != 0 && deadline_has_passed(deadline);
        if (most_in_part(parts, part) <= best.len || must_stop) {
            break;
        }
        const NodeList *later = &parts->later[part];
        NodeList clique = {0};
        for (size_t j = 0; j < later->len; j++) {
            if (links_to_all(parts, later->items[j], &clique)) {
                node_list_push(&clique, later->items[j]);
            }
        }
        /* Everything in the part links to this. */
        node_list_push(&clique, part);
        replace_if_larger(&best, &clique);
    }
    free(sorted);
    return best;
}

size_t first_needed(const Parts *parts, size_t size) {
    size_t first = 0;
    while (first < parts->order.len && most_in_part(parts, first) <= size) {
        first++;
    }
    return first;
}

bool matrix_to_sample(const Parts *parts, size_t size, Matrix *matrix) {
    size_t count = parts->order.len;
    size_t first = first_needed(parts, size);
    if (first == count) {
        return false;
    }
    if (count - first > MAX_SAMPLED) {
        first = count - MAX_SAMPLED;
    }
    NodeList to_sample = node_list_with_capacity(count - first);
    for (size_t i = first; i < count; i++) {
        node_list_push(&to_sample, i);
    }
    uint32_t *numbers = xcalloc(count, sizeof *numbers);
    *matrix = matrix_new(parts->later, to_sample, numbers);
    free(numbers);
    return true;
}

static int compare_ids(const void *a, const void *b) {
    NodeId left = *(const NodeId *)a;
    NodeId right = *(const NodeId *)b;
    return (left > right) - (left < right);
}

LargestClique largest_clique(const Parts *parts, NodeList clique, bool is_proven) {
    for (size_t i = 0; i < clique.len; i++) {
        clique.items[i] = parts->order.items[clique.items[i]];
    }
    if (clique.len != 0) {
        qsort(clique.items, clique.len, sizeof(NodeId), compare_ids);
    }
    return (LargestClique){clique, is_proven};
}
