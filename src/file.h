/* Reading whole files. */
#ifndef FILE_H
#define FILE_H

#include "str.h"

/* Describe the problem in errno, as `path: message`. */
Str file_error(const char *path);
/* Returns false and describes the problem in `error` on failure. */
bool read_file(const char *path, Str *contents, Str *error);

#endif
