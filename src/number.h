/* Strict number parsing. The whole text must be a number that fits. */
#ifndef NUMBER_H
#define NUMBER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "str.h"

bool parse_size(Slice text, size_t *value);
bool parse_int64(Slice text, int64_t *value);
/* Decimal only. Also accepts infinity and NaN. */
bool parse_double(Slice text, double *value);

#endif
