/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test ReplacePartitionUnit
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFN_REPLACE_PARTITION_UNIT)(PWSTR, PWSTR, ULONG);

START_TEST(ReplacePartitionUnit)
{
    PFN_REPLACE_PARTITION_UNIT pReplace;
    WCHAR Target[] = L"\\Device\\LiberNTNoSuchPartitionUnit0";
    WCHAR Spare[] = L"\\Device\\LiberNTNoSuchPartitionUnit1";
    BOOL Ret;

    pReplace = (PFN_REPLACE_PARTITION_UNIT)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "ReplacePartitionUnit");
    ok(pReplace != NULL, "kernel32 does not export ReplacePartitionUnit\n");
    if (!pReplace)
        return;

    SetLastError(0xdeadbeef);
    Ret = pReplace(NULL, Spare, 0);
    ok(!Ret, "NULL target succeeded\n");
    ok(GetLastError() == ERROR_PRIVILEGE_NOT_HELD, "NULL target: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = pReplace(Target, NULL, 0);
    ok(!Ret, "NULL spare succeeded\n");
    ok(GetLastError() == ERROR_PRIVILEGE_NOT_HELD, "NULL spare: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = pReplace(Target, Spare, 0);
    ok(!Ret, "replacing a partition unit succeeded\n");
    ok(GetLastError() == ERROR_PRIVILEGE_NOT_HELD, "replacing a partition unit: error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = pReplace(Target, Spare, 0xffffffff);
    ok(!Ret, "replacing with all flags succeeded\n");
}
