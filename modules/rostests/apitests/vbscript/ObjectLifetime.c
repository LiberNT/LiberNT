/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check variables that a script changes while their old value is released
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "script_host.h"

static const SCRIPT_CASE Cases[] =
{
    {
        "clear in terminate",
        "Dim g\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Set g = Nothing\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set g = New T\n"
        "Set g = Nothing\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(g)\n",
        "term;Nothing;end;closed;"
    },
    {
        "assign in terminate",
        "Dim g\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "g = 7\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set g = New T\n"
        "g = 5\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report g\n",
        "term;7;end;closed;"
    },
    {
        "read in terminate",
        "Dim g\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "report TypeName(g)\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set g = New T\n"
        "Set g = Nothing\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(g)\n",
        "term;Nothing;Nothing;end;closed;"
    },
    {
        "clear a property in terminate",
        "Dim p\n"
        "Class P1\n"
        "Public Item\n"
        "End Class\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Set p.Item = Nothing\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set p = New P1\n"
        "Set p.Item = New T\n"
        "Set p.Item = Nothing\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(p.Item)\n",
        "term;Nothing;end;closed;"
    },
    {
        "end of a function",
        "Sub f()\n"
        "Dim x\n"
        "Set x = New T\n"
        "End Sub\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "f\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report \"after\"\n",
        "term;after;end;closed;"
    },
};

START_TEST(ObjectLifetime)
{
    RunCases("ObjectLifetime", Cases, _countof(Cases));
}
