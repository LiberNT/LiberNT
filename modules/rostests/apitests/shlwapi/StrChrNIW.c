/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test StrChrNIW
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shlwapi.h>

typedef PWSTR (WINAPI *PSTRCHRNIW)(PCWSTR, WCHAR, UINT);

START_TEST(StrChrNIW)
{
    static const WCHAR Text[] = L"abcDEFabc";
    static const WCHAR Embedded[] = { 'a', 'b', 0, 'X', 0 };
    PSTRCHRNIW Shlwapi = (PSTRCHRNIW)GetProcAddress(GetModuleHandleW(L"shlwapi.dll"), "StrChrNIW");
    PSTRCHRNIW Kernelbase = (PSTRCHRNIW)GetProcAddress(LoadLibraryW(L"kernelbase.dll"), "StrChrNIW");

    ok(Kernelbase != NULL, "kernelbase does not export StrChrNIW\n");
    if (!Shlwapi)
    {
        trace("shlwapi does not export StrChrNIW by name\n");
        Shlwapi = Kernelbase;
    }
    if (!Shlwapi) return;

    ok(Shlwapi(Text, L'd', 9) == Text + 3, "lower-case match of an upper-case character\n");
    ok(Shlwapi(Text, L'D', 9) == Text + 3, "upper-case match\n");
    ok(Shlwapi(Text, L'A', 9) == Text, "the first match is not returned\n");
    ok(Shlwapi(Text, L'f', 5) == NULL, "a match past the limit was returned\n");
    ok(Shlwapi(Text, L'f', 6) == Text + 5, "a match at the last allowed character was missed\n");
    ok(Shlwapi(Text, L'a', 0) == NULL, "a zero limit matched\n");
    ok(Shlwapi(Text, L'z', 100) == NULL, "a missing character matched\n");
    ok(Shlwapi(Embedded, L'x', 5) == NULL, "the search went past the terminator\n");
    ok(Shlwapi(Text, 0, 100) == NULL, "the terminator matched\n");
    ok(Shlwapi(NULL, L'a', 5) == NULL, "a NULL string matched\n");
    {
        static const WCHAR Accented[] = { 0x00e9, 't', 0x00c9, 0 };
        ok(Shlwapi(Accented, 0x00c9, 3) == Accented, "an accented character was not matched case-insensitively\n");
    }
    if (Kernelbase)
        ok(Kernelbase(Text, L'e', 9) == Text + 4, "kernelbase StrChrNIW\n");
}
