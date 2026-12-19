/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the native signing level comparison API
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <ndk/sefuncs.h>

typedef NTSTATUS (NTAPI *PCOMPARE_LEVELS)(UCHAR, UCHAR);

START_TEST(NtCompareSigningLevels)
{
    static const struct
    {
        UCHAR First;
        UCHAR Second;
        NTSTATUS Status;
    } Cases[] =
    {
        { 0, 0, STATUS_SUCCESS },
        { 0, 1, STATUS_INVALID_IMAGE_HASH },
        { 2, 9, STATUS_SUCCESS },
        { 3, 2, STATUS_INVALID_IMAGE_HASH },
        { 5, 6, STATUS_SUCCESS },
        { 6, 5, STATUS_INVALID_IMAGE_HASH },
        { 7, 9, STATUS_SUCCESS },
        { 8, 7, STATUS_INVALID_IMAGE_HASH },
        { 12, 8, STATUS_SUCCESS },
        { 12, 11, STATUS_INVALID_IMAGE_HASH },
        { 14, 12, STATUS_SUCCESS },
        { 14, 13, STATUS_INVALID_IMAGE_HASH },
        { 15, 15, STATUS_INVALID_IMAGE_HASH }
    };
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    PCOMPARE_LEVELS Compare = (PCOMPARE_LEVELS)GetProcAddress(Ntdll, "NtCompareSigningLevels");
    PCOMPARE_LEVELS ZwCompare = (PCOMPARE_LEVELS)GetProcAddress(Ntdll, "ZwCompareSigningLevels");
    ULONG Index;

    ok(Compare != NULL, "NtCompareSigningLevels is missing\n");
    ok(ZwCompare != NULL, "ZwCompareSigningLevels is missing\n");
    if (!Compare || !ZwCompare)
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        ok_eq_hex(Compare(Cases[Index].First, Cases[Index].Second), Cases[Index].Status);
        ok_eq_hex(ZwCompare(Cases[Index].First, Cases[Index].Second), Cases[Index].Status);
    }
}
