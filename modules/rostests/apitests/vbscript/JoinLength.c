/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the length limit of the text that Join returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "script_host.h"

static const SCRIPT_CASE Cases[] =
{
    {
        "length above the limit",
        "On Error Resume Next\n"
        "Dim v(4096), d, r\n"
        "d = String(1048576, \"x\")\n"
        "r = Join(v, d)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report Len(r)\n",
        "err 14;0;end;closed;"
    },
    {
        "length above the limit, element",
        "On Error Resume Next\n"
        "Dim v(4097), d, r\n"
        "d = String(1048576, \"x\")\n"
        "v(0) = \"ab\"\n"
        "r = Join(v, d)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report Len(r)\n",
        "err 14;0;end;closed;"
    },
    {
        "length below the limit",
        "On Error Resume Next\n"
        "Dim v(64), d, r\n"
        "d = String(1048576, \"x\")\n"
        "r = Join(v, d)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report Len(r)\n",
        "67108864;end;closed;"
    },
};

START_TEST(JoinLength)
{
    RunCases("JoinLength", Cases, _countof(Cases));
}
