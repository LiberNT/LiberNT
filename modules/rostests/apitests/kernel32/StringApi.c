/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 string copy, append and comparison contracts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(StringApi)
{
    CHAR Narrow[16];
    WCHAR Wide[16];
    INT Count, Length;

    for (Count = -1; Count <= 5; ++Count)
    {
        memset(Narrow, '!', sizeof(Narrow));
        memset(Wide, 0x21, sizeof(Wide));
        Length = Count < 0 || Count > 3 ? 3 : max(0, Count - 1);

        SetLastError(0x1234);
        ok_eq_pointer(lstrcpynA(Narrow, "abc", Count), Narrow);
        ok_eq_ulong(GetLastError(), 0x1234);
        ok_eq_pointer(lstrcpynW(Wide, L"abc", Count), Wide);
        ok_eq_ulong(GetLastError(), 0x1234);
        if (Count)
        {
            ok(!memcmp(Narrow, "abc", Length), "ANSI prefix, count %d\n", Count);
            ok(!memcmp(Wide, L"abc", Length * sizeof(WCHAR)), "Unicode prefix, count %d\n", Count);
            ok_eq_int(Narrow[Length], 0);
            ok_eq_int(Wide[Length], 0);
            ++Length;
        }
        ok_eq_int(Narrow[Length], '!');
        ok_eq_int(Wide[Length], 0x2121);
    }

    ok_eq_pointer(lstrcpyA(Narrow, "Start"), Narrow);
    ok_eq_pointer(lstrcatA(Narrow, "End"), Narrow);
    ok_str(Narrow, "StartEnd");
    ok_eq_int(lstrlenA(Narrow), 8);
    ok_eq_pointer(lstrcpyW(Wide, L"Start"), Wide);
    ok_eq_pointer(lstrcatW(Wide, L"End"), Wide);
    ok_wstr(Wide, L"StartEnd");
    ok_eq_int(lstrlenW(Wide), 8);
    ok_eq_int(lstrcmpA(Narrow, "StartEnd"), 0);
    ok_eq_int(lstrcmpW(Wide, L"StartEnd"), 0);
    ok_eq_int(lstrcmpiA(Narrow, "STARTEND"), 0);
    ok_eq_int(lstrcmpiW(Wide, L"STARTEND"), 0);
    ok_eq_int(lstrcmpA("a", "z"), -1);
    ok_eq_int(lstrcmpW(L"z", L"a"), 1);
    ok_eq_int(lstrcmpiA("A", "z"), -1);
    ok_eq_int(lstrcmpiW(L"Z", L"a"), 1);
}
