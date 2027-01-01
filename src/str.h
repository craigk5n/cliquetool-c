/* Strings with a known length, so that they can hold any bytes from a file. */
#ifndef STR_H
#define STR_H

#include <stdbool.h>
#include <stddef.h>

/* Borrowed text. Not necessarily followed by a NUL. */
typedef struct {
    const char *data;
    size_t len;
} Slice;

/* Owned text, always followed by a NUL unless it was never allocated. */
typedef struct {
    char *data;
    size_t len;
    size_t capacity;
} Str;

/* A list of strings that owns them. */
typedef struct {
    Str *items;
    size_t len;
    size_t capacity;
} StrList;

/* For printing a slice with "%.*s". */
#define SLICE_ARGS(slice) (int)(slice).len, (slice).data

Slice slice_of(const char *text);
bool slice_equals(Slice a, Slice b);
bool slice_contains(Slice text, char wanted);

Str str_from(Slice text);
Str str_format(const char *format, ...) __attribute__((format(printf, 1, 2)));
Slice str_slice(const Str *str);
void str_push(Str *str, char byte);
void str_append(Str *str, Slice text);
void str_append_format(Str *str, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
void str_free(Str *str);

/* Takes ownership of `item`. */
void str_list_push(StrList *list, Str item);
void str_list_free(StrList *list);

/* UTF-8. */
bool utf8_is_valid(Slice text);
size_t utf8_length(Slice text);
/* The first `max_chars` characters. */
Slice utf8_prefix(Slice text, size_t max_chars);
Str utf8_from_latin1(Slice bytes);
/* The number of bytes in the whitespace character at the start, or 0. */
size_t utf8_leading_space(Slice text);
/* Without Unicode whitespace at either end. */
Slice utf8_trim(Slice text);
/* Split on runs of Unicode whitespace. */
StrList utf8_split_whitespace(Slice text);

#endif
