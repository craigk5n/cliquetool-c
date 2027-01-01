/* Messages to stderr, leaving stdout for reports. */
#ifndef LOG_H
#define LOG_H

#include <stdbool.h>

#include "str.h"

typedef enum { LOG_WARN, LOG_INFO, LOG_DEBUG, LOG_TRACE } LogLevel;

/* Show one more level of detail, if there is one. */
void log_show_more(void);
bool log_is_shown(LogLevel level);
void log_print(LogLevel level, const char *format, ...) __attribute__((format(printf, 2, 3)));

/* Unlike log_print, this shows all of a text that contains a NUL. */
void log_text(LogLevel level, Slice text);

#define log_warn(...) log_print(LOG_WARN, __VA_ARGS__)
#define log_info(...) log_print(LOG_INFO, __VA_ARGS__)
#define log_debug(...) log_print(LOG_DEBUG, __VA_ARGS__)

#endif
