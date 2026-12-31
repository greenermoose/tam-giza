#include <stdio.h>
#include <string.h>

#include <tam.h>

#ifndef TAM_GIZA_VERSION
#define TAM_GIZA_VERSION "0.1.0"
#endif

static void print_usage(FILE *out) {
    fprintf(out,
            "tam-giza %s - project management for Tamlinux\n"
            "\n"
            "Usage:\n"
            "  tam-giza --version\n"
            "  tam-giza --help\n"
            "\n"
            "CLI subcommands arrive in 0.1.1; --tui arrives in 0.1.2.\n",
            TAM_GIZA_VERSION);
}

int main(int argc, char **argv) {
    if (tam_install_guard("tam-giza") != 0) {
        return 1;
    }
    if (argc == 2 && (strcmp(argv[1], "--version") == 0 ||
                      strcmp(argv[1], "-V") == 0)) {
        printf("tam-giza %s\n", TAM_GIZA_VERSION);
        return 0;
    }
    if (argc == 1 || (argc == 2 && (strcmp(argv[1], "--help") == 0 ||
                                    strcmp(argv[1], "-h") == 0))) {
        print_usage(stdout);
        return 0;
    }
    fprintf(stderr, "tam-giza: unknown option '%s' (try --help)\n", argv[1]);
    return 2;
}
