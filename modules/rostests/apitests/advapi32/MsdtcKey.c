/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the key of the Distributed Transaction Coordinator exists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(MsdtcKey)
{
    static const REGSAM Views[] = { KEY_WOW64_64KEY, KEY_WOW64_32KEY };
    LONG Error;
    HKEY Key;
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Views); i++)
    {
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\MSDTC", 0, KEY_READ | Views[i], &Key);
        ok(Error == ERROR_SUCCESS, "View 0x%lx: error %ld\n", Views[i], Error);
        if (Error == ERROR_SUCCESS)
            RegCloseKey(Key);
    }
}
