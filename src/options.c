#include "options.h"

#include <stdlib.h>
#include <string.h>

#include "find.h"
#include "memory.h"
#include "number.h"

const char USAGE[] =
    "Find cliques in a graph, build dense groups from them, and report on the results.\n"
    "\n"
    "Usage: cliquetool OPTIONS...\n"
    "\n"
    "Options are carried out in the order given.\n"
    "\n"
    "Input:\n"
    "  -i, -infile FILE       Load a graph from a CSV file of linked node pairs\n"
    "  -dimacsinfile FILE     Load a graph from a DIMACS ASCII file\n"
    "  -loadgroupcsv FILE     Load groups written by -writecsv\n"
    "  -p, -param FILE        Load group parameters, needed by -build and -prune\n"
    "\n"
    "Settings:\n"
    "  -minsize N             Smallest group to find, prune or write (default 3)\n"
    "  -passes N              Search passes for -find; 0 repeats until done (default 1)\n"
    "  -exact                 Make -find find every clique not inside a larger one,\n"
    "                         ignoring -passes; fast for sparse graphs, but may\n"
    "                         never finish for dense ones\n"
    "  -t, -threads N         Threads for finding cliques (default is all processors);\n"
    "                         does not affect what is found\n"
    "  -timelimit SECONDS     Longest time for -maxclique to take; it then uses the\n"
    "                         largest found so far (default is no limit)\n"
    "  -mergeparam RATIO      Overlap needed by -merge, up to 1.0 (default 0.6)\n"
    "  -prefix NAME           Group name prefix for -rename (default cliquetool)\n"
    "\n"
    "Actions:\n"
    "  -f, -find              Find cliques\n"
    "  -maxclique             Find just one of the largest cliques, and print it\n"
    "  -huntclique SECONDS    Keep looking for as large a clique as possible for this\n"
    "                         long, and print the largest found; each run is different.\n"
    "                         With -v first, this shows each one as it is found\n"
    "  -b, -build             Expand groups with nodes that meet the parameters\n"
    "  -merge                 Merge overlapping groups\n"
    "  -prune                 Remove members that do not meet the parameters\n"
    "  -sort                  Sort groups, largest first\n"
    "  -rename                Rename groups by position\n"
    "\n"
    "Output:\n"
    "  -writecsv FILE         Write groups to a CSV file\n"
    "  -markdown, -html       Set the report format (default markdown)\n"
    "  -reportbysize          Report the largest groups first (default)\n"
    "  -reportbyconcern       Report groups that may have the wrong members first\n"
    "  -verify, -report FILE  Write a report; use - for stdout\n"
    "\n"
    "Other:\n"
    "  -v, -verbose           Show more detail; repeat for even more\n"
    "  -version               Show the version\n"
    "  -h, -help              Show this help\n";

/* Far more than is useful. Starting too many can fail or use too much memory. */
enum { MAX_THREADS = 1024 };

/* About 30 years. */
enum { MAX_SECONDS = 1000000000 };

typedef enum {
    VALUE_NONE,
    VALUE_SIZE,
    VALUE_PASSES,
    VALUE_THREADS,
    VALUE_RATIO,
    VALUE_SECONDS,
    VALUE_TEXT,
    VALUE_PATH,
} ValueKind;

typedef struct {
    const char *name;
    /* Some options have always accepted any suffix, such as -params. */
    bool is_prefix;
    ValueKind value;
    Action action;
} Option;

/* The first match is used, so exact names come before prefixes. */
static const Option OPTIONS[] = {
    {"-v", false, VALUE_NONE, {.kind = ACTION_VERBOSE}},
    {"-verbose", false, VALUE_NONE, {.kind = ACTION_VERBOSE}},
    {"-version", false, VALUE_NONE, {.kind = ACTION_VERSION}},
    {"-h", false, VALUE_NONE, {.kind = ACTION_HELP}},
    {"-help", false, VALUE_NONE, {.kind = ACTION_HELP}},
    {"--help", false, VALUE_NONE, {.kind = ACTION_HELP}},
    {"-minsize", false, VALUE_SIZE, {.kind = ACTION_MIN_SIZE}},
    {"-passes", false, VALUE_PASSES, {.kind = ACTION_PASSES}},
    {"-exact", false, VALUE_NONE, {.kind = ACTION_EXACT}},
    {"-t", false, VALUE_THREADS, {.kind = ACTION_THREADS}},
    {"-threads", false, VALUE_THREADS, {.kind = ACTION_THREADS}},
    {"-timelimit", false, VALUE_SECONDS, {.kind = ACTION_TIME_LIMIT}},
    {"-prefix", false, VALUE_TEXT, {.kind = ACTION_PREFIX}},
    {"-i", false, VALUE_PATH, {.kind = ACTION_LOAD_CSV}},
    {"-infile", false, VALUE_PATH, {.kind = ACTION_LOAD_CSV}},
    {"-loadgroupcsv", false, VALUE_PATH, {.kind = ACTION_LOAD_GROUPS}},
    {"-f", false, VALUE_NONE, {.kind = ACTION_FIND}},
    {"-find", false, VALUE_NONE, {.kind = ACTION_FIND}},
    {"-maxclique", false, VALUE_NONE, {.kind = ACTION_MAX_CLIQUE}},
    {"-huntclique", false, VALUE_SECONDS, {.kind = ACTION_HUNT_CLIQUE}},
    {"-b", false, VALUE_NONE, {.kind = ACTION_BUILD}},
    {"-p", false, VALUE_PATH, {.kind = ACTION_LOAD_PARAMS}},
    {"-merge", false, VALUE_NONE, {.kind = ACTION_MERGE}},
    {"-prune", false, VALUE_NONE, {.kind = ACTION_PRUNE}},
    {"-sort", false, VALUE_NONE, {.kind = ACTION_SORT}},
    {"-rename", false, VALUE_NONE, {.kind = ACTION_RENAME}},
    {"-writecsv", false, VALUE_PATH, {.kind = ACTION_WRITE_CSV}},
    {"-html", false, VALUE_NONE, {.kind = ACTION_FORMAT, .value.format = FORMAT_HTML}},
    {"-markdown", false, VALUE_NONE, {.kind = ACTION_FORMAT, .value.format = FORMAT_MARKDOWN}},
    {"-reportbysize", false, VALUE_NONE, {.kind = ACTION_ORDER, .value.order = ORDER_SIZE}},
    {"-reportbyconcern", false, VALUE_NONE, {.kind = ACTION_ORDER, .value.order = ORDER_CONCERN}},
    {"-verify", false, VALUE_PATH, {.kind = ACTION_REPORT}},
    {"-report", false, VALUE_PATH, {.kind = ACTION_REPORT}},
    {"-dimacs", true, VALUE_PATH, {.kind = ACTION_LOAD_DIMACS}},
    {"-param", true, VALUE_PATH, {.kind = ACTION_LOAD_PARAMS}},
    {"-build", true, VALUE_NONE, {.kind = ACTION_BUILD}},
    {"-mergeparam", true, VALUE_RATIO, {.kind = ACTION_MERGE_RATIO}},
};

static const Option *find_option(const char *name) {
    for (size_t i = 0; i < sizeof OPTIONS / sizeof *OPTIONS; i++) {
        const Option *option = &OPTIONS[i];
        bool matches = option->is_prefix
                           ? strncmp(name, option->name, strlen(option->name)) == 0
                           : strcmp(name, option->name) == 0;
        if (matches) {
            return option;
        }
    }
    return NULL;
}

static const char *describe_value(ValueKind kind) {
    switch (kind) {
    case VALUE_PATH:
        return "a filename";
    case VALUE_TEXT:
        return "a string";
    case VALUE_RATIO:
        return "a decimal";
    case VALUE_SECONDS:
        return "a number of seconds";
    default:
        return "an integer";
    }
}

/* Convert the text of a value. Returns false if it is not of the right kind. */
static bool convert_value(ValueKind kind, const char *text, Action *action) {
    Slice slice = slice_of(text);
    int64_t passes;
    switch (kind) {
    case VALUE_SIZE:
        return parse_size(slice, &action->value.number);
    case VALUE_THREADS:
        return parse_size(slice, &action->value.number) && action->value.number != 0;
    case VALUE_PASSES:
        if (!parse_int64(slice, &passes)) {
            return false;
        }
        if (passes <= 0) {
            action->value.passes = PASSES_UNTIL_DONE;
        } else {
            action->value.passes = passes > UINT32_MAX ? UINT32_MAX : (uint32_t)passes;
        }
        return true;
    case VALUE_RATIO:
        return parse_double(slice, &action->value.ratio);
    case VALUE_SECONDS:
        return parse_double(slice, &action->value.seconds);
    case VALUE_TEXT:
        action->value.text = text;
        return utf8_is_valid(slice);
    default:
        action->value.text = text;
        return true;
    }
}

/* Check limits on values that are otherwise valid. */
static bool check_value(const char *name, const Action *action, Str *error) {
    if (action->kind == ACTION_THREADS && action->value.number > MAX_THREADS) {
        *error = str_format("option %s must be at most %d", name, MAX_THREADS);
        return false;
    }
    /* Written so that NaN is rejected. */
    if (action->kind == ACTION_MERGE_RATIO &&
        !(action->value.ratio > 0.0 && action->value.ratio <= 1.0)) {
        *error = str_format("option %s must be above 0 and at most 1", name);
        return false;
    }
    if ((action->kind == ACTION_TIME_LIMIT || action->kind == ACTION_HUNT_CLIQUE) &&
        !(action->value.seconds > 0.0 && action->value.seconds <= MAX_SECONDS)) {
        *error = str_format("option %s must be above 0 and at most %d", name, MAX_SECONDS);
        return false;
    }
    return true;
}

static void action_list_push(ActionList *list, Action action) {
    if (list->len == list->capacity) {
        list->capacity = grown_capacity(list->capacity, list->len + 1);
        list->items = xreallocarray(list->items, list->capacity, sizeof(Action));
    }
    list->items[list->len++] = action;
}

static bool parse_each(int count, char *const *arguments, ActionList *actions, Str *error) {
    for (int i = 0; i < count; i++) {
        const char *name = arguments[i];
        const Option *option = find_option(name);
        if (option == NULL) {
            *error = str_format("unrecognized option: %s", name);
            return false;
        }
        Action action = option->action;
        if (option->value != VALUE_NONE) {
            if (++i == count) {
                *error =
                    str_format("option %s requires %s", name, describe_value(option->value));
                return false;
            }
            if (!convert_value(option->value, arguments[i], &action)) {
                *error = str_format("invalid value for %s: %s", name, arguments[i]);
                return false;
            }
            if (!check_value(name, &action, error)) {
                return false;
            }
        }
        action_list_push(actions, action);
    }
    return true;
}

static bool check_repeats(const ActionList *actions, Str *error) {
    size_t graphs = 0;
    size_t params = 0;
    for (size_t i = 0; i < actions->len; i++) {
        ActionKind kind = actions->items[i].kind;
        graphs += kind == ACTION_LOAD_CSV || kind == ACTION_LOAD_DIMACS;
        params += kind == ACTION_LOAD_PARAMS;
    }
    if (graphs > 1) {
        *error = str_format("only one input file can be specified");
        return false;
    }
    if (params > 1) {
        *error = str_format("only one group parameter file can be specified");
        return false;
    }
    return true;
}

bool parse_options(int count, char *const *arguments, ActionList *actions, Str *error) {
    *actions = (ActionList){0};
    if (parse_each(count, arguments, actions, error) && check_repeats(actions, error)) {
        return true;
    }
    action_list_free(actions);
    return false;
}

void action_list_free(ActionList *actions) {
    free(actions->items);
    *actions = (ActionList){0};
}
