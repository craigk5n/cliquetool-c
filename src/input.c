#include "input.h"

#include <stdio.h>
#include <string.h>

#include "file.h"
#include "log.h"

/* Add a line to `lines` without spaces around it, unless it is blank. Lines
 * that are not UTF-8 are read as Latin-1, which older data files often use. */
static void add_line(StrList *lines, Slice line) {
    if (utf8_is_valid(line)) {
        Slice trimmed = utf8_trim(line);
        if (trimmed.len != 0) {
            str_list_push(lines, str_from(trimmed));
        }
        return;
    }
    Str decoded = utf8_from_latin1(line);
    Slice trimmed = utf8_trim(str_slice(&decoded));
    if (trimmed.len != 0) {
        str_list_push(lines, str_from(trimmed));
    }
    str_free(&decoded);
}

/* The lines of a file that are not blank. */
static bool read_lines(const char *path, StrList *lines, Str *error) {
    Str contents;
    if (!read_file(path, &contents, error)) {
        return false;
    }
    Slice rest = str_slice(&contents);
    if (rest.len >= 3 && memcmp(rest.data, "\xef\xbb\xbf", 3) == 0) {
        rest = (Slice){rest.data + 3, rest.len - 3};
    }
    *lines = (StrList){0};
    while (rest.len != 0) {
        const char *newline = memchr(rest.data, '\n', rest.len);
        size_t length = newline == NULL ? rest.len : (size_t)(newline - rest.data);
        add_line(lines, (Slice){rest.data, length});
        size_t used = newline == NULL ? length : length + 1;
        rest = (Slice){rest.data + used, rest.len - used};
    }
    str_free(&contents);
    return true;
}

static void warn_skipped(size_t count, const char *path) {
    if (count > 0) {
        log_warn("Warning: skipped %zu invalid lines in %s", count, path);
    }
}

/* Link the two named nodes, unless a name is empty. */
static bool add_named_link(Graph *graph, const Str *a, const Str *b) {
    if (a->len == 0 || b->len == 0) {
        return false;
    }
    NodeId id_a = graph_add_node(graph, str_slice(a));
    NodeId id_b = graph_add_node(graph, str_slice(b));
    graph_add_link(graph, id_a, id_b);
    return true;
}

/* Each of these returns false if the line is invalid. */

static bool add_csv_link(Graph *graph, Slice line) {
    StrList names = split_csv_line(line);
    bool ok = names.len == 2 && add_named_link(graph, &names.items[0], &names.items[1]);
    str_list_free(&names);
    return ok;
}

static bool add_dimacs_link(Graph *graph, Slice line) {
    StrList fields = utf8_split_whitespace(line);
    bool ok = true;
    if (fields.len != 0 && slice_equals(str_slice(&fields.items[0]), slice_of("e"))) {
        ok = fields.len == 3 && add_named_link(graph, &fields.items[1], &fields.items[2]);
    }
    str_list_free(&fields);
    return ok;
}

static bool read_graph(const char *path, bool (*add_line_to)(Graph *, Slice), Graph *graph,
                       Str *error) {
    StrList lines;
    if (!read_lines(path, &lines, error)) {
        return false;
    }
    *graph = (Graph){0};
    size_t skipped = 0;
    for (size_t i = 0; i < lines.len; i++) {
        skipped += !add_line_to(graph, str_slice(&lines.items[i]));
    }
    str_list_free(&lines);
    warn_skipped(skipped, path);
    return true;
}

bool read_csv_graph(const char *path, Graph *graph, Str *error) {
    return read_graph(path, add_csv_link, graph, error);
}

bool read_dimacs_graph(const char *path, Graph *graph, Str *error) {
    return read_graph(path, add_dimacs_link, graph, error);
}

/* Groups being read from a file. */
typedef struct {
    const Graph *graph;
    GroupList groups;
    /* Where each group is in `groups`. */
    StrMap positions;
    /* The members of every group, as a single number for each pair. */
    IdSet seen;
} GroupReader;

static void warn_unknown_member(Slice group_name, Slice member) {
    Str text = str_from(slice_of("Warning: group "));
    str_append(&text, group_name);
    str_append(&text, slice_of(" member '"));
    str_append(&text, member);
    str_append(&text, slice_of("' is not in the graph"));
    log_text(LOG_WARN, str_slice(&text));
    str_free(&text);
}

static void add_member(GroupReader *reader, Slice group_name, Slice member) {
    NodeId id = graph_id_of(reader->graph, member);
    if (id == NO_ID) {
        warn_unknown_member(group_name, member);
        return;
    }
    size_t position = reader->groups.len;
    if (str_map_add(&reader->positions, group_name, position)) {
        group_list_push(&reader->groups, (Group){.name = str_from(group_name)});
    } else {
        position = *str_map_get(&reader->positions, group_name);
    }
    if (id_set_add(&reader->seen, position * reader->graph->len + id)) {
        node_list_push(&reader->groups.items[position].members, id);
    }
}

static bool is_header(const StrList *fields) {
    return fields->len == 2 && slice_equals(str_slice(&fields->items[0]), slice_of("group")) &&
           slice_equals(str_slice(&fields->items[1]), slice_of("member"));
}

bool read_groups(const char *path, const Graph *graph, GroupList *groups, Str *error) {
    StrList lines;
    if (!read_lines(path, &lines, error)) {
        return false;
    }
    GroupReader reader = {.graph = graph};
    size_t skipped = 0;
    for (size_t i = 0; i < lines.len; i++) {
        StrList fields = split_csv_line(str_slice(&lines.items[i]));
        if (fields.len != 2) {
            skipped++;
        } else if (i != 0 || !is_header(&fields)) {
            add_member(&reader, str_slice(&fields.items[0]), str_slice(&fields.items[1]));
        }
        str_list_free(&fields);
    }
    str_list_free(&lines);
    str_map_free(&reader.positions);
    id_set_free(&reader.seen);
    warn_skipped(skipped, path);
    *groups = reader.groups;
    return true;
}

static bool needs_quotes(Slice text) {
    for (size_t i = 0; i < text.len; i++) {
        char c = text.data[i];
        if (c == ',' || c == '"' || c == '\r' || c == '\n') {
            return true;
        }
    }
    return false;
}

static void write_field(FILE *file, Slice text) {
    if (!needs_quotes(text)) {
        fwrite(text.data, 1, text.len, file);
        return;
    }
    putc('"', file);
    for (size_t i = 0; i < text.len; i++) {
        if (text.data[i] == '"') {
            putc('"', file);
        }
        putc(text.data[i], file);
    }
    putc('"', file);
}

bool write_groups(const char *path, const Graph *graph, const GroupList *groups, size_t min_size,
                  WriteSummary *summary, Str *error) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        *error = file_error(path);
        return false;
    }
    fputs("group,member\n\n", file);
    *summary = (WriteSummary){0};
    for (size_t i = 0; i < groups->len; i++) {
        const Group *group = &groups->items[i];
        size_t size = group->members.len;
        if (size < min_size) {
            continue;
        }
        for (size_t j = 0; j < size; j++) {
            write_field(file, str_slice(&group->name));
            putc(',', file);
            write_field(file, graph_name(graph, group->members.items[j]));
            putc('\n', file);
        }
        summary->groups++;
        summary->largest = size > summary->largest ? size : summary->largest;
    }
    bool ok = fflush(file) == 0 && !ferror(file);
    if (!ok) {
        *error = file_error(path);
    }
    if (fclose(file) != 0 && ok) {
        *error = file_error(path);
        ok = false;
    }
    return ok;
}
