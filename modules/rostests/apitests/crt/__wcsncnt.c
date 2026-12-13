/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for __wcsncnt
 */

#include <apitest.h>

typedef size_t (__cdecl *PFN_wcsncnt)(const wchar_t *, size_t);

static void
CheckCount(PFN_wcsncnt Function, const wchar_t *String, size_t Count, size_t Expected)
{
    size_t Result = Function(String, Count);

    ok(Result == Expected, "Got %Iu, expected %Iu\n", Result, Expected);
}

START_TEST(__wcsncnt)
{
    static const wchar_t Empty[] = L"";
    static const wchar_t Ascii[] = L"abcdef";
    static const wchar_t SurrogatePair[] = { 0xd800, 0xdc00, L'x', 0 };
    static const wchar_t Unterminated[] = { L'a', L'b', L'c' };
    PFN_wcsncnt p_wcsncnt;

    p_wcsncnt = (PFN_wcsncnt)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "__wcsncnt");
    ok(p_wcsncnt != NULL, "__wcsncnt is not exported\n");
    if (!p_wcsncnt)
        return;

    CheckCount(p_wcsncnt, Empty, 0, 0);
    CheckCount(p_wcsncnt, Empty, 5, 0);
    CheckCount(p_wcsncnt, Ascii, 0, 0);
    CheckCount(p_wcsncnt, Ascii, 1, 1);
    CheckCount(p_wcsncnt, Ascii, 5, 5);
    CheckCount(p_wcsncnt, Ascii, 6, 6);
    CheckCount(p_wcsncnt, Ascii, 100, 6);
    CheckCount(p_wcsncnt, SurrogatePair, 1, 1);
    CheckCount(p_wcsncnt, SurrogatePair, 2, 2);
    CheckCount(p_wcsncnt, SurrogatePair, 3, 3);
    CheckCount(p_wcsncnt, SurrogatePair, 100, 3);
    CheckCount(p_wcsncnt, Unterminated, 2, 2);
    CheckCount(p_wcsncnt, Unterminated, 3, 3);
}
