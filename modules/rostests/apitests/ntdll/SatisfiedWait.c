/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that waits satisfied without blocking keep the thread running
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SATISFIED_WAITS 500
#define ALLOWED_SWITCHES 4

static volatile LONG StopSpinning;

static DWORD WINAPI
SpinThread(PVOID Parameter)
{
    volatile ULONG Count = 0;

    UNREFERENCED_PARAMETER(Parameter);

    while (!StopSpinning)
        ++Count;
    return 0;
}

static BOOLEAN
QueryContextSwitches(PULONG Switches)
{
    PSYSTEM_PROCESS_INFORMATION Buffer = NULL, Process;
    ULONG Length = 0x40000, Index;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    for (;;)
    {
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
        if (!Buffer)
            return FALSE;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        Length *= 2;
    }

    for (Process = Buffer; NT_SUCCESS(Status) && !Found;
         Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset))
    {
        if (Process->UniqueProcessId == UlongToHandle(GetCurrentProcessId()))
        {
            PSYSTEM_THREAD_INFORMATION Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);

            for (Index = 0; Index < Process->NumberOfThreads && !Found; Index++)
            {
                if (Threads[Index].ClientId.UniqueThread == UlongToHandle(GetCurrentThreadId()))
                {
                    *Switches = Threads[Index].ContextSwitches;
                    Found = TRUE;
                }
            }
        }
        if (!Process->NextEntryOffset)
            break;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return Found;
}

static ULONG
CountSwitchingWaits(PCSTR What, HANDLE Event, HANDLE Mutex, BOOLEAN Multiple)
{
    HANDLE Objects[2] = { Event, Mutex };
    ULONG Index, Before = 0, After = 0;
    DWORD Result;

    ok(QueryContextSwitches(&Before), "%s: this thread is not listed\n", What);
    for (Index = 0; Index < SATISFIED_WAITS; Index++)
    {
        if (Multiple)
            Result = WaitForMultipleObjects(2, Objects, TRUE, INFINITE);
        else
            Result = WaitForSingleObject(Mutex ? Mutex : Event, INFINITE);
        if (Result != WAIT_OBJECT_0)
        {
            ok(FALSE, "%s: wait %lu returned %lu, error %lu\n", What, Index, Result, GetLastError());
            break;
        }
        if (Mutex)
            ReleaseMutex(Mutex);
    }
    ok(QueryContextSwitches(&After), "%s: this thread is not listed\n", What);
    return After - Before;
}

START_TEST(SatisfiedWait)
{
    HANDLE Threads[MAXIMUM_WAIT_OBJECTS], Event, Mutex;
    SYSTEM_INFO Info;
    ULONG Count, Created = 0, Index, Switches;

    GetSystemInfo(&Info);
    Count = min(Info.dwNumberOfProcessors, MAXIMUM_WAIT_OBJECTS);

    Event = CreateEventW(NULL, TRUE, TRUE, NULL);
    ok(Event != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Mutex = CreateMutexW(NULL, TRUE, NULL);
    ok(Mutex != NULL, "CreateMutex failed: %lu\n", GetLastError());
    if (!Event || !Mutex)
        return;

    StopSpinning = 0;
    for (Index = 0; Index < Count; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, SpinThread, NULL, 0, NULL);
        ok(Threads[Index] != NULL, "CreateThread %lu failed: %lu\n", Index, GetLastError());
        if (!Threads[Index])
            break;
        ++Created;
    }
    Sleep(50);

    Switches = CountSwitchingWaits("signaled event", Event, NULL, FALSE);
    ok(Switches <= ALLOWED_SWITCHES, "%lu context switches in %u signaled event waits\n", Switches, SATISFIED_WAITS);

    Switches = CountSwitchingWaits("owned mutex", NULL, Mutex, FALSE);
    ok(Switches <= ALLOWED_SWITCHES, "%lu context switches in %u owned mutex waits\n", Switches, SATISFIED_WAITS);

    Switches = CountSwitchingWaits("event and mutex", Event, Mutex, TRUE);
    ok(Switches <= ALLOWED_SWITCHES, "%lu context switches in %u satisfied multiple-object waits\n", Switches, SATISFIED_WAITS);

    InterlockedExchange(&StopSpinning, 1);
    for (Index = 0; Index < Created; Index++)
    {
        WaitForSingleObject(Threads[Index], INFINITE);
        CloseHandle(Threads[Index]);
    }
    ReleaseMutex(Mutex);
    CloseHandle(Mutex);
    CloseHandle(Event);
}
