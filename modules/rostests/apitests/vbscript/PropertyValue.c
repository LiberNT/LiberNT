/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the value of a property while its old value is released
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "script_host.h"

static const SCRIPT_CASE Cases[] =
{
    {
        "replace the assigned string",
        "Dim p, s\n"
        "Class P1\n"
        "Public Item\n"
        "End Class\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "s = String(200, \"z\")\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "s = \"abcdef\"\n"
        "Set p = New P1\n"
        "Set p.Item = New T\n"
        "p.Item = s\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report p.Item\n"
        "report Len(s)\n",
        "term;abcdef;200;end;closed;"
    },
    {
        "replace the string assigned to a variable",
        "Dim g, s\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "s = String(200, \"z\")\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "s = \"abcdef\"\n"
        "Set g = New T\n"
        "g = s\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report g\n"
        "report Len(s)\n",
        "term;abcdef;200;end;closed;"
    },
    {
        "replace the string assigned to an array property",
        "Dim p, s\n"
        "Class P1\n"
        "Public Item(2)\n"
        "End Class\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "s = String(200, \"z\")\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "s = \"abcdef\"\n"
        "Set p = New P1\n"
        "Set p.Item(1) = New T\n"
        "p.Item(1) = s\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report p.Item(1)\n"
        "report Len(s)\n",
        "term;abcdef;200;end;closed;"
    },
    {
        "release the object of the property",
        "Dim p\n"
        "Class P1\n"
        "Public Item\n"
        "Private Sub Class_Terminate\n"
        "report \"p\"\n"
        "End Sub\n"
        "End Class\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Set p = Nothing\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set p = New P1\n"
        "Set p.Item = New T\n"
        "p.Item = 5\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(p)\n",
        "term;p;Nothing;end;closed;"
    },
    {
        "release the assigned array",
        "Dim p, v\n"
        "Class P1\n"
        "Public Item\n"
        "Public List(2)\n"
        "End Class\n"
        "Class X\n"
        "Private Sub Class_Terminate\n"
        "report \"element\"\n"
        "End Sub\n"
        "End Class\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "v = 5\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "v = Array(New X)\n"
        "Set p = New P1\n"
        "Set p.Item = New T\n"
        "p.Item = v\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report \"assigned\"\n"
        "report TypeName(p.Item(0))\n"
        "report TypeName(v)\n",
        "term;assigned;X;Integer;end;element;closed;"
    },
    {
        "release the array assigned to an array property",
        "Dim p, v\n"
        "Class P1\n"
        "Public Item\n"
        "Public List(2)\n"
        "End Class\n"
        "Class X\n"
        "Private Sub Class_Terminate\n"
        "report \"element\"\n"
        "End Sub\n"
        "End Class\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "v = 5\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "v = Array(New X)\n"
        "Set p = New P1\n"
        "Set p.List(1) = New T\n"
        "p.List(1) = v\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report \"assigned\"\n"
        "report TypeName(p.List(1))\n"
        "report TypeName(v)\n",
        "term;assigned;Variant();Integer;end;element;closed;"
    },
};

START_TEST(PropertyValue)
{
    RunCases("PropertyValue", Cases, _countof(Cases));
}
