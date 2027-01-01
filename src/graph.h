/* An undirected graph of named nodes.
 *
 * A "node" is a vertex, a "link" is an edge and a "group" is a set of nodes. */
#ifndef GRAPH_H
#define GRAPH_H

#include <stdbool.h>
#include <stddef.h>

#include "str.h"
#include "table.h"

/* Index of a node within its Graph. */
typedef size_t NodeId;

typedef struct {
    NodeId *items;
    size_t len;
    size_t capacity;
} NodeList;

void node_list_push(NodeList *list, NodeId id);
NodeList node_list_with_capacity(size_t capacity);
NodeList node_list_clone(const NodeList *list);
/* Remove the item at `position`, keeping the rest in order. */
void node_list_remove(NodeList *list, size_t position);
void node_list_free(NodeList *list);

typedef struct {
    Str name;
    /* Linked nodes in the order the links were added. */
    NodeList links;
    /* Same contents as `links`, for constant-time lookups. */
    IdSet link_set;
} Node;

typedef struct {
    Node *nodes;
    size_t len;
    size_t capacity;
    StrMap ids_by_name;
} Graph;

/* Return the id of the node with this name, creating it if needed. */
NodeId graph_add_node(Graph *graph, Slice name);
/* Link two nodes. Returns false if they were already linked, or if both ids
 * are the same node (self-links carry no meaning in a clique). */
bool graph_add_link(Graph *graph, NodeId a, NodeId b);
/* Returns NO_ID if there is no such node. */
NodeId graph_id_of(const Graph *graph, Slice name);
void graph_free(Graph *graph);

static inline Slice graph_name(const Graph *graph, NodeId id) {
    return str_slice(&graph->nodes[id].name);
}

static inline const NodeList *graph_links(const Graph *graph, NodeId id) {
    return &graph->nodes[id].links;
}

static inline bool graph_are_linked(const Graph *graph, NodeId a, NodeId b) {
    return id_set_contains(&graph->nodes[a].link_set, b);
}

/* How many of `members` this node links to. */
static inline size_t graph_links_into(const Graph *graph, NodeId id, const NodeList *members) {
    size_t count = 0;
    for (size_t i = 0; i < members->len; i++) {
        count += graph_are_linked(graph, id, members->items[i]);
    }
    return count;
}

#endif
