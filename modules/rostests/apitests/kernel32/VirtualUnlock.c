/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check page locks after an unsuccessful mixed-range unlock
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "precomp.h"

START_TEST(VirtualUnlock)
{
    SYSTEM_INFO info;
    BYTE *pages;
    BOOL result;
    DWORD error;

    GetSystemInfo(&info);
    pages = VirtualAlloc(NULL, 2 * info.dwPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(pages != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (!pages)
        return;

    result = VirtualLock(pages, info.dwPageSize);
    ok(result, "VirtualLock failed: %lu\n", GetLastError());
    if (result)
    {
        result = VirtualUnlock(pages, 2 * info.dwPageSize);
        error = GetLastError();
        ok(!result && error == ERROR_NOT_LOCKED, "Mixed unlock returned %d, error %lu\n", result, error);
        ok(VirtualUnlock(pages, info.dwPageSize), "Original lock lost: %lu\n", GetLastError());
    }
    VirtualFree(pages, 0, MEM_RELEASE);
}
