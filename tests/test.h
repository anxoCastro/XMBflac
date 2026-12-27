/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - minimal unit test helpers for the host tests.
 */
#ifndef XMBFLAC_TEST_H
#define XMBFLAC_TEST_H

#include <stdio.h>
#include <string.h>

extern int g_test_failures;

#define CHECK(cond)                                                         \
    do {                                                                    \
        if (!(cond)) {                                                      \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            g_test_failures++;                                              \
        }                                                                   \
    } while (0)

#define CHECK_EQ(a, b)                                                      \
    do {                                                                    \
        long long a_ = (long long)(a), b_ = (long long)(b);                 \
        if (a_ != b_) {                                                     \
            fprintf(stderr, "%s:%d: CHECK_EQ failed: %s == %s (%lld != %lld)\n", \
                    __FILE__, __LINE__, #a, #b, a_, b_);                    \
            g_test_failures++;                                              \
        }                                                                   \
    } while (0)

#define CHECK_STR(a, b)                                                     \
    do {                                                                    \
        const char *a_ = (a), *b_ = (b);                                    \
        if (strcmp(a_, b_) != 0) {                                          \
            fprintf(stderr, "%s:%d: CHECK_STR failed: \"%s\" != \"%s\"\n",  \
                    __FILE__, __LINE__, a_, b_);                            \
            g_test_failures++;                                              \
        }                                                                   \
    } while (0)

void test_path(void);
void test_flac_meta(void);
void test_wav(void);
void test_cover(void);
void test_xmb(void);
void test_clock(void);

#endif /* XMBFLAC_TEST_H */
