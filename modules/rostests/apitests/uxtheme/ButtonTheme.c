/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which button parts of the visual style let the parent background show through
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

static void TestTransparentStates(HTHEME Theme, int Part, int FirstState, int LastState)
{
    int State;

    for (State = FirstState; State <= LastState; State++)
    {
        ok(IsThemeBackgroundPartiallyTransparent(Theme, Part, State),
           "Part %d state %d is opaque\n", Part, State);
    }
}

START_TEST(ButtonTheme)
{
    HTHEME Theme;

    if (!IsThemeActive())
    {
        skip("No active visual style\n");
        return;
    }

    Theme = OpenThemeData(NULL, L"BUTTON");
    ok(Theme != NULL, "OpenThemeData failed with %lu\n", GetLastError());
    if (!Theme)
        return;

    TestTransparentStates(Theme, BP_PUSHBUTTON, PBS_NORMAL, PBS_DEFAULTED_ANIMATING);

    CloseThemeData(Theme);
}
