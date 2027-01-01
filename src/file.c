#include "file.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

Str file_error(const char *path) {
    int code = errno;
    return str_format("%s: %s (os error %d)", path, strerror(code), code);
}

bool read_file(const char *path, Str *contents, Str *error) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        *error = file_error(path);
        return false;
    }
    *contents = (Str){0};
    char block[65536];
    size_t count;
    while ((count = fread(block, 1, sizeof block, file)) != 0) {
        str_append(contents, (Slice){block, count});
    }
    if (ferror(file)) {
        *error = file_error(path);
        str_free(contents);
        fclose(file);
        return false;
    }
    fclose(file);
    return true;
}
