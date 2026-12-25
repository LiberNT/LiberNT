/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a rejected theme leaves the margins untouched
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

START_TEST(GetThemeMargins)
{
    struct
    {
        DWORD Prefix;
        MARGINS Margins;
        DWORD Suffix;
    } Output, Original;
    HRESULT Hr;

    memset(&Output, 0x5a, sizeof(Output));
    memcpy(&Original, &Output, sizeof(Output));
    Hr = GetThemeMargins(NULL, NULL, BP_PUSHBUTTON, PBS_NORMAL, TMT_CONTENTMARGINS, NULL, &Output.Margins);
    ok(Hr == E_HANDLE, "GetThemeMargins returned %#lx\n", Hr);
    ok(!memcmp(&Output, &Original, sizeof(Output)), "GetThemeMargins changed the output for a NULL theme\n");
}
