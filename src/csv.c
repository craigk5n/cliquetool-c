/* Splitting lines of a CSV file. */

#include <string.h>

#include "input.h"

/* The part of `text` before the first comma. Moves `text` past the comma, and
 * sets `is_last` if there was none. */
static Slice take_field(Slice *text, bool *is_last) {
    const char *comma = text->len == 0 ? NULL : memchr(text->data, ',', text->len);
    *is_last = comma == NULL;
    if (comma == NULL) {
        return *text;
    }
    Slice field = {text->data, (size_t)(comma - text->data)};
    *text = (Slice){comma + 1, text->len - field.len - 1};
    return field;
}

/* Split a line whose fields are each unquoted or plainly quoted. Returns false
 * if it needs the full CSV rules. */
static bool split_simple_line(Slice line, StrList *fields) {
    bool is_last = false;
    while (!is_last) {
        Slice text = take_field(&line, &is_last);
        if (text.len >= 2 && text.data[0] == '"' && text.data[text.len - 1] == '"') {
            text = (Slice){text.data + 1, text.len - 2};
        }
        if (slice_contains(text, '"')) {
            str_list_free(fields);
            return false;
        }
        str_list_push(fields, str_from(utf8_trim(text)));
    }
    return true;
}

static size_t count_quotes(Slice line) {
    size_t count = 0;
    for (size_t i = 0; i < line.len; i++) {
        count += line.data[i] == '"';
    }
    return count;
}

/* Read a quoted section from just after its first quote, adding its contents to
 * `field`. Returns the position after its last quote. */
static size_t read_quoted(Slice line, size_t i, Str *field) {
    for (; i < line.len; i++) {
        if (line.data[i] != '"') {
            str_push(field, line.data[i]);
        } else if (i + 1 < line.len && line.data[i + 1] == '"') {
            str_push(field, '"');
            i++;
        } else {
            return i + 1;
        }
    }
    return i;
}

static bool ends_record(char c) {
    return c == '\r' || c == '\n';
}

/* Split a line using the full CSV rules. Returns false if its quotes are
 * unbalanced. */
static bool split_quoted_line(Slice line, StrList *fields) {
    if (count_quotes(line) % 2 != 0) {
        return false;
    }
    if (line.len >= 3 && memcmp(line.data, "\xef\xbb\xbf", 3) == 0) {
        line = (Slice){line.data + 3, line.len - 3};
    }
    size_t i = 0;
    while (i < line.len && ends_record(line.data[i])) {
        i++;
    }
    while (true) {
        Str field = {0};
        /* Quotes only have a meaning at the start of a field. */
        if (i < line.len && line.data[i] == '"') {
            i = read_quoted(line, i + 1, &field);
        }
        while (i < line.len && line.data[i] != ',' && !ends_record(line.data[i])) {
            str_push(&field, line.data[i++]);
        }
        str_list_push(fields, str_from(utf8_trim(str_slice(&field))));
        str_free(&field);
        if (i == line.len || line.data[i] != ',') {
            return true;
        }
        i++;
    }
}

static Slice trim_quotes(Slice text) {
    while (text.len != 0 && text.data[0] == '"') {
        text = (Slice){text.data + 1, text.len - 1};
    }
    while (text.len != 0 && text.data[text.len - 1] == '"') {
        text.len--;
    }
    return text;
}

StrList split_csv_line(Slice line) {
    StrList fields = {0};
    if (split_simple_line(line, &fields) || split_quoted_line(line, &fields)) {
        return fields;
    }
    bool is_last = false;
    while (!is_last) {
        Slice text = take_field(&line, &is_last);
        str_list_push(&fields, str_from(trim_quotes(utf8_trim(text))));
    }
    return fields;
}
