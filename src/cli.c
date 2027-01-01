#include "cli.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "file.h"
#include "find.h"
#include "input.h"
#include "log.h"
#include "maximum.h"
#include "options.h"
#include "refine.h"
#include "report/report.h"
#include "version.h"

/* The settings and data that actions work on. */
typedef struct {
    size_t min_size;
    uint32_t passes;
    /* Find every clique, whatever `passes` is. */
    bool exact;
    /* All processors are used if this is 0. */
    size_t threads;
    /* How many seconds -maxclique can take, or NO_TIME_LIMIT. */
    double time_limit;
    const char *prefix;
    double merge_ratio;
    Format format;
    Order order;
    /* A graph that has been loaded always has nodes. */
    Graph graph;
    /* Parameters that have been loaded are never empty. */
    GroupParams params;
    GroupList groups;
    /* Groups have changed since they were last written. */
    bool unsaved;
} Session;

static bool need_graph(const Session *session, const char *option, Str *error) {
    if (session->graph.len == 0) {
        *error = str_format("load a graph with -infile or -dimacsinfile before using %s", option);
        return false;
    }
    return true;
}

static bool need_params(const Session *session, const char *option, Str *error) {
    if (session->params.len == 0) {
        *error = str_format("load a group parameter file with -param before using %s", option);
        return false;
    }
    return true;
}

static bool need_groups(const Session *session, const char *option, Str *error) {
    if (session->groups.len == 0) {
        *error = str_format("there are no groups for %s; use -find or -loadgroupcsv first, "
                            "or a smaller -minsize",
                            option);
        return false;
    }
    return true;
}

static void trace_node(const Graph *graph, NodeId id) {
    const NodeList *links = graph_links(graph, id);
    Str text = {0};
    for (size_t i = 0; i < links->len; i++) {
        str_append_format(&text, "%s%zu", i == 0 ? "" : ", ", links->items[i]);
    }
    log_print(LOG_TRACE, "Node #%zu: name='%.*s', links=[%.*s]", id,
              SLICE_ARGS(graph_name(graph, id)), SLICE_ARGS(str_slice(&text)));
    str_free(&text);
}

static bool load_graph(Session *session, const Action *action, Str *error) {
    const char *path = action->value.text;
    Graph graph;
    bool ok = action->kind == ACTION_LOAD_DIMACS ? read_dimacs_graph(path, &graph, error)
                                                 : read_csv_graph(path, &graph, error);
    if (!ok) {
        return false;
    }
    if (graph.len == 0) {
        *error = str_format("no linked nodes found in %s", path);
        return false;
    }
    log_info("Loaded %zu nodes from %s.", graph.len, path);
    for (NodeId id = 0; log_is_shown(LOG_TRACE) && id < graph.len; id++) {
        trace_node(&graph, id);
    }
    session->graph = graph;
    return true;
}

static bool load_groups(Session *session, const char *path, Str *error) {
    GroupList groups;
    if (!need_graph(session, "-loadgroupcsv", error) ||
        !read_groups(path, &session->graph, &groups, error)) {
        return false;
    }
    if (session->groups.len != 0) {
        log_warn("Warning: discarding previously found %zu groups", session->groups.len);
    }
    log_info("Loaded %zu groups from %s", groups.len, path);
    group_list_free(&session->groups);
    session->groups = groups;
    session->unsaved = false;
    return true;
}

/* A search to run on its own thread. */
typedef struct SearchRun {
    const Session *session;
    void (*search)(Pool *pool, struct SearchRun *run);
    size_t threads;
    /* How many seconds to hunt for. */
    double seconds;
    /* One of these has the result. */
    GroupList found;
    LargestClique largest;
    /* From errno, or 0 if it worked. */
    int problem;
} SearchRun;

static void search_for_cliques(Pool *pool, SearchRun *run) {
    const Session *session = run->session;
    run->found = session->exact
                     ? find_all_cliques(pool, &session->graph, session->min_size)
                     : find_cliques(pool, &session->graph, session->min_size, session->passes);
}

static void search_for_largest(Pool *pool, SearchRun *run) {
    run->largest = find_largest_clique(pool, &run->session->graph, run->session->time_limit);
}

/* A number that is different each time the program runs. */
static uint64_t new_seed(void) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return (uint64_t)now.tv_sec * 1000000000 + (uint64_t)now.tv_nsec;
}

static void hunt_for_largest(Pool *pool, SearchRun *run) {
    run->largest = hunt_for_clique(pool, &run->session->graph, run->seconds, new_seed());
}

static void *run_search(void *argument) {
    SearchRun *run = argument;
    Pool *pool = pool_start(run->threads);
    if (pool == NULL) {
        run->problem = errno;
        return NULL;
    }
    run->search(pool, run);
    pool_stop(pool);
    return NULL;
}

/* Runs the whole search on a new thread while this one waits, as Rust's rayon
 * does. Otherwise one thread would have an unfair advantage here, as malloc is
 * faster in a program that has never started a second thread. */
static bool start_search(SearchRun *run, Str *error) {
    size_t threads = run->session->threads;
    run->threads = threads != 0 ? threads : processor_count();
    pthread_t thread;
    int problem = pthread_create(&thread, NULL, run_search, run);
    if (problem == 0) {
        pthread_join(thread, NULL);
        problem = run->problem;
    }
    if (problem != 0) {
        *error = str_format("starting %zu threads: %s", run->threads, strerror(problem));
        return false;
    }
    return true;
}

static bool find(Session *session, Str *error) {
    SearchRun run = {.session = session, .search = search_for_cliques};
    if (!need_graph(session, "-find", error) || !start_search(&run, error)) {
        return false;
    }
    group_list_free(&session->groups);
    session->groups = run.found;
    session->unsaved = true;
    return true;
}

/* Returns false and sets errno on failure. */
static bool write_text(FILE *file, Slice text) {
    return fwrite(text.data, 1, text.len, file) == text.len && fflush(file) == 0;
}

static bool print(Slice text, Str *error) {
    if (!write_text(stdout, text)) {
        *error = str_format("writing to stdout: %s (os error %d)", strerror(errno), errno);
        return false;
    }
    return true;
}

/* Print the names of the members of a clique, and make it the only group. */
static bool use_largest(Session *session, NodeList members, Str *error) {
    Str names = {0};
    for (size_t i = 0; i < members.len; i++) {
        str_append(&names, graph_name(&session->graph, members.items[i]));
        str_append(&names, slice_of("\n"));
    }
    if (session->groups.len != 0) {
        log_warn("Warning: discarding previously found %zu groups", session->groups.len);
    }
    group_list_free(&session->groups);
    Group group = {.members = members};
    str_append(&group.name, slice_of("cliquetoolMax"));
    group_list_push(&session->groups, group);
    session->unsaved = false;
    bool ok = print(str_slice(&names), error);
    str_free(&names);
    return ok;
}

static bool find_largest(Session *session, Str *error) {
    SearchRun run = {.session = session, .search = search_for_largest};
    if (!need_graph(session, "-maxclique", error) || !start_search(&run, error)) {
        return false;
    }
    size_t size = run.largest.members.len;
    if (run.largest.is_proven) {
        log_info("The largest clique has %zu nodes.", size);
    } else {
        log_warn("Out of time. The largest clique found has %zu nodes, but there may be a "
                 "larger one.",
                 size);
    }
    return use_largest(session, run.largest.members, error);
}

/* Spend some time looking for as large a clique as possible. */
static bool hunt(Session *session, double seconds, Str *error) {
    SearchRun run = {.session = session, .search = hunt_for_largest, .seconds = seconds};
    if (!need_graph(session, "-huntclique", error) || !start_search(&run, error)) {
        return false;
    }
    size_t size = run.largest.members.len;
    if (run.largest.is_proven) {
        log_info("The largest clique has %zu nodes.", size);
    } else {
        log_info("The largest clique found has %zu nodes, but there may be a larger one.", size);
    }
    return use_largest(session, run.largest.members, error);
}

static bool build(Session *session, Str *error) {
    if (!need_graph(session, "-build", error) || !need_params(session, "-build", error) ||
        !need_groups(session, "-build", error)) {
        return false;
    }
    build_groups(&session->graph, &session->groups, &session->params);
    session->unsaved = true;
    return true;
}

static bool merge(Session *session, Str *error) {
    if (!need_groups(session, "-merge", error)) {
        return false;
    }
    merge_groups(&session->groups, session->merge_ratio);
    session->unsaved = true;
    return true;
}

static bool prune(Session *session, Str *error) {
    if (!need_graph(session, "-prune", error) || !need_params(session, "-prune", error) ||
        !need_groups(session, "-prune", error)) {
        return false;
    }
    prune_groups(&session->graph, &session->groups, &session->params, session->min_size);
    session->unsaved = true;
    return true;
}

static bool sort(Session *session, Str *error) {
    if (!need_groups(session, "-sort", error)) {
        return false;
    }
    sort_by_size(&session->groups);
    return true;
}

static bool rename_all(Session *session, Str *error) {
    if (!need_groups(session, "-rename", error)) {
        return false;
    }
    rename_groups(&session->groups, slice_of(session->prefix));
    session->unsaved = true;
    return true;
}

static bool write_csv(Session *session, const char *path, Str *error) {
    WriteSummary written;
    if (!need_graph(session, "-writecsv", error) || !need_groups(session, "-writecsv", error) ||
        !write_groups(path, &session->graph, &session->groups, session->min_size, &written,
                      error)) {
        return false;
    }
    log_info("Wrote %zu groups (largest is %zu) to %s", written.groups, written.largest, path);
    session->unsaved = false;
    return true;
}

static bool write_text_file(const char *path, Slice text) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool ok = write_text(file, text);
    int code = errno;
    if (fclose(file) != 0 && ok) {
        return false;
    }
    errno = code;
    return ok;
}

static bool report(const Session *session, const char *path, Str *error) {
    if (!need_graph(session, "-verify", error) || !need_groups(session, "-verify", error)) {
        return false;
    }
    Str text = render_report(&session->graph, &session->groups, session->format, session->order);
    bool ok = strcmp(path, "-") == 0 ? write_text(stdout, str_slice(&text))
                                     : write_text_file(path, str_slice(&text));
    if (!ok) {
        Str problem = file_error(path);
        *error = str_format("writing report to %s", problem.data);
        str_free(&problem);
    }
    str_free(&text);
    return ok;
}

static bool apply(Session *session, const Action *action, Str *error) {
    switch (action->kind) {
    case ACTION_VERBOSE:
        log_show_more();
        return true;
    case ACTION_VERSION:
    case ACTION_HELP:
        /* Handled by the caller, since they end the program. */
        return true;
    case ACTION_MIN_SIZE:
        session->min_size = action->value.number;
        return true;
    case ACTION_PASSES:
        session->passes = action->value.passes;
        return true;
    case ACTION_EXACT:
        session->exact = true;
        return true;
    case ACTION_THREADS:
        session->threads = action->value.number;
        return true;
    case ACTION_TIME_LIMIT:
        session->time_limit = action->value.seconds;
        return true;
    case ACTION_PREFIX:
        session->prefix = action->value.text;
        return true;
    case ACTION_MERGE_RATIO:
        session->merge_ratio = action->value.ratio;
        return true;
    case ACTION_FORMAT:
        session->format = action->value.format;
        return true;
    case ACTION_ORDER:
        session->order = action->value.order;
        return true;
    case ACTION_LOAD_CSV:
    case ACTION_LOAD_DIMACS:
        return load_graph(session, action, error);
    case ACTION_LOAD_PARAMS:
        return params_read(action->value.text, &session->params, error);
    case ACTION_LOAD_GROUPS:
        return load_groups(session, action->value.text, error);
    case ACTION_FIND:
        return find(session, error);
    case ACTION_MAX_CLIQUE:
        return find_largest(session, error);
    case ACTION_HUNT_CLIQUE:
        return hunt(session, action->value.seconds, error);
    case ACTION_BUILD:
        return build(session, error);
    case ACTION_MERGE:
        return merge(session, error);
    case ACTION_PRUNE:
        return prune(session, error);
    case ACTION_SORT:
        return sort(session, error);
    case ACTION_RENAME:
        return rename_all(session, error);
    case ACTION_WRITE_CSV:
        return write_csv(session, action->value.text, error);
    case ACTION_REPORT:
        return report(session, action->value.text, error);
    }
    return true;
}

static bool run_actions(Session *session, const ActionList *actions, Str *error) {
    for (size_t i = 0; i < actions->len; i++) {
        const Action *action = &actions->items[i];
        if (action->kind == ACTION_VERSION) {
            return print(slice_of("cliquetool version " VERSION "\n"), error);
        }
        if (action->kind == ACTION_HELP) {
            return print(slice_of(USAGE), error);
        }
        if (!apply(session, action, error)) {
            return false;
        }
    }
    if (session->unsaved) {
        log_warn("Warning: final data was not saved to a file.");
    }
    return true;
}

bool run_cli(int count, char *const *arguments, Str *error) {
    ActionList actions;
    if (!parse_options(count, arguments, &actions, error)) {
        return false;
    }
    if (actions.len == 0) {
        *error = str_format("no options given\n\n%s", USAGE);
        return false;
    }
    Session session = {
        .min_size = 3,
        .passes = 1,
        .prefix = "cliquetool",
        .merge_ratio = DEFAULT_MERGE_RATIO,
        .format = FORMAT_MARKDOWN,
        .order = ORDER_SIZE,
    };
    bool ok = run_actions(&session, &actions, error);
    group_list_free(&session.groups);
    params_free(&session.params);
    graph_free(&session.graph);
    action_list_free(&actions);
    return ok;
}
