#include "graph.h"

#include <stdlib.h>
#include <string.h>

#include "memory.h"

void node_list_push(NodeList *list, NodeId id) {
    if (list->len == list->capacity) {
        list->capacity = grown_capacity(list->capacity, list->len + 1);
        list->items = xreallocarray(list->items, list->capacity, sizeof(NodeId));
    }
    list->items[list->len++] = id;
}

NodeList node_list_with_capacity(size_t capacity) {
    if (capacity == 0) {
        return (NodeList){0};
    }
    return (NodeList){xreallocarray(NULL, capacity, sizeof(NodeId)), 0, capacity};
}

NodeList node_list_clone(const NodeList *list) {
    NodeList clone = node_list_with_capacity(list->len);
    if (list->len != 0) {
        memcpy(clone.items, list->items, list->len * sizeof(NodeId));
    }
    clone.len = list->len;
    return clone;
}

void node_list_remove(NodeList *list, size_t position) {
    list->len--;
    memmove(list->items + position, list->items + position + 1,
            (list->len - position) * sizeof(NodeId));
}

void node_list_free(NodeList *list) {
    free(list->items);
    *list = (NodeList){0};
}

NodeId graph_add_node(Graph *graph, Slice name) {
    NodeId existing = graph_id_of(graph, name);
    if (existing != NO_ID) {
        return existing;
    }
    if (graph->len == graph->capacity) {
        graph->capacity = grown_capacity(graph->capacity, graph->len + 1);
        graph->nodes = xreallocarray(graph->nodes, graph->capacity, sizeof(Node));
    }
    NodeId id = graph->len++;
    graph->nodes[id] = (Node){.name = str_from(name)};
    str_map_add(&graph->ids_by_name, name, id);
    return id;
}

bool graph_add_link(Graph *graph, NodeId a, NodeId b) {
    if (a == b || !id_set_add(&graph->nodes[a].link_set, b)) {
        return false;
    }
    id_set_add(&graph->nodes[b].link_set, a);
    node_list_push(&graph->nodes[a].links, b);
    node_list_push(&graph->nodes[b].links, a);
    return true;
}

NodeId graph_id_of(const Graph *graph, Slice name) {
    const size_t *id = str_map_get(&graph->ids_by_name, name);
    return id == NULL ? NO_ID : *id;
}

void graph_free(Graph *graph) {
    for (NodeId id = 0; id < graph->len; id++) {
        str_free(&graph->nodes[id].name);
        node_list_free(&graph->nodes[id].links);
        id_set_free(&graph->nodes[id].link_set);
    }
    free(graph->nodes);
    str_map_free(&graph->ids_by_name);
    *graph = (Graph){0};
}
