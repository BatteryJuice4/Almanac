/* test_data.h — gives a unit test an empty storage root (argv[1]) for the posix fs HAL. */
#ifndef PDA_TEST_DATA_H
#define PDA_TEST_DATA_H

#include <stdio.h>
#include <stdlib.h>

#include "fs_posix.h"
#include "hal.h"

static void test_data_setup(int argc, char **argv)
{
    const char *root = argc > 1 ? argv[1] : "unit-data";
    char cmd[1200];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s' && mkdir -p '%s/sd'", root, root);
    if (system(cmd) != 0) {
        fprintf(stderr, "cannot prepare %s\n", root);
        exit(2);
    }
    fs_posix_set_root(root);
    hal_fs_init();
}

#endif
