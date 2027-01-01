#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#include "cli.h"

int main(int argc, char **argv) {
    /* Report a closed pipe as an error, rather than being stopped by it. */
    signal(SIGPIPE, SIG_IGN);
    Str error = {0};
    if (argc > 0 && run_cli(argc - 1, argv + 1, &error)) {
        return EXIT_SUCCESS;
    }
    fprintf(stderr, "Error: %s\n", error.data == NULL ? "no options given" : error.data);
    str_free(&error);
    return EXIT_FAILURE;
}
