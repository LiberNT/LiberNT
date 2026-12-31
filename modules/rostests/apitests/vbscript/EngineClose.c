/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check objects that change other objects while the engine is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "script_host.h"

static const SCRIPT_CASE Cases[] =
{
    {
        "release the next object at the end",
        "Dim a, b, c\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "report Name\n"
        "Set b = Nothing\n"
        "Set a = Nothing\n"
        "Set c = Nothing\n"
        "End Sub\n"
        "End Class\n"
        "Set a = New T\n"
        "a.Name = \"a\"\n"
        "Set b = New T\n"
        "b.Name = \"b\"\n"
        "Set c = New T\n"
        "c.Name = \"c\"\n",
        "end;term;a;term;b;term;c;closed;"
    },
    {
        "release linked objects at the end",
        "Dim a, b\n"
        "Class T\n"
        "Public Name, Other\n"
        "Private Sub Class_Terminate\n"
        "report Name\n"
        "Set Other = Nothing\n"
        "End Sub\n"
        "End Class\n"
        "Set a = New T\n"
        "a.Name = \"a\"\n"
        "Set a.Other = New T\n"
        "a.Other.Name = \"a2\"\n"
        "Set b = New T\n"
        "b.Name = \"b\"\n"
        "Set b.Other = New T\n"
        "b.Other.Name = \"b2\"\n"
        "Set b.Other.Other = a.Other\n",
        "end;a;a2;b;b2;closed;"
    },
    {
        "create an object at the end",
        "Dim a, count\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "count = count + 1\n"
        "If count < 4 Then Set a = New T\n"
        "End Sub\n"
        "End Class\n"
        "Set a = New T\n",
        "end;term;error 800a0046;closed;"
    },
    {
        "replace an object in terminate",
        "Dim g\n"
        "Dim count\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "count = count + 1\n"
        "If count < 3 Then Set g = New T\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set g = New T\n"
        "Set g = Nothing\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(g)\n"
        "report count\n",
        "term;T;1;end;term;error 800a0046;closed;"
    },
};

START_TEST(EngineClose)
{
    RunCases("EngineClose", Cases, _countof(Cases));
}
