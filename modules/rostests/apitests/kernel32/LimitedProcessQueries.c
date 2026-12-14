/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Process queries documented to work through a limited-information handle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(LimitedProcessQueries)
{
    MEMORY_PRIORITY_INFORMATION Priority;
    USHORT Groups[4];
    USHORT Count = ARRAYSIZE(Groups);
    HANDLE Process;
    DWORD HandleCount;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId());
    ok(Process != NULL, "OpenProcess failed %lu\n", GetLastError());
    if (!Process) return;

    ok(GetProcessGroupAffinity(Process, &Count, Groups) && Count >= 1,
       "GetProcessGroupAffinity failed %lu, count %u\n", GetLastError(), Count);

    ZeroMemory(&Priority, sizeof(Priority));
    ok(GetProcessInformation(Process, ProcessMemoryPriority, &Priority, sizeof(Priority)),
       "ProcessMemoryPriority failed %lu\n", GetLastError());
    ok(Priority.MemoryPriority == MEMORY_PRIORITY_NORMAL, "memory priority %lu\n", Priority.MemoryPriority);

    HandleCount = 0;
    ok(GetProcessHandleCount(Process, &HandleCount), "GetProcessHandleCount failed %lu\n", GetLastError());
    ok(HandleCount != 0, "handle count %lu\n", HandleCount);

    CloseHandle(Process);

    Process = OpenProcess(SYNCHRONIZE, FALSE, GetCurrentProcessId());
    ok(Process != NULL, "OpenProcess(SYNCHRONIZE) failed %lu\n", GetLastError());
    if (!Process) return;
    SetLastError(0xdeadbeef);
    ok(!GetProcessHandleCount(Process, &HandleCount), "GetProcessHandleCount succeeded without query access\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "error %lu\n", GetLastError());
    CloseHandle(Process);
}
