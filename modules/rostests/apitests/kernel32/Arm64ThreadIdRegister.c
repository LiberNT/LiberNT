/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that TPIDR_EL0 is per-thread user-mode state on ARM64
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#if defined(_M_ARM64)

#define MAIN_VALUE 0x1234000000000001ULL
#define OTHER_VALUE 0x5555000000000002ULL

static
ULONG64
ReadThreadId(VOID)
{
    ULONG64 Value;

    __asm__ __volatile__("mrs %0, tpidr_el0" : "=r"(Value));
    return Value;
}

static
VOID
WriteThreadId(
    _In_ ULONG64 Value)
{
    __asm__ __volatile__("msr tpidr_el0, %0" :: "r"(Value));
}

static ULONG64 OtherStart;
static ULONG64 OtherAfterSleep;
static ULONG64 ApcValue;

static
DWORD
WINAPI
OtherThread(
    _In_ LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);

    OtherStart = ReadThreadId();
    WriteThreadId(OTHER_VALUE);
    Sleep(20);
    OtherAfterSleep = ReadThreadId();
    return 0;
}

static
VOID
CALLBACK
ApcRoutine(
    _In_ ULONG_PTR Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    ApcValue = ReadThreadId();
}

START_TEST(Arm64ThreadIdRegister)
{
    ULONG Count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    DWORD_PTR OldAffinity;
    DWORD_PTR ProcessAffinity = 0;
    DWORD_PTR SystemAffinity = 0;
    ULONG Processor;
    ULONG Round;
    HANDLE Thread;

    WriteThreadId(MAIN_VALUE);
    ok(ReadThreadId() == MAIN_VALUE, "TPIDR_EL0 is 0x%llx after the write\n", ReadThreadId());

    SwitchToThread();
    ok(ReadThreadId() == MAIN_VALUE, "TPIDR_EL0 is 0x%llx after SwitchToThread\n", ReadThreadId());

    Sleep(5);
    ok(ReadThreadId() == MAIN_VALUE, "TPIDR_EL0 is 0x%llx after Sleep\n", ReadThreadId());

    OldAffinity = SetThreadAffinityMask(GetCurrentThread(), 1);
    ok(OldAffinity != 0, "SetThreadAffinityMask failed, error %lu\n", GetLastError());
    for (Processor = 0; Processor < Count && Processor < sizeof(DWORD_PTR) * 8; Processor++)
    {
        SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << Processor);
        Sleep(1);
        ok(ReadThreadId() == MAIN_VALUE, "TPIDR_EL0 is 0x%llx on processor %lu\n", ReadThreadId(), Processor);
    }
    SetThreadAffinityMask(GetCurrentThread(), OldAffinity);

    _SEH2_TRY
    {
        *(volatile LONG *)NULL = 1;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
    ok(ReadThreadId() == MAIN_VALUE, "TPIDR_EL0 is 0x%llx after an access violation\n", ReadThreadId());

    ApcValue = 0;
    ok(QueueUserAPC(ApcRoutine, GetCurrentThread(), 0) != 0, "QueueUserAPC failed, error %lu\n", GetLastError());
    ok(SleepEx(0, TRUE) == WAIT_IO_COMPLETION, "SleepEx did not run the APC\n");
    ok(ApcValue == MAIN_VALUE, "TPIDR_EL0 is 0x%llx in a user APC\n", ApcValue);
    ok(ReadThreadId() == MAIN_VALUE, "TPIDR_EL0 is 0x%llx after a user APC\n", ReadThreadId());

    ok(GetProcessAffinityMask(GetCurrentProcess(), &ProcessAffinity, &SystemAffinity),
       "GetProcessAffinityMask failed, error %lu\n", GetLastError());
    ok(SetProcessAffinityMask(GetCurrentProcess(), 1), "SetProcessAffinityMask failed, error %lu\n", GetLastError());
    for (Round = 0; Round < 8; Round++)
    {
        OtherStart = 0xdeadbeefULL;
        OtherAfterSleep = 0;
        Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
        ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
        if (Thread == NULL)
            break;
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ok(OtherStart == 0, "A new thread starts with TPIDR_EL0 0x%llx in round %lu\n", OtherStart, Round);
        ok(OtherAfterSleep == OTHER_VALUE, "The other thread kept 0x%llx in round %lu\n", OtherAfterSleep, Round);
        ok(ReadThreadId() == MAIN_VALUE, "TPIDR_EL0 is 0x%llx after the other thread ran in round %lu\n",
           ReadThreadId(), Round);
    }
    SetProcessAffinityMask(GetCurrentProcess(), ProcessAffinity);

    WriteThreadId(0);
}

#else

START_TEST(Arm64ThreadIdRegister)
{
    skip("TPIDR_EL0 exists on ARM64 only\n");
}

#endif
