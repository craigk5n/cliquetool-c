/* Running the program. */
#ifndef CLI_H
#define CLI_H

#include "str.h"

/* Carry out the actions given by command line arguments, which should not
 * include the program name. All are checked before any are carried out. Returns
 * false and describes the problem in `error` on failure. */
bool run_cli(int count, char *const *arguments, Str *error);

#endif
