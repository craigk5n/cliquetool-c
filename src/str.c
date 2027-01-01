#include "str.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <stdlib.h>

#include "memory.h"

Slice slice_of(const char *text) {
    return (Slice){text, strlen(text)};
}

bool slice_equals(Slice a, Slice b) {
    return a.len == b.len && (a.len == 0 || memcmp(a.data, b.data, a.len) == 0);
}

bool slice_contains(Slice text, char wanted) {
    return text.len != 0 && memchr(text.data, wanted, text.len) != NULL;
}

/* Make room for `extra` more bytes and a NUL. */
static void str_reserve(Str *str, size_t extra) {
    size_t needed = str->len + extra + 1;
    if (needed > str->capacity) {
        str->capacity = grown_capacity(str->capacity, needed);
        str->data = xreallocarray(str->data, str->capacity, 1);
    }
}

Str str_from(Slice text) {
    Str str = {xmalloc(text.len + 1), text.len, text.len + 1};
    if (text.len != 0) {
        memcpy(str.data, text.data, text.len);
    }
    str.data[text.len] = '\0';
    return str;
}

Slice str_slice(const Str *str) {
    return (Slice){str->data ? str->data : "", str->len};
}

void str_push(Str *str, char byte) {
    str_append(str, (Slice){&byte, 1});
}

void str_append(Str *str, Slice text) {
    str_reserve(str, text.len);
    if (text.len != 0) {
        memcpy(str->data + str->len, text.data, text.len);
    }
    str->len += text.len;
    str->data[str->len] = '\0';
}

static void append_formatted(Str *str, const char *format, va_list args) {
    va_list measured;
    va_copy(measured, args);
    int length = vsnprintf(NULL, 0, format, measured);
    va_end(measured);
    if (length < 0) {
        return;
    }
    str_reserve(str, (size_t)length);
    vsnprintf(str->data + str->len, (size_t)length + 1, format, args);
    str->len += (size_t)length;
}

void str_append_format(Str *str, const char *format, ...) {
    va_list args;
    va_start(args, format);
    append_formatted(str, format, args);
    va_end(args);
}

Str str_format(const char *format, ...) {
    Str str = {0};
    va_list args;
    va_start(args, format);
    append_formatted(&str, format, args);
    va_end(args);
    return str;
}

void str_free(Str *str) {
    free(str->data);
    *str = (Str){0};
}

void str_list_push(StrList *list, Str item) {
    if (list->len == list->capacity) {
        list->capacity = grown_capacity(list->capacity, list->len + 1);
        list->items = xreallocarray(list->items, list->capacity, sizeof(Str));
    }
    list->items[list->len++] = item;
}

void str_list_free(StrList *list) {
    for (size_t i = 0; i < list->len; i++) {
        str_free(&list->items[i]);
    }
    free(list->items);
    *list = (StrList){0};
}

static bool is_continuation(unsigned char byte) {
    return (byte & 0xC0) == 0x80;
}

/* The length of the valid character at the start of `text`, or 0. */
static size_t character_length(const unsigned char *text, size_t len) {
    unsigned char first = text[0];
    if (first < 0x80) {
        return 1;
    }
    if (first >= 0xC2 && first <= 0xDF) {
        return len >= 2 && is_continuation(text[1]) ? 2 : 0;
    }
    if (first >= 0xE0 && first <= 0xEF) {
        /* Rule out overlong forms and surrogates. */
        unsigned char low = first == 0xE0 ? 0xA0 : 0x80;
        unsigned char high = first == 0xED ? 0x9F : 0xBF;
        return len >= 3 && text[1] >= low && text[1] <= high && is_continuation(text[2]) ? 3 : 0;
    }
    if (first >= 0xF0 && first <= 0xF4) {
        /* Rule out overlong forms and values above U+10FFFF. */
        unsigned char low = first == 0xF0 ? 0x90 : 0x80;
        unsigned char high = first == 0xF4 ? 0x8F : 0xBF;
        return len >= 4 && text[1] >= low && text[1] <= high && is_continuation(text[2]) &&
                       is_continuation(text[3])
                   ? 4
                   : 0;
    }
    return 0;
}

bool utf8_is_valid(Slice text) {
    const unsigned char *bytes = (const unsigned char *)text.data;
    for (size_t i = 0; i < text.len;) {
        size_t length = character_length(bytes + i, text.len - i);
        if (length == 0) {
            return false;
        }
        i += length;
    }
    return true;
}

size_t utf8_length(Slice text) {
    size_t count = 0;
    for (size_t i = 0; i < text.len; i++) {
        count += !is_continuation((unsigned char)text.data[i]);
    }
    return count;
}

Slice utf8_prefix(Slice text, size_t max_chars) {
    size_t count = 0;
    for (size_t i = 0; i < text.len; i++) {
        if (!is_continuation((unsigned char)text.data[i]) && count++ == max_chars) {
            return (Slice){text.data, i};
        }
    }
    return text;
}

Str utf8_from_latin1(Slice bytes) {
    Str str = {0};
    for (size_t i = 0; i < bytes.len; i++) {
        unsigned char byte = (unsigned char)bytes.data[i];
        if (byte < 0x80) {
            str_push(&str, (char)byte);
        } else {
            str_push(&str, (char)(0xC0 | byte >> 6));
            str_push(&str, (char)(0x80 | (byte & 0x3F)));
        }
    }
    return str;
}

size_t utf8_leading_space(Slice text) {
    if (text.len == 0) {
        return 0;
    }
    const unsigned char *b = (const unsigned char *)text.data;
    if (b[0] == ' ' || (b[0] >= '\t' && b[0] <= '\r')) {
        return 1;
    }
    /* U+0085 and U+00A0. */
    if (text.len >= 2 && b[0] == 0xC2) {
        return b[1] == 0x85 || b[1] == 0xA0 ? 2 : 0;
    }
    if (text.len < 3) {
        return 0;
    }
    bool is_space = (b[0] == 0xE1 && b[1] == 0x9A && b[2] == 0x80) || /* U+1680 */
                    (b[0] == 0xE2 && b[1] == 0x80 &&
                     (b[2] <= 0x8A || b[2] == 0xA8 || b[2] == 0xA9 || b[2] == 0xAF)) ||
                    (b[0] == 0xE2 && b[1] == 0x81 && b[2] == 0x9F) || /* U+205F */
                    (b[0] == 0xE3 && b[1] == 0x80 && b[2] == 0x80);   /* U+3000 */
    return is_space ? 3 : 0;
}

Slice utf8_trim(Slice text) {
    size_t length;
    while ((length = utf8_leading_space(text)) != 0) {
        text.data += length;
        text.len -= length;
    }
    while (text.len != 0) {
        size_t start = text.len - 1;
        while (start > 0 && is_continuation((unsigned char)text.data[start])) {
            start--;
        }
        if (utf8_leading_space((Slice){text.data + start, text.len - start}) == 0) {
            break;
        }
        text.len = start;
    }
    return text;
}

StrList utf8_split_whitespace(Slice text) {
    StrList words = {0};
    size_t start = 0;
    size_t i = 0;
    while (i < text.len) {
        size_t space = utf8_leading_space((Slice){text.data + i, text.len - i});
        if (space == 0) {
            i++;
            continue;
        }
        if (i > start) {
            str_list_push(&words, str_from((Slice){text.data + start, i - start}));
        }
        i += space;
        start = i;
    }
    if (i > start) {
        str_list_push(&words, str_from((Slice){text.data + start, i - start}));
    }
    return words;
}
