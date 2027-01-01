/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that an ARMv7 kernel abort inside a UEFI runtime call returns to the caller instead of stopping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostasmsource.h>
#include "ntos/ke/arm/firmware.c"
#include "ntos/ke/arm/trapc.c"
#include <hostasmsourceend.h>
#include <hostrt.h>
#include <setjmp.h>

/* The trap frame keeps the low 32 bits of an address, which is all of it on the target */
#define RECOVER ((ULONG)((ULONG_PTR)KiArmFirmwareRecover & ~(ULONG_PTR)1))

enum { NONE, FAULT, ALIGN, BUGCHECK, RAISE };
static int Action;
static ETHREAD Threads[2];
static PKTHREAD CurrentThread = &Threads[0].Tcb;
static NTSTATUS FaultResult;
static jmp_buf Stopped;

PKTHREAD NTAPI KeGetCurrentThread(VOID) { return CurrentThread; }
__attribute__((aligned(4))) VOID NTAPI KiArmFirmwareRecover(VOID) { HostFail("the test only compares the address"); }
NTSTATUS NTAPI KiArmEmulateUnalignedAccess(PKTRAP_FRAME TrapFrame, PULONG Address, PBOOLEAN Write)
{ (void)TrapFrame; (void)Address; (void)Write; Action = ALIGN; return STATUS_SUCCESS; }
VOID NTAPI KiDispatchException(PEXCEPTION_RECORD Record, PKEXCEPTION_FRAME ExceptionFrame, PKTRAP_FRAME TrapFrame, KPROCESSOR_MODE Mode, BOOLEAN First)
{ (void)Record; (void)ExceptionFrame; (void)TrapFrame; (void)Mode; (void)First; Action = RAISE; }
VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P0, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3)
{ (void)Code; (void)P0; (void)P1; (void)P2; (void)P3; Action = BUGCHECK; longjmp(Stopped, 1); }
NTSTATUS NTAPI MmAccessFault(ULONG FaultCode, PVOID Address, KPROCESSOR_MODE Mode, PVOID TrapInformation)
{ (void)FaultCode; (void)Address; (void)Mode; (void)TrapInformation; Action = FAULT; return FaultResult; }

/* The firmware body the thunk runs: an abort at Status on Address, or a plain return. */
enum { RETURN, ABORT, ABORT_OTHER_THREAD, ABORT_RAISED_IRQL, ABORT_USER } Scenario;
static ULONG AbortStatus;
static KTRAP_FRAME Frame;
static int FaultAction;
static ULONG_PTR SeenArguments[KI_ARM_FIRMWARE_ARGUMENTS];

static void Abort(ULONG Mode, ULONG Status)
{
    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Cpsr = Mode | CPSR_IT_MASK;
    Frame.Pc = 0xBC40D524;
    Action = NONE;
    if (setjmp(Stopped) == 0)
        KiArmHandleAbort(&Frame, 0x7000E010, Status, FALSE);
}

BOOLEAN NTAPI KiArmCallFirmwareThunk(PKI_ARM_FIRMWARE_CALL Call)
{
    KIRQL Saved = HostIrql;

    HOST_CHECK(Call->Function == (PVOID)0x1000);
    Call->RecoveryStack = 0x8000;
    RtlCopyMemory(SeenArguments, Call->Arguments, sizeof(SeenArguments));
    Action = NONE;
    if (Scenario == RETURN)
    {
        Call->RecoveryStack = 0;
        Call->Result = 0x55;
        return TRUE;
    }
    if (Scenario == ABORT_OTHER_THREAD)
        CurrentThread = &Threads[1].Tcb;
    if (Scenario == ABORT_RAISED_IRQL)
        HostIrql = HIGH_LEVEL;

    Abort(Scenario == ABORT_USER ? CPSR_MODE_USER : CPSR_MODE_SVC, AbortStatus);
    FaultAction = Action;
    HostIrql = Saved;
    CurrentThread = &Threads[0].Tcb;

    Call->RecoveryStack = 0;
    if (Frame.Pc == RECOVER)
    {
        HOST_CHECK(Frame.R0 == (ULONG)(ULONG_PTR)Call);
        return FALSE;
    }
    Call->Result = 0x66;
    return TRUE;
}

static BOOLEAN Run(int Kind, KIRQL CallIrql, ULONG Status, ULONG_PTR *Result)
{
    static const ULONG_PTR Arguments[KI_ARM_FIRMWARE_ARGUMENTS] = { 1, 2, 3, 4, 5 };
    BOOLEAN Returned;
    ULONG i;

    Scenario = Kind;
    AbortStatus = Status;
    HostIrql = CallIrql;
    FaultResult = STATUS_ACCESS_VIOLATION;
    FaultAction = NONE;
    *Result = 0x77;
    Returned = KiArmCallFirmware((PVOID)0x1000, Arguments, Result);
    for (i = 0; i < KI_ARM_FIRMWARE_ARGUMENTS; i++)
        HOST_CHECK(SeenArguments[i] == Arguments[i]);
    for (i = 0; i < KI_ARM_FIRMWARE_CALL_SLOTS; i++)
    {
        HOST_CHECK(KiArmFirmwareCalls[i] == NULL);
        HOST_CHECK(KiArmFirmwareCallOwners[i] == NULL);
    }
    return Returned;
}

int main(void)
{
    static const KIRQL Levels[] = { 0, APC_LEVEL, DISPATCH_LEVEL, HIGH_LEVEL };
    /* Translation fault (FS 0x05), section permission fault (FS 0x0D) and synchronous external abort (FS 0x08). */
    static const ULONG Statuses[] = { 0x05, 0x0D, 0x08, 0x805 };
    ULONG_PTR Result;
    ULONG i, j;

    HOST_CHECK(Run(RETURN, HIGH_LEVEL, 0x05, &Result) == TRUE);
    HOST_CHECK(Result == 0x55);

    for (i = 0; i < sizeof(Levels) / sizeof(Levels[0]); i++)
    {
        for (j = 0; j < sizeof(Statuses) / sizeof(Statuses[0]); j++)
        {
            HOST_CHECK(Run(ABORT, Levels[i], Statuses[j], &Result) == FALSE);
            HOST_CHECK(FaultAction != BUGCHECK && FaultAction != RAISE);
            HOST_CHECK(Result == 0x77);
            HOST_CHECK(Frame.R0 != 0);
            HOST_CHECK(Frame.Pc == RECOVER);
            HOST_CHECK((Frame.Cpsr & CPSR_THUMB) != 0);
            HOST_CHECK((Frame.Cpsr & CPSR_IT_MASK) == 0);
            HOST_CHECK((Frame.Cpsr & CPSR_MODE_MASK) == CPSR_MODE_SVC);
        }
    }

    HOST_CHECK(Run(ABORT_OTHER_THREAD, HIGH_LEVEL, 0x05, &Result) == TRUE);
    HOST_CHECK(FaultAction == BUGCHECK);
    HOST_CHECK(Run(ABORT_RAISED_IRQL, 0, 0x05, &Result) == TRUE);
    HOST_CHECK(FaultAction == BUGCHECK);
    HOST_CHECK(Run(ABORT_RAISED_IRQL, 0, 0x08, &Result) == TRUE);
    HOST_CHECK(FaultAction == BUGCHECK);
    HOST_CHECK(Run(ABORT_USER, HIGH_LEVEL, 0x05, &Result) == TRUE);
    HOST_CHECK(FaultAction == BUGCHECK);
    HOST_CHECK(Run(ABORT_USER, 0, 0x05, &Result) == TRUE);
    HOST_CHECK(FaultAction == RAISE);

    HostIrql = HIGH_LEVEL;
    FaultResult = STATUS_ACCESS_VIOLATION;
    Abort(CPSR_MODE_SVC, 0x05);
    HOST_CHECK(Action == BUGCHECK);

    HostIrql = PASSIVE_LEVEL;
    return HOST_CHECK_DONE();
}
