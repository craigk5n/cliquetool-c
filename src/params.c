#include "params.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "file.h"
#include "memory.h"
#include "number.h"

/* Absorbs floating point error, so 0.7 of 10 nodes is 7 links and not 8. */
#define ROUNDING_TOLERANCE 1e-9

static size_t most_links(size_t group_size) {
    return group_size == 0 ? 0 : group_size - 1;
}

static size_t links_for_density(double density, size_t group_size) {
    double links = ceil(density * (double)group_size - ROUNDING_TOLERANCE);
    size_t most = most_links(group_size);
    if (!(links > 0.0)) {
        return 0;
    }
    /* Compared before converting, as converting a huge value is undefined. */
    return links >= (double)most ? most : (size_t)links;
}

static bool parse_fields(const StrList *fields, Requirement *requirement, Str *error) {
    if (fields->len != 2) {
        *error = str_format("expected 2 values, found %zu", fields->len);
        return false;
    }
    Slice size_text = str_slice(&fields->items[0]);
    size_t size;
    if (!parse_size(size_text, &size) || size == 0) {
        *error = str_format("invalid group size '%.*s'", SLICE_ARGS(size_text));
        return false;
    }
    Slice value_text = str_slice(&fields->items[1]);
    double value;
    if (!parse_double(value_text, &value) || !isfinite(value) || value < 0.0) {
        *error = str_format("invalid density or link count '%.*s'", SLICE_ARGS(value_text));
        return false;
    }
    double density = value > 1.0 ? value / (double)size : value;
    *requirement = (Requirement){size, density, links_for_density(density, size)};
    return true;
}

bool params_parse_line(Slice line, Requirement *requirement, Str *error) {
    StrList fields = utf8_split_whitespace(line);
    bool ok = parse_fields(&fields, requirement, error);
    str_list_free(&fields);
    return ok;
}

/* Add a requirement in order, replacing any for the same size. */
static void insert(GroupParams *params, Requirement requirement) {
    size_t position = 0;
    while (position < params->len &&
           params->requirements[position].group_size < requirement.group_size) {
        position++;
    }
    if (position < params->len &&
        params->requirements[position].group_size == requirement.group_size) {
        params->requirements[position] = requirement;
        return;
    }
    if (params->len == params->capacity) {
        params->capacity = grown_capacity(params->capacity, params->len + 1);
        params->requirements =
            xreallocarray(params->requirements, params->capacity, sizeof(Requirement));
    }
    memmove(params->requirements + position + 1, params->requirements + position,
            (params->len - position) * sizeof(Requirement));
    params->requirements[position] = requirement;
    params->len++;
}

static bool parse_text(const char *path, Slice text, GroupParams *params, Str *error) {
    size_t line_number = 0;
    while (text.len != 0) {
        const char *newline = memchr(text.data, '\n', text.len);
        size_t length = newline == NULL ? text.len : (size_t)(newline - text.data);
        Slice line = utf8_trim((Slice){text.data, length});
        size_t used = newline == NULL ? length : length + 1;
        text = (Slice){text.data + used, text.len - used};
        line_number++;
        if (line.len == 0 || line.data[0] == '#') {
            continue;
        }
        Requirement requirement;
        Str message;
        if (!params_parse_line(line, &requirement, &message)) {
            *error = str_format("%s: line %zu: %s", path, line_number, message.data);
            str_free(&message);
            return false;
        }
        insert(params, requirement);
    }
    if (params->len == 0) {
        *error = str_format("%s: no group parameters found", path);
        return false;
    }
    return true;
}

bool params_read(const char *path, GroupParams *params, Str *error) {
    *params = (GroupParams){0};
    Str text;
    if (!read_file(path, &text, error)) {
        return false;
    }
    bool ok = utf8_is_valid(str_slice(&text));
    if (ok) {
        ok = parse_text(path, str_slice(&text), params, error);
    } else {
        *error = str_format("%s: stream did not contain valid UTF-8", path);
    }
    str_free(&text);
    if (!ok) {
        params_free(params);
    }
    return ok;
}

void params_free(GroupParams *params) {
    free(params->requirements);
    *params = (GroupParams){0};
}

size_t params_min_links(const GroupParams *params, size_t group_size) {
    size_t low = 0;
    size_t high = params->len;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (params->requirements[middle].group_size < group_size) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    if (low < params->len && params->requirements[low].group_size == group_size) {
        return params->requirements[low].min_links;
    }
    if (low == params->len && params->len != 0) {
        return links_for_density(params->requirements[low - 1].density, group_size);
    }
    return most_links(group_size);
}
