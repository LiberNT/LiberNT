/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which DirectComposition window target a detach record names
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/dcompdetach.h"

START_TEST(dcomp_detach)
{
    /* The record names the target's binding. */
    ok(DwmDCompDetachMatches(7, 0x1000, 0, 7, 0x1000, 0), "the named binding was kept\n");
    /* A newer target on the same window has another binding and must stay attached. */
    ok(!DwmDCompDetachMatches(7, 0x1000, 0, 8, 0x1000, 0), "the window's newer target was detached\n");
    ok(!DwmDCompDetachMatches(7, 0x1000, 0, 8, 0x2000, 0), "another window's target was detached\n");
    /* Without a binding the record names the window and its topmost flag. */
    ok(DwmDCompDetachMatches(0, 0x1000, 1, 8, 0x1000, 1), "the window's target was kept\n");
    ok(!DwmDCompDetachMatches(0, 0x1000, 1, 8, 0x1000, 0), "the window's other layer was detached\n");
    ok(!DwmDCompDetachMatches(0, 0, 0, 8, 0, 0), "an empty record detached a target\n");
}
