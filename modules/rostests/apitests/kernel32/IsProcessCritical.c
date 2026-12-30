/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IsProcessCritical export and results
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/setypes.h>

typedef BOOL (WINAPI *IS_PROCESS_CRITICAL)(HANDLE, PBOOL);
typedef HANDLE (NTAPI *CSR_GET_PROCESS_ID)(VOID);

static void TestHandle(IS_PROCESS_CRITICAL IsCritical, HANDLE Process, BOOL Expected, const char *Name)
{
    BOOL Critical = 0x55;

    SetLastError(0xdeadbeef);
    ok(IsCritical(Process, &Critical), "%s: IsProcessCritical failed %lu\n", Name, GetLastError());
    ok(Critical == Expected, "%s: critical %d, expected %d\n", Name, Critical, Expected);
}

static void TestFailure(IS_PROCESS_CRITICAL IsCritical, HANDLE Process, DWORD Error, const char *Name)
{
    BOOL Critical = 0x55;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = IsCritical(Process, &Critical);
    ok(!Result, "%s: IsProcessCritical succeeded, critical %d\n", Name, Critical);
    ok(GetLastError() == Error, "%s: error %lu, expected %lu\n", Name, GetLastError(), Error);
    ok(Critical == 0x55, "%s: critical written %d\n", Name, Critical);
}

START_TEST(IsProcessCritical)
{
    IS_PROCESS_CRITICAL IsCritical;
    CSR_GET_PROCESS_ID CsrGetProcessId;
    HANDLE Process;
    BOOLEAN WasEnabled = FALSE;
    NTSTATUS Status;

    IsCritical = (IS_PROCESS_CRITICAL)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsProcessCritical");
    ok(IsCritical != NULL, "kernel32 does not export IsProcessCritical\n");
    if (!IsCritical)
        return;

    TestHandle(IsCritical, GetCurrentProcess(), FALSE, "current");

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId());
    ok(Process != NULL, "OpenProcess limited failed %lu\n", GetLastError());
    if (Process)
    {
        TestHandle(IsCritical, Process, FALSE, "limited");
        CloseHandle(Process);
    }

    Process = OpenProcess(SYNCHRONIZE, FALSE, GetCurrentProcessId());
    ok(Process != NULL, "OpenProcess synchronize failed %lu\n", GetLastError());
    if (Process)
    {
        TestFailure(IsCritical, Process, ERROR_ACCESS_DENIED, "synchronize");
        CloseHandle(Process);
    }

    TestFailure(IsCritical, NULL, ERROR_INVALID_HANDLE, "null");

    CsrGetProcessId = (CSR_GET_PROCESS_ID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "CsrGetProcessId");
    ok(CsrGetProcessId != NULL, "ntdll does not export CsrGetProcessId\n");
    if (!CsrGetProcessId)
        return;

    Status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &WasEnabled);
    if (!NT_SUCCESS(Status))
    {
        skip("The debug privilege is not held: 0x%lx\n", Status);
        return;
    }
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, HandleToUlong(CsrGetProcessId()));
    ok(Process != NULL, "OpenProcess csrss failed %lu\n", GetLastError());
    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, WasEnabled, FALSE, &WasEnabled);
    if (Process)
    {
        TestHandle(IsCritical, Process, TRUE, "csrss");
        CloseHandle(Process);
    }
}
