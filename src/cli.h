#ifndef GIZA_CLI_H
#define GIZA_CLI_H

/* Non-interactive CLI for tam-giza (plans/P05-query-engine-and-cli.md). */

#ifdef __cplusplus
extern "C" {
#endif

/* Stable exit codes:
 *   0  success (advisory WIP warnings alone do not fail)
 *   1  operational / check failure
 *   2  usage or invalid argument
 *   3  external-edit conflict
 *   4  read-only newer format version
 */
int giza_cli_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_CLI_H */
