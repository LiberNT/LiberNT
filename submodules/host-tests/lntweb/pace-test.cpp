/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page that is slow to draw leaves time to show it
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "renderpace.h"

#include <cstdio>

static int Failures;

#define CHECK(Condition) \
    do \
    { \
        if (!(Condition)) \
        { \
            printf("line %d: %s\n", __LINE__, #Condition); \
            Failures++; \
        } \
    } while (0)

int
main()
{
    lntweb::RenderPace Pace;

    CHECK(Pace.Due() == 0);
    Pace.Finish(1000, 1000);
    CHECK(Pace.Due() == 1100);
    Pace.Finish(1000, 1040);
    CHECK(Pace.Due() == 1140);
    Pace.Finish(5000, 7500);
    CHECK(Pace.Due() == 10000);
    Pace.Finish(10000, 10010);
    CHECK(Pace.Due() == 10110);

    printf("lntweb.pace: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
