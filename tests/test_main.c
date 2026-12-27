/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - host test runner.
 */
#include "test.h"

int g_test_failures;

int main(void)
{
    test_path();
    test_flac_meta();
    test_wav();
    test_cover();
    test_xmb();
    test_clock();

    if (g_test_failures) {
        fprintf(stderr, "%d check(s) failed\n", g_test_failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
