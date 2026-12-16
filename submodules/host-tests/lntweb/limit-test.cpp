/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page script is stopped for the work that it does, not for the speed of the machine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "scriptlimit.h"

#include <cstdio>

using lntweb::ScriptLimit;

static int Failures;

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Condition);                                            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void
Run(ScriptLimit &Limit, int Steps)
{
    while (Steps--)
        Limit.Step();
}

int
main()
{
    ScriptLimit Limit, Inner;

    Run(Limit, 1000);
    CHECK(!Limit.Running() && !Limit.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));

    /* the color test of documentmode.js takes 197 steps */
    Limit.Start(100);
    Run(Limit, 197);
    CHECK(!Limit.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));
    Run(Limit, 303);
    CHECK(!Limit.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));
    Run(Limit, 1);
    CHECK(Limit.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));
    CHECK(!Limit.Exceeded(10100, 10000, LNTWEB_SCRIPT_STEPS));
    CHECK(Limit.Exceeded(10101, 10000, LNTWEB_SCRIPT_STEPS));

    Limit.Exclude(1000);
    CHECK(!Limit.Exceeded(11100, 10000, LNTWEB_SCRIPT_STEPS));
    CHECK(Limit.Exceeded(11101, 10000, LNTWEB_SCRIPT_STEPS));

    Limit.Start(0);
    CHECK(!Limit.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));
    Run(Limit, 300);
    Inner.Start(0);
    Run(Inner, 201);
    CHECK(!Inner.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));
    Limit.Join(Inner);
    CHECK(Limit.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));

    Limit.Stop();
    CHECK(!Limit.Exceeded(60000, 10000, LNTWEB_SCRIPT_STEPS));
    return Failures != 0;
}
