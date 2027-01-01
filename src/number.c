#include "number.h"

#include <stdlib.h>
#include <strings.h>

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static bool parse_digits(Slice text, uint64_t max, uint64_t *value) {
    if (text.len == 0) {
        return false;
    }
    uint64_t total = 0;
    for (size_t i = 0; i < text.len; i++) {
        if (!is_digit(text.data[i])) {
            return false;
        }
        uint64_t digit = (uint64_t)(text.data[i] - '0');
        if (total > (max - digit) / 10) {
            return false;
        }
        total = total * 10 + digit;
    }
    *value = total;
    return true;
}

static Slice without_first(Slice text) {
    return (Slice){text.data + 1, text.len - 1};
}

bool parse_size(Slice text, size_t *value) {
    if (text.len != 0 && text.data[0] == '+') {
        text = without_first(text);
    }
    uint64_t parsed;
    if (!parse_digits(text, SIZE_MAX, &parsed)) {
        return false;
    }
    *value = (size_t)parsed;
    return true;
}

bool parse_int64(Slice text, int64_t *value) {
    bool is_negative = text.len != 0 && text.data[0] == '-';
    if (is_negative || (text.len != 0 && text.data[0] == '+')) {
        text = without_first(text);
    }
    uint64_t parsed;
    if (!parse_digits(text, (uint64_t)INT64_MAX + is_negative, &parsed)) {
        return false;
    }
    /* Subtracting one first avoids overflow for the lowest value. */
    *value = is_negative && parsed != 0 ? -(int64_t)(parsed - 1) - 1 : (int64_t)parsed;
    return true;
}

static size_t skip_digits(Slice text, size_t start) {
    while (start < text.len && is_digit(text.data[start])) {
        start++;
    }
    return start;
}

/* Rules out what strtod accepts but should not be, such as hexadecimal. */
static bool is_decimal(Slice text) {
    size_t whole_end = skip_digits(text, 0);
    size_t digits = whole_end;
    size_t end = whole_end;
    if (end < text.len && text.data[end] == '.') {
        end = skip_digits(text, whole_end + 1);
        digits += end - whole_end - 1;
    }
    if (digits == 0) {
        return false;
    }
    if (end < text.len && (text.data[end] == 'e' || text.data[end] == 'E')) {
        size_t start = end + 1;
        if (start < text.len && (text.data[start] == '+' || text.data[start] == '-')) {
            start++;
        }
        end = skip_digits(text, start);
        if (end == start) {
            return false;
        }
    }
    return end == text.len;
}

static bool is_named_value(Slice text) {
    static const char *const NAMES[] = {"inf", "infinity", "nan"};
    for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; i++) {
        Slice name = slice_of(NAMES[i]);
        if (text.len == name.len && strncasecmp(text.data, name.data, name.len) == 0) {
            return true;
        }
    }
    return false;
}

bool parse_double(Slice text, double *value) {
    Slice unsigned_text = text;
    if (text.len != 0 && (text.data[0] == '+' || text.data[0] == '-')) {
        unsigned_text = without_first(text);
    }
    if (!is_decimal(unsigned_text) && !is_named_value(unsigned_text)) {
        return false;
    }
    /* Copied because strtod needs a NUL at the end. */
    Str copy = str_from(text);
    *value = strtod(copy.data, NULL);
    str_free(&copy);
    return true;
}
