/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test process and thread queries whose buffer loses its access while they run
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef BOOL (WINAPI *GET_SYSTEM_CPU_SET_INFORMATION)(PVOID, ULONG, PULONG, HANDLE, ULONG);
typedef BOOL (WINAPI *SET_PROCESS_DEFAULT_CPU_SETS)(HANDLE, const ULONG *, ULONG);
typedef BOOL (WINAPI *SET_THREAD_SELECTED_CPU_SETS)(HANDLE, const ULONG *, ULONG);

#define RUN_TIME 1500

static PVOID s_Page;
static volatile LONG s_Stop;

static DWORD WINAPI Protector(LPVOID Parameter)
{
    DWORD Old;

    while (!s_Stop)
    {
        VirtualProtect(s_Page, 4096, PAGE_NOACCESS, &Old);
        VirtualProtect(s_Page, 4096, PAGE_READWRITE, &Old);
    }
    return 0;
}

static VOID Query(PCSTR Name, BOOLEAN Thread, ULONG Class, ULONG Length)
{
    ULONG Calls = 0, Done = 0, Faulted = 0, Other = 0, Returned;
    NTSTATUS Status, Odd = STATUS_SUCCESS;
    DWORD Start;
    HANDLE Worker;

    s_Stop = 0;
    Worker = CreateThread(NULL, 0, Protector, NULL, 0, NULL);
    ok(Worker != NULL, "%s: CreateThread failed: %lu\n", Name, GetLastError());
    if (!Worker)
        return;

    Start = GetTickCount();
    while (GetTickCount() - Start < RUN_TIME)
    {
        if (Thread)
            Status = NtQueryInformationThread(NtCurrentThread(), Class, s_Page, Length, &Returned);
        else
            Status = NtQueryInformationProcess(NtCurrentProcess(), Class, s_Page, Length, &Returned);
        Calls++;
        if (NT_SUCCESS(Status))
            Done++;
        else if (Status == STATUS_ACCESS_VIOLATION)
            Faulted++;
        else
        {
            Other++;
            Odd = Status;
        }
    }

    s_Stop = 1;
    WaitForSingleObject(Worker, INFINITE);
    CloseHandle(Worker);

    ok(Other == 0, "%s: %lu of %lu calls returned 0x%lx\n", Name, Other, Calls, Odd);
    ok(Done != 0, "%s: none of %lu calls succeeded\n", Name, Calls);
    trace("%s: %lu calls, %lu succeeded, %lu found the buffer without access\n", Name, Calls, Done, Faulted);
}

START_TEST(QueryInformationBufferProtect)
{
    GET_SYSTEM_CPU_SET_INFORMATION GetSets;
    SET_PROCESS_DEFAULT_CPU_SETS SetProcessSets;
    SET_THREAD_SELECTED_CPU_SETS SetThreadSets;
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PSYSTEM_CPU_SET_INFORMATION Set;
    ULONG Ids[64], Count = 0, Size = 0, Offset;
    PUCHAR Sets;

    s_Page = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(s_Page != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (!s_Page)
        return;

    ((PULONG)s_Page)[0] = 1;
    Query("ProcessMitigationPolicy", FALSE, ProcessMitigationPolicy, sizeof(ULONG) * 2);
    Query("ProcessQuotaLimits", FALSE, ProcessQuotaLimits, sizeof(QUOTA_LIMITS));
    Query("ProcessTelemetryIdInformation", FALSE, ProcessTelemetryIdInformation, 4096);

    GetSets = (GET_SYSTEM_CPU_SET_INFORMATION)GetProcAddress(Kernel32, "GetSystemCpuSetInformation");
    SetProcessSets = (SET_PROCESS_DEFAULT_CPU_SETS)GetProcAddress(Kernel32, "SetProcessDefaultCpuSets");
    SetThreadSets = (SET_THREAD_SELECTED_CPU_SETS)GetProcAddress(Kernel32, "SetThreadSelectedCpuSets");
    ok(GetSets && SetProcessSets && SetThreadSets, "the CPU set routines are missing\n");
    if (GetSets && SetProcessSets && SetThreadSets)
    {
        GetSets(NULL, 0, &Size, GetCurrentProcess(), 0);
        Sets = HeapAlloc(GetProcessHeap(), 0, Size);
        ok(Sets && GetSets(Sets, Size, &Size, GetCurrentProcess(), 0), "GetSystemCpuSetInformation failed: %lu\n", GetLastError());
        for (Offset = 0; Sets && Offset < Size && Count < ARRAYSIZE(Ids); Offset += Set->Size)
        {
            Set = (PSYSTEM_CPU_SET_INFORMATION)(Sets + Offset);
            if (Set->Size == 0)
                break;
            if (Set->Type == CpuSetInformation)
                Ids[Count++] = Set->CpuSet.Id;
        }
        ok(Count != 0, "no CPU sets\n");
        if (Count)
        {
            ok(SetProcessSets(GetCurrentProcess(), Ids, Count), "SetProcessDefaultCpuSets failed: %lu\n", GetLastError());
            Query("ProcessDefaultCpuSetsInformation", FALSE, ProcessDefaultCpuSetsInformation, Count * sizeof(ULONG));
            ok(SetThreadSets(GetCurrentThread(), Ids, Count), "SetThreadSelectedCpuSets failed: %lu\n", GetLastError());
            Query("ThreadSelectedCpuSets", TRUE, ThreadSelectedCpuSets, Count * sizeof(ULONG));
            SetThreadSets(GetCurrentThread(), NULL, 0);
            SetProcessSets(GetCurrentProcess(), NULL, 0);
        }
        HeapFree(GetProcessHeap(), 0, Sets);
    }

    VirtualFree(s_Page, 0, MEM_RELEASE);
}
