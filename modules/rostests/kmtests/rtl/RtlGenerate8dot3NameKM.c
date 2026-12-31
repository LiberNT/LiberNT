/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Extensions of the short names that file systems generate
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

START_TEST(RtlGenerate8dot3NameKM)
{
    static const struct
    {
        PCWSTR Name;
        PCWSTR Short;
    } Cases[] =
    {
        { L"Long File test.path", L"LONGFI~1.PAT" },
        { L"abc.txt.orig", L"ABCTXT~1.ORI" },
        { L"abc.a b c d", L"ABC~1.ABC" },
        { L"abc.jpeg", L"ABC~1.JPE" },
        { L"a+b.html", L"A_B~1.HTM" },
    };
    GENERATE_NAME_CONTEXT Context;
    WCHAR Buffer[13];
    UNICODE_STRING Name, Short;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        RtlZeroMemory(Buffer, sizeof(Buffer));
        RtlInitUnicodeString(&Name, Cases[i].Name);
        RtlInitEmptyUnicodeString(&Short, Buffer, 12 * sizeof(WCHAR));
        Status = RtlGenerate8dot3Name(&Name, FALSE, &Context, &Short);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(!wcscmp(Buffer, Cases[i].Short), "The short name of %S is %S, expected %S\n", Cases[i].Name, Buffer, Cases[i].Short);
    }
}
