#include <tam.h>

#include "cli.h"

#ifndef TAM_GIZA_VERSION
#define TAM_GIZA_VERSION "0.2.0"
#endif

int main(int argc, char **argv) {
    if (tam_install_guard("tam-giza") != 0) {
        return 1;
    }
    return giza_cli_main(argc, argv);
}
