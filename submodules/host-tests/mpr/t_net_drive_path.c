/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the user can type as the folder of a network drive
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include <hostcheck.h>

#include "dll/win32/mpr/netdrive.h"

static BOOLEAN
Same(const WCHAR *First, const WCHAR *Second)
{
    while (*First != 0 && *First == *Second)
        First++, Second++;
    return *First == *Second;
}

int
main(void)
{
    static const struct { const WCHAR *Typed, *Path; } Cases[] =
    {
        { L"\\\\nas\\data", L"\\\\nas\\data" },
        { L"nas\\data", L"\\\\nas\\data" },
        { L"\\nas\\data", L"\\\\nas\\data" },
        { L"//nas/data/", L"\\\\nas\\data" },
        { L"  \\\\nas\\data\\ \t", L"\\\\nas\\data" },
        { L"\\\\nas\\my files\\a b", L"\\\\nas\\my files\\a b" },
        { L"nas", L"\\\\nas" },
        { L"fd77::10\\data", L"\\\\fd77::10\\data" },
        { L"\x5e9\x5e8\x5ea\\\x5d0", L"\\\\\x5e9\x5e8\x5ea\\\x5d0" },
    };
    static const WCHAR *const Nothing[] = { L"", L"  ", L"\\\\", L" / \\ " };
    WCHAR Path[64], Guard = 0xBEEF;
    ULONG i, Length;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Path[0] = 0;
        Length = NetDrivePath(Cases[i].Typed, Path, ARRAYSIZE(Path));
        HOST_CHECK(Same(Path, Cases[i].Path));
        HOST_CHECK(Path[Length] == 0 && Length > 2);
    }
    for (i = 0; i < ARRAYSIZE(Nothing); i++)
        HOST_CHECK(NetDrivePath(Nothing[i], Path, ARRAYSIZE(Path)) == 0);
    /* \\\\ab needs five characters, and nothing is written behind the buffer */
    Path[4] = Path[5] = Guard;
    HOST_CHECK(NetDrivePath(L"ab", Path, 4) == 0);
    HOST_CHECK(Path[4] == Guard);
    HOST_CHECK(NetDrivePath(L"ab", Path, 5) == 4);
    HOST_CHECK(Path[4] == 0 && Path[5] == Guard);
    return HOST_CHECK_DONE();
}
