#include "log.h"

#include <stdarg.h>
#include <stdio.h>

/* Only changed while no other threads are running. */
static LogLevel most_detailed = LOG_INFO;

void log_show_more(void) {
    if (most_detailed < LOG_TRACE) {
        most_detailed++;
    }
}

bool log_is_shown(LogLevel level) {
    return level <= most_detailed;
}

void log_print(LogLevel level, const char *format, ...) {
    if (!log_is_shown(level)) {
        return;
    }
    va_list args;
    va_start(args, format);
    flockfile(stderr);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    funlockfile(stderr);
    va_end(args);
}

void log_text(LogLevel level, Slice text) {
    if (!log_is_shown(level)) {
        return;
    }
    flockfile(stderr);
    fwrite(text.data, 1, text.len, stderr);
    fputc('\n', stderr);
    funlockfile(stderr);
}
