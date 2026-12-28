/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Records the order in which the loader initializes the ldrinit test DLLs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>

static VOID LdrInitRecord(WCHAR Letter)
{
    WCHAR Order[32];
    DWORD Length;

    Length = GetEnvironmentVariableW(L"LDRINIT_ORDER", Order, ARRAYSIZE(Order));
    if (Length >= ARRAYSIZE(Order) - 1)
        return;
    Order[Length] = Letter;
    Order[Length + 1] = UNICODE_NULL;
    SetEnvironmentVariableW(L"LDRINIT_ORDER", Order);
}
