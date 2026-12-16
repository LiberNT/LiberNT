/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test SPI_SETWORKAREA with a buffer that cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(SetWorkAreaBuffer)
{
    RECT Before, After;
    PVOID Page;
    BOOL Result;

    ok(SystemParametersInfoW(SPI_GETWORKAREA, 0, &Before, 0), "SPI_GETWORKAREA failed: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Result = SystemParametersInfoW(SPI_SETWORKAREA, 0, &Before, 0);
    ok(Result == TRUE, "The same work area: returned %d, error %lu\n", Result, GetLastError());

    SetLastError(0xdeadbeef);
    Result = SystemParametersInfoW(SPI_SETWORKAREA, 0, NULL, 0);
    ok(Result == FALSE, "No buffer: returned %d\n", Result);
    ok(GetLastError() == ERROR_NOACCESS, "No buffer: error %lu\n", GetLastError());

    Page = VirtualAlloc(NULL, 0x1000, MEM_RESERVE, PAGE_NOACCESS);
    ok(Page != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = SystemParametersInfoW(SPI_SETWORKAREA, 0, Page, 0);
    ok(Result == FALSE, "A buffer that cannot be read: returned %d\n", Result);
    ok(GetLastError() == ERROR_NOACCESS, "A buffer that cannot be read: error %lu\n", GetLastError());
    VirtualFree(Page, 0, MEM_RELEASE);

    ok(SystemParametersInfoW(SPI_GETWORKAREA, 0, &After, 0), "SPI_GETWORKAREA failed: %lu\n", GetLastError());
    ok(EqualRect(&Before, &After), "The work area changed from %ld,%ld,%ld,%ld to %ld,%ld,%ld,%ld\n",
       Before.left, Before.top, Before.right, Before.bottom, After.left, After.top, After.right, After.bottom);
}
