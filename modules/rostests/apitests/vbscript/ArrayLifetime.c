/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check arrays that a script changes while they are in use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "script_host.h"

static const SCRIPT_CASE Cases[] =
{
    {
        "erase in default property",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "Erase arr\n"
        "Value = \"v\"\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = New C\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;;end;closed;"
    },
    {
        "grow in default property",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "ReDim Preserve arr(5000)\n"
        "Value = \"v\"\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = New C\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;;end;closed;"
    },
    {
        "new size in default property",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "ReDim arr(7)\n"
        "Value = \"v\"\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = New C\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;end;closed;"
    },
    {
        "replace in default property",
        "Dim v\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "v = 5\n"
        "Value = \"v\"\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "v = Array(1, 2, 3)\n"
        "v(0) = New C\n"
        "Err.Clear\n"
        "report TypeName(v)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "Variant();end;closed;"
    },
    {
        "erase in terminate",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Erase arr\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(0) = New T\n"
        "arr(0) = \"x\"\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;err 9;err 9;end;closed;"
    },
    {
        "erase in terminate, set",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Erase arr\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(0) = New T\n"
        "Set arr(0) = Nothing\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(arr(0))\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;err 9;err 9;end;closed;"
    },
    {
        "replace in terminate",
        "Dim v\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "v = 5\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "v = Array(1, 2, 3)\n"
        "Set v(0) = New T\n"
        "v(0) = \"x\"\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(v)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;Integer;end;closed;"
    },
    {
        "erase with an element by reference",
        "Dim arr()\n"
        "Sub f(x)\n"
        "Erase arr\n"
        "x = \"new\"\n"
        "report x\n"
        "End Sub\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"old\"\n"
        "f arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;end;closed;"
    },
    {
        "grow with an element by reference",
        "Dim arr()\n"
        "Sub f(x)\n"
        "ReDim Preserve arr(5000)\n"
        "x = \"new\"\n"
        "report x\n"
        "End Sub\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"old\"\n"
        "f arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "report arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;old;end;closed;"
    },
    {
        "replace with an element by reference",
        "Dim v\n"
        "Sub f(x)\n"
        "v = 5\n"
        "x = \"new\"\n"
        "report x\n"
        "End Sub\n"
        "On Error Resume Next\n"
        "v = Array(\"old\", 2)\n"
        "f v(0)\n"
        "Err.Clear\n"
        "report TypeName(v)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "Variant();end;closed;"
    },
    {
        "errors with an element by reference",
        "Dim arr()\n"
        "Sub f(x)\n"
        "On Error Resume Next\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "x = \"new\"\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "End Sub\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"old\"\n"
        "f arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "report arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;new;err 9;end;closed;"
    },
    {
        "erase in a With block",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(0) = New T\n"
        "arr(0).Name = \"n\"\n"
        "With arr(0)\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report .Name\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "End With\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "n;term;err 9;end;closed;"
    },
    {
        "replace in a With block",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(0) = New T\n"
        "arr(0).Name = \"n\"\n"
        "With arr(0)\n"
        "Set arr(0) = Nothing\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report .Name\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "End With\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "n;term;end;closed;"
    },
    {
        "erase in a chained assignment",
        "Dim arr()\n"
        "Function f()\n"
        "Erase arr\n"
        "f = \"new\"\n"
        "End Function\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = Array(1, 2)\n"
        "arr(0)(1) = f()\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report arr(0)(1)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 9;err 9;err 9;end;closed;"
    },
    {
        "erase by the right operand",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "Erase arr\n"
        "Value = \"v\"\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"left\"\n"
        "report arr(0) & New C\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;end;closed;"
    },
    {
        "erase by the left operand",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "Erase arr\n"
        "Value = \"v\"\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"right\"\n"
        "report (New C) & arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;end;closed;"
    },
    {
        "erase in a function argument",
        "Dim arr()\n"
        "Function f()\n"
        "Erase arr\n"
        "f = \"f\"\n"
        "End Function\n"
        "Sub g(a, b)\n"
        "report a\n"
        "report b\n"
        "End Sub\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"a\"\n"
        "g arr(0), f()\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 10;3;end;closed;"
    },
    {
        "nested erase",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Erase arr\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(1) = New T\n"
        "Set arr(2) = New T\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report \"done\"\n",
        "term;term;err 9;done;end;closed;"
    },
    {
        "nested erase in an assignment",
        "Dim v\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Erase v\n"
        "\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "v = Array(1, 2, 3)\n"
        "Set v(1) = New T\n"
        "v = 5\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report TypeName(v)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;err 13;Integer;end;closed;"
    },
    {
        "nested erase in ReDim",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Erase arr\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(1) = New T\n"
        "ReDim arr(1)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;err 13;1;end;closed;"
    },
    {
        "nested erase in ReDim Preserve",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Erase arr\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(3) = New T\n"
        "ReDim Preserve arr(1)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;err 9;end;closed;"
    },
    {
        "nested ReDim in erase",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "ReDim arr(9)\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "Set arr(1) = New T\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;err 9;end;closed;"
    },
    {
        "nested read in erase",
        "Dim arr()\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "report TypeName(arr(1))\n"
        "\n"
        "End Sub\n"
        "End Class\n"
        "ReDim arr(3)\n"
        "Set arr(1) = New T\n"
        "On Error Resume Next\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;err 9;err 9;end;closed;"
    },
    {
        "erase a fixed array twice",
        "Dim arr(3)\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "Erase arr\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set arr(1) = New T\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "report TypeName(arr(1))\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "term;3;Empty;end;closed;"
    },
    {
        "erase by the new size",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "Erase arr\n"
        "Value = 2\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"old\"\n"
        "ReDim Preserve arr(New C)\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "3;old;end;closed;"
    },
    {
        "grow by the new size",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "ReDim Preserve arr(5000)\n"
        "Value = 2\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"old\"\n"
        "ReDim Preserve arr(New C)\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report arr(0)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "3;old;end;closed;"
    },
    {
        "replace by the new size",
        "Dim v\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "v = 5\n"
        "Value = 2\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "v = Array(\"old\", 2)\n"
        "ReDim Preserve v(New C)\n"
        "Err.Clear\n"
        "report TypeName(v)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "Variant();end;closed;"
    },
    {
        "erase by the new size without Preserve",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "Erase arr\n"
        "Value = 2\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "ReDim arr(New C)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "2;end;closed;"
    },
    {
        "erase by the UBound dimension",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "Erase arr\n"
        "Value = 1\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "report UBound(arr, New C)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 9;err 9;end;closed;"
    },
    {
        "erase by the LBound dimension",
        "Dim arr()\n"
        "Class C\n"
        "Public Default Property Get Value\n"
        "Erase arr\n"
        "Value = 1\n"
        "End Property\n"
        "End Class\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "report LBound(arr, New C)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 9;err 9;end;closed;"
    },
    {
        "erase in For Each",
        "Dim arr()\n"
        "Dim x\n"
        "On Error Resume Next\n"
        "ReDim arr(2)\n"
        "arr(0) = \"a\"\n"
        "arr(1) = \"b\"\n"
        "arr(2) = \"c\"\n"
        "For Each x In arr\n"
        "report x\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "Next\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "a;err 10;b;err 10;c;err 10;2;end;closed;"
    },
    {
        "replace in For Each",
        "Dim v, x\n"
        "On Error Resume Next\n"
        "v = Array(\"a\", \"b\", \"c\")\n"
        "For Each x In v\n"
        "report x\n"
        "v = 5\n"
        "Next\n"
        "Err.Clear\n"
        "report TypeName(v)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "a;b;c;Variant();end;closed;"
    },
    {
        "new size in For Each",
        "Dim arr()\n"
        "Dim x\n"
        "On Error Resume Next\n"
        "ReDim arr(1)\n"
        "arr(0) = \"a\"\n"
        "arr(1) = \"b\"\n"
        "For Each x In arr\n"
        "report x\n"
        "ReDim Preserve arr(6)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "Next\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "a;err 10;b;err 10;1;end;closed;"
    },
    {
        "erase the outer array in For Each",
        "Dim arr()\n"
        "Dim x\n"
        "On Error Resume Next\n"
        "ReDim arr(1)\n"
        "arr(0) = Array(\"a\", \"b\")\n"
        "For Each x In arr(0)\n"
        "report x\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "Next\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "a;b;err 9;end;closed;"
    },
    {
        "replace the object in a With block",
        "Dim g\n"
        "Class T\n"
        "Public Name\n"
        "Private Sub Class_Terminate\n"
        "report \"term\"\n"
        "\n"
        "End Sub\n"
        "End Class\n"
        "On Error Resume Next\n"
        "Set g = New T\n"
        "g.Name = \"n\"\n"
        "With g\n"
        "Set g = Nothing\n"
        "report .Name\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "End With\n"
        "report TypeName(g)\n",
        "n;term;Nothing;end;closed;"
    },
    {
        "erase after errors",
        "Dim arr()\n"
        "On Error Resume Next\n"
        "ReDim arr(3)\n"
        "arr(0) = \"x\"\n"
        "report arr(0) & arr(9)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report CInt(arr(0))\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "arr(1)(2) = 3\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "If arr(0) Then report \"true\"\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "arr(0).x = 5\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "arr(0).x 5\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "Erase arr\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n"
        "report UBound(arr)\n"
        "If Err.Number <> 0 Then report \"err \" & Err.Number\n"
        "Err.Clear\n",
        "err 9;err 13;err 13;true;err 13;err 424;err 424;err 9;end;closed;"
    },
};

START_TEST(ArrayLifetime)
{
    RunCases("ArrayLifetime", Cases, _countof(Cases));
}
