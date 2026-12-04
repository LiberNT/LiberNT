/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SpacemiT P1 RTC_CTRL low-power clock selection host regression test
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#include <stdio.h>
#include <stdlib.h>
#include "p1rtc.h"

static unsigned Checks, Failures;

#define CHECK_CONTROL(Before, After)                                                        \
    do                                                                                      \
    {                                                                                       \
        UCHAR Got_ = P1RtcLpoControl(Before);                                               \
        ++Checks;                                                                           \
        if (Got_ != (After))                                                                \
        {                                                                                   \
            ++Failures;                                                                     \
            printf("%s:%d: RTC_CTRL 0x%02x -> 0x%02x, want 0x%02x\n", __FILE__, __LINE__,    \
                   (unsigned)(Before), (unsigned)Got_, (unsigned)(After));                  \
        }                                                                                   \
    } while (0)

int
main(void)
{
    CHECK_CONTROL(0x03, 0x0B);
    CHECK_CONTROL(0x00, 0x0B);
    CHECK_CONTROL(0x01, 0x0B);
    CHECK_CONTROL(0x02, 0x0B);
    CHECK_CONTROL(0x07, 0x0F);
    CHECK_CONTROL(0x0F, 0x0F);
    CHECK_CONTROL(0x0B, 0x0B);
    CHECK_CONTROL(0x70, 0x7B);
    CHECK_CONTROL(0x80, 0x8B);
    CHECK_CONTROL(0xFF, 0xFF);

    printf("k1xpmic P1 low-power clock: %u checks, %u failures\n", Checks, Failures);
    return Failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
