/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The caption of a button and the place of the edit window in a text field
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "fieldbox.h"

#include <cstdio>

using namespace lntweb;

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

int
main()
{
    FieldLine Line;

    CHECK(ButtonCaption("submit", nullptr, nullptr) == "Submit");
    CHECK(ButtonCaption("submit", "Go", nullptr) == "Go");
    CHECK(ButtonCaption("submit", "", nullptr) == "");
    CHECK(ButtonCaption("reset", nullptr, nullptr) == "Reset");
    CHECK(ButtonCaption("reset", "", nullptr) == "");
    CHECK(ButtonCaption("button", nullptr, nullptr) == "");
    CHECK(ButtonCaption("image", nullptr, nullptr) == "Submit");
    CHECK(ButtonCaption("image", "", "Find") == "Find");

    Line = CenterLine(100, 44, 20);
    CHECK(Line.Top == 112 && Line.Height == 20);
    Line = CenterLine(100, 45, 20);
    CHECK(Line.Top == 112 && Line.Height == 20);
    Line = CenterLine(100, 20, 20);
    CHECK(Line.Top == 100 && Line.Height == 20);
    Line = CenterLine(100, 12, 20);
    CHECK(Line.Top == 100 && Line.Height == 12);
    Line = CenterLine(-30, 44, 20);
    CHECK(Line.Top == -18 && Line.Height == 20);
    Line = CenterLine(100, 44, 0);
    CHECK(Line.Top == 100 && Line.Height == 44);

    printf("lntweb.field: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
