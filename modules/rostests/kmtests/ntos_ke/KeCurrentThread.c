/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that KeGetCurrentThread returns its caller when the thread moves to another processor inside it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define TRAP_FLAG 0x100
#define MAXIMUM_STEPS 64

typedef PKTHREAD (NTAPI *PGET_CURRENT_THREAD)(VOID);

typedef struct _STEPPING
{
    KAFFINITY Processors[2];
    ULONG Migrations;
    ULONG_PTR Start;
    ULONG StepsInside;
    volatile BOOLEAN Active;
} STEPPING, *PSTEPPING;

static
LONG
MoveOnStep(
    _In_ PEXCEPTION_POINTERS Pointers,
    _Inout_ PSTEPPING Stepping)
{
    PCONTEXT Context = Pointers->ContextRecord;
    ULONG_PTR Address = (ULONG_PTR)Pointers->ExceptionRecord->ExceptionAddress;

    if (Pointers->ExceptionRecord->ExceptionCode != STATUS_SINGLE_STEP)
        return EXCEPTION_EXECUTE_HANDLER;

    if (!Stepping->Active || Stepping->Migrations >= MAXIMUM_STEPS)
    {
        Context->EFlags &= ~TRAP_FLAG;
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    if (Address == Stepping->Start || Stepping->StepsInside != 0)
        Stepping->StepsInside++;
    _enable();
    Stepping->Migrations++;
    KeSetSystemAffinityThread(Stepping->Processors[Stepping->Migrations & 1]);
    Context->EFlags |= TRAP_FLAG;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static
PKTHREAD
CallWhileMoving(
    _In_ PGET_CURRENT_THREAD GetCurrentThread,
    _Inout_ PSTEPPING Stepping)
{
    PKTHREAD Thread = NULL;

    _SEH2_TRY
    {
        Stepping->Active = TRUE;
        __writeeflags(__readeflags() | TRAP_FLAG);
        Thread = GetCurrentThread();
        Stepping->Active = FALSE;
        __writeeflags(__readeflags() & ~TRAP_FLAG);
    }
    _SEH2_EXCEPT(MoveOnStep(_SEH2_GetExceptionInformation(), Stepping))
    {
        ok(FALSE, "exception 0x%08lx\n", _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return Thread;
}

START_TEST(KeCurrentThread)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"KeGetCurrentThread");
    KAFFINITY Active = KeQueryActiveProcessors();
    PGET_CURRENT_THREAD GetCurrentThread;
    STEPPING Stepping = { { 0 } };
    PKTHREAD Self, Thread;
    BOOLEAN DebuggerOff;
    ULONG First;

    GetCurrentThread = (PGET_CURRENT_THREAD)MmGetSystemRoutineAddress(&Name);
    ok(GetCurrentThread != NULL, "KeGetCurrentThread is not exported\n");
    if (GetCurrentThread == NULL)
        return;

    Stepping.Processors[0] = Active & (~Active + 1);
    Active &= ~Stepping.Processors[0];
    Stepping.Processors[1] = Active & (~Active + 1);
    if (skip(Stepping.Processors[1] != 0, "needs two processors\n"))
        return;

    Self = GetCurrentThread();
    Stepping.Start = (ULONG_PTR)GetCurrentThread;
    DebuggerOff = NT_SUCCESS(KdDisableDebugger());
    for (First = 0; First < 2; First++)
    {
        Stepping.Migrations = First;
        Stepping.StepsInside = 0;
        KeSetSystemAffinityThread(Stepping.Processors[First]);
        Thread = CallWhileMoving(GetCurrentThread, &Stepping);
        ok(Stepping.StepsInside >= 2, "%lu steps inside KeGetCurrentThread\n", Stepping.StepsInside);
        ok(Stepping.Migrations < MAXIMUM_STEPS, "still inside after %lu steps\n", Stepping.Migrations);
        ok(Thread == Self, "start on processor %lu: got thread %p, expected %p\n", First, Thread, Self);
    }
    KeRevertToUserAffinityThread();
    if (DebuggerOff)
        KdEnableDebugger();
}
