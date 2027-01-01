/* Parsing the command line. Options are actions that run in the order given, so
 * the same option can be repeated and a setting affects only what comes after
 * it. */
#ifndef OPTIONS_H
#define OPTIONS_H

#include <stdint.h>

#include "report/report.h"

typedef enum {
    ACTION_VERBOSE,
    ACTION_VERSION,
    ACTION_HELP,
    ACTION_MIN_SIZE,
    ACTION_PASSES,
    ACTION_EXACT,
    ACTION_THREADS,
    ACTION_TIME_LIMIT,
    ACTION_PREFIX,
    ACTION_MERGE_RATIO,
    ACTION_LOAD_CSV,
    ACTION_LOAD_DIMACS,
    ACTION_LOAD_GROUPS,
    ACTION_LOAD_PARAMS,
    ACTION_FIND,
    ACTION_MAX_CLIQUE,
    ACTION_HUNT_CLIQUE,
    ACTION_BUILD,
    ACTION_MERGE,
    ACTION_PRUNE,
    ACTION_SORT,
    ACTION_RENAME,
    ACTION_WRITE_CSV,
    ACTION_FORMAT,
    ACTION_ORDER,
    ACTION_REPORT,
} ActionKind;

typedef struct {
    ActionKind kind;
    /* Which of these is used depends on the kind. */
    union {
        size_t number; /* ACTION_MIN_SIZE and ACTION_THREADS */
        uint32_t passes;
        double ratio;
        double seconds; /* ACTION_TIME_LIMIT and ACTION_HUNT_CLIQUE */
        const char *text; /* ACTION_PREFIX, and the path for those with one */
        Format format;
        Order order;
    } value;
} Action;

typedef struct {
    Action *items;
    size_t len;
    size_t capacity;
} ActionList;

extern const char USAGE[];

/* The arguments should not include the program name, and must outlive the
 * actions. Returns false and describes the problem in `error` if any are
 * invalid. */
bool parse_options(int count, char *const *arguments, ActionList *actions, Str *error);
void action_list_free(ActionList *actions);

#endif
