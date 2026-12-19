/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     EnumerateLoadedModules64 accepts both process handles and legacy process IDs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winver.h>
#include <imagehlp.h>

static BOOL CALLBACK CountModule(PCSTR ModuleName, DWORD64 BaseOfDll, ULONG SizeOfDll, PVOID UserContext)
{
    DWORD *Count = UserContext;

    ok(ModuleName != NULL, "module name is NULL\n");
    ok(BaseOfDll != 0, "module base is zero\n");
    ok(SizeOfDll != 0, "module size is zero\n");
    (*Count)++;
    return TRUE;
}

static DWORD CountFor(HANDLE Process)
{
    DWORD Count = 0;

    ok(EnumerateLoadedModules64(Process, CountModule, &Count), "enumeration error %lu\n", GetLastError());
    return Count;
}

START_TEST(EnumerateLoadedModules64)
{
    DWORD Pid = GetCurrentProcessId();
    DWORD HandleCount;
    DWORD LegacyPidCount;
    HANDLE Process;

    Process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, Pid);
    ok(Process != NULL, "OpenProcess error %lu\n", GetLastError());
    if (!Process)
        return;

    HandleCount = CountFor(Process);
    CloseHandle(Process);

    LegacyPidCount = CountFor(UlongToHandle(Pid));

    ok(HandleCount != 0, "no modules through a process handle\n");
    ok(LegacyPidCount != 0, "no modules through a legacy process id\n");
    ok(LegacyPidCount == HandleCount, "counts differ: handle %lu, process id %lu\n", HandleCount, LegacyPidCount);
}
