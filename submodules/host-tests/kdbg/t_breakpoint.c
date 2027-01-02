/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process breakpoints on shared user instructions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef KDBG
#define KDBG 1
#endif

#include "ntos/kdbg/kdbcore.c"
#include "ntos/kdbg/i386/kdbwatch.c"
#include "ntos/kd64/kdexception.c"
#define KdbpCliMainLoop TestUnusedLoop
#include "ntos/kdbg/kdbcli.c"
#undef KdbpCliMainLoop
#include <hostrt.h>

#define SITE 0x401001
#define ALIAS 0x601001
#define SHARED 0x1001
#define PRIVATE 0x2001

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
static EPROCESS Owner, Other;
static ULONG64 OwnerPage, OtherPage;
static UCHAR Code, PrivateCode;
static CONTEXT Trap;
static ULONG Stops, Messages, Pins;
static BOOLEAN FailWrite;

static VOID Select(PEPROCESS Process)
{
    KeGetCurrentThread()->ApcState.Process = &Process->Pcb;
    KdbCurrentProcess = Process;
    KdbCurrentTrapFrame = &Trap;
}

BOOLEAN MmDbgTranslateUserAddress(PEPROCESS Process, ULONG_PTR Address, PULONG64 Physical, BOOLEAN Pin)
{
    if (Address != SITE && Address != ALIAS)
        return FALSE;
    *Physical = (Process == &Owner) ? OwnerPage : OtherPage;
    if (Pin && *Physical)
        Pins++;
    return *Physical != 0;
}

NTSTATUS NTAPI KdpCopyProcessMemoryChunks(PEPROCESS Process, ULONG64 Address, PVOID Buffer, ULONG Size,
                                         ULONG Chunk, ULONG Flags, PULONG Actual)
{
    ULONG64 Physical = Address;
    PUCHAR Byte;

    if (!(Flags & MMDBG_COPY_PHYSICAL) &&
        !MmDbgTranslateUserAddress(Process ? Process : PsGetCurrentProcess(), Address, &Physical, FALSE))
        return STATUS_UNSUCCESSFUL;
    if ((Physical != SHARED && Physical != PRIVATE) || Size != 1)
        return STATUS_UNSUCCESSFUL;
    Byte = Physical == SHARED ? &Code : &PrivateCode;
    if (Flags & MMDBG_COPY_WRITE)
    {
        if (FailWrite)
            return STATUS_UNSUCCESSFUL;
        *Byte = *(PUCHAR)Buffer;
    }
    else
        *(PUCHAR)Buffer = *Byte;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI MmIsAddressValid(PVOID Address) { return FALSE; }
BOOLEAN NTAPI MmIsSessionAddress(PVOID Address) { return FALSE; }
VOID KdbPutsN(PCCH String, USHORT Length) { Messages++; }
VOID KdbPrintf(PCSTR Format, ...) { Messages++; }
VOID KdbPuts(PCSTR String) { Messages++; }

VOID KbdDisableMouse(VOID) { }
VOID KbdEnableMouse(VOID) { }
BOOLEAN KdpScreenEnterStop(BOOLEAN Requested) { return FALSE; }
VOID KdpScreenHoldOutput(BOOLEAN Hold) { }
VOID KdpScreenRelease(BOOLEAN Acquired) { }
PVOID KdbpRpnParseExpression(PCHAR Expression, PLONG Offset, PCHAR Message) { return Expression; }
BOOLEAN KdbpRpnEvaluateParsedExpression(PVOID Expression, PCONTEXT Context, PULONGLONG Value, PLONG Offset, PCHAR Message)
{
    HostFail("unexpected condition");
}

BOOLEAN KdbpRpnEvaluateExpression(PCHAR Expression, PCONTEXT Context, PULONGLONG Value, PLONG Offset, PCHAR Message)
{
    *Value = strtoull(Expression, NULL, 0);
    return TRUE;
}

KDB_STEP_HIT NTAPI KdbpArchTranslateStep(PEXCEPTION_RECORD64 Record, PCONTEXT Context) { return KdbStepNotHit; }
BOOLEAN NTAPI KdbpArchIsBreakInstruction(ULONG_PTR Address)
{
    UCHAR Byte;
    return !NT_SUCCESS(KdbpSafeReadMemory(&Byte, (PVOID)Address, 1)) || Byte == KD_BREAKPOINT_VALUE;
}

VOID KdbpCliMainLoop(BOOLEAN Step)
{
    Stops++;
    KdbpSetContinueType(kdContinue);
}

static KD_CONTINUE_TYPE Hit(ULONG CodeValue, ULONG_PTR Address)
{
    EXCEPTION_RECORD64 Record = {0};

    Record.ExceptionCode = CodeValue;
    Record.ExceptionAddress = Address;
    Record.NumberParameters = 1;
    Record.ExceptionInformation[0] = BREAKPOINT_BREAK;
    Trap.Rip = Address;
    return KdbEnterDebuggerException(&Record, UserMode, &Trap, TRUE);
}

static VOID Reset(VOID)
{
    RtlZeroMemory(&Trap, sizeof(Trap));
    Trap.SegCs = 3;
    OwnerPage = OtherPage = SHARED;
    FailWrite = FALSE;
    Select(&Owner);
    for (LONG Index = 0; Index < KDB_MAXIMUM_BREAKPOINT_COUNT; Index++)
        KdbpDeleteBreakPoint(Index, NULL);
    KdbReleaseBreakPointPages();
    if (Pins || HostObjectReferences)
        HostFail("reference leak");
    RtlZeroMemory(KdbpStepOvers, sizeof(KdbpStepOvers));
    RtlZeroMemory(KdbpRemovedBreakPoints, sizeof(KdbpRemovedBreakPoints));
    Code = 0x90;
    PrivateCode = 0x55;
    Stops = Messages = 0;
}

static VOID Set(VOID)
{
    LONG Number;

    Reset();
    HOST_CHECK(NT_SUCCESS(KdbpInsertBreakPoint(SITE, KdbBreakPointSoftware, 0, KdbAccessExec, NULL, FALSE, &Number)));
    HOST_CHECK(Number == 0 && Code == KD_BREAKPOINT_VALUE);
}

VOID NTAPI ObDereferenceObjectDeferDelete(PVOID Object)
{
    HOST_CHECK(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    HOST_CHECK(Object == &Owner || Object == &Other);
    HOST_CHECK(HostObjectReferences > 0);
    ObfDereferenceObject(Object);
}

static VOID TestClearFrozen(VOID)
{
    PCHAR Clear[] = {"bc", "0"};
    LONG Number;

    Reset();
    HostIrql = HIGH_LEVEL;
    HOST_CHECK(NT_SUCCESS(KdbpInsertBreakPoint(SITE, KdbBreakPointHardware, 1, KdbAccessExec, NULL, FALSE, &Number)));
    HOST_CHECK(Number == 0 && !Pins && HostObjectReferences == 1);
    Select(&Other);
    KdbpCmdBreakPointClear(2, Clear);
    HOST_CHECK(KdbpGetNextBreakPointNr(0) < 0 && !KdbIsUserBreakPointTrap(STATUS_BREAKPOINT));
    HOST_CHECK(HostObjectReferences == 1);
    HOST_CHECK(NT_SUCCESS(KdbpInsertBreakPoint(SITE, KdbBreakPointSoftware, 0, KdbAccessExec, NULL, FALSE, &Number)));
    HOST_CHECK(Number != 0 && Pins == 1 && HostObjectReferences == 2);
    HOST_CHECK(KdbpDeleteBreakPoint(Number, NULL));
    HostIrql = DISPATCH_LEVEL;
    KdbReleaseBreakPointPages();
    HOST_CHECK(Pins == 1 && HostObjectReferences == 2);
    HostIrql = APC_LEVEL;
    KdbReleaseBreakPointPages();
    HOST_CHECK(!Pins && !HostObjectReferences);
    HostIrql = PASSIVE_LEVEL;
    KdbReleaseBreakPointPages();
    HOST_CHECK(!Pins && !HostObjectReferences);
    Set();
}

static VOID TestDelete(VOID)
{
    Set();
    Select(&Other);
    OwnerPage = 0;
    HOST_CHECK(KdbpDeleteBreakPoint(0, NULL));
    KdbReleaseBreakPointPages();
    HOST_CHECK(Code == 0x90 && !HostObjectReferences);

    Set();
    OwnerPage = PRIVATE;
    HOST_CHECK(KdbpDeleteBreakPoint(0, NULL));
    HOST_CHECK(Code == 0x90 && PrivateCode == 0x55);

    Set();
    FailWrite = TRUE;
    HOST_CHECK(!KdbpDeleteBreakPoint(0, NULL));
    HOST_CHECK(KdbpGetNextBreakPointNr(0) == 0 && Messages && HostObjectReferences == 1);
    FailWrite = FALSE;
    Select(&Other);
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    HOST_CHECK(Code == 0x90 && Stops == 0 && KdbpGetNextBreakPointNr(0) < 0);

    Set();
    FailWrite = TRUE;
    HOST_CHECK(!KdbpDisableBreakPoint(0, NULL));
    HOST_CHECK(KdbpBreakPoints[0].Enabled && Messages && Code == KD_BREAKPOINT_VALUE);
    FailWrite = FALSE;
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    HOST_CHECK(!KdbpBreakPoints[0].Enabled && !Stops && Code == 0x90);
}

static VOID TestShared(VOID)
{
    Set();
    Select(&Other);
    HOST_CHECK(KdbpInsertBreakPoint(SITE, KdbBreakPointSoftware, 0, KdbAccessExec, NULL, FALSE, NULL) == STATUS_OBJECT_NAME_COLLISION);
    Set();
    Select(&Other);
    OwnerPage = 0;
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    HOST_CHECK(Code == 0x90 && (Trap.EFlags & EFLAGS_TF) && Trap.Rip == SITE);
    HOST_CHECK(!Stops && !KdbpBreakPoints[0].HitCount);
    HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE + 1) == kdContinue);
    HOST_CHECK(Code == KD_BREAKPOINT_VALUE && !(Trap.EFlags & EFLAGS_TF));
    HOST_CHECK(Hit(STATUS_BREAKPOINT, ALIAS) == kdContinue);
    HOST_CHECK(Trap.Rip == ALIAS && Code == 0x90 && !Stops);
    HOST_CHECK(Hit(STATUS_SINGLE_STEP, ALIAS + 1) == kdContinue);
    OwnerPage = SHARED;
    Select(&Owner);
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    HOST_CHECK(Stops == 1 && KdbpBreakPoints[0].HitCount == 1 && Code == 0x90);
    HOST_CHECK(KdbpDeleteBreakPoint(0, NULL));
    HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE + 1) == kdContinue);
    HOST_CHECK(Code == 0x90 && KdbpGetNextBreakPointNr(0) < 0);
    Select(&Other);
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue && Trap.Rip == SITE);

    Set();
    Select(&Other);
    OtherPage = PRIVATE;
    PrivateCode = KD_BREAKPOINT_VALUE;
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdHandleException);
    HOST_CHECK(!Stops && PrivateCode == KD_BREAKPOINT_VALUE && Code == KD_BREAKPOINT_VALUE);
    Select(&Owner);
    OwnerPage = PRIVATE;
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdHandleException);
    HOST_CHECK(!Stops && PrivateCode == KD_BREAKPOINT_VALUE);
}

static VOID TestStep(VOID)
{
    Set();
    FailWrite = TRUE;
    KdbpBeginStepOver(0, &Trap);
    HOST_CHECK(!KdbpBreakPointSteppedOver(0) && Messages && !(Trap.EFlags & EFLAGS_TF));
    FailWrite = FALSE;
    HOST_CHECK(KdbpDeleteBreakPoint(0, NULL));
    HOST_CHECK(Code == 0x90);

    Set();
    KdbpBeginStepOver(0, &Trap);
    HOST_CHECK(KdbpBreakPointSteppedOver(0) && Code == 0x90);
    FailWrite = TRUE;
    KdbpEndStepOver(KeGetCurrentThread());
    HOST_CHECK(!KdbpBreakPoints[0].Enabled && Messages && Code == 0x90);
    Code = 0x55;
    FailWrite = FALSE;
    HOST_CHECK(KdbpDeleteBreakPoint(0, NULL) && Code == 0x55);
}

BOOLEAN NTAPI KdEnterDebugger(PKTRAP_FRAME Frame, PKEXCEPTION_FRAME Exception) { return TRUE; }
BOOLEAN KiHasFreezeFailure(VOID) { return FALSE; }
VOID NTAPI KdExitDebugger(BOOLEAN Enable) { KdbReleaseBreakPointPages(); }
VOID MmDbgReleasePage(ULONG Frame)
{
    if (!Pins || (Frame != (SHARED >> PAGE_SHIFT) && Frame != (PRIVATE >> PAGE_SHIFT)))
        HostFail("unmatched page release");
    Pins--;
}

static VOID TestExit(VOID)
{
    Set();
    Select(&Other);
    OtherPage = PRIVATE;
    HOST_CHECK(NT_SUCCESS(KdbpInsertBreakPoint(SITE, KdbBreakPointSoftware, 0, KdbAccessExec, NULL, FALSE, NULL)));
    Select(&Owner);
    Owner.ProcessExiting = TRUE;
    KdbCurrentTrapFrame = NULL;
    KdbProcessExit(&Owner);
    HOST_CHECK(Code == 0x90 && PrivateCode == KD_BREAKPOINT_VALUE);
    HOST_CHECK(KdbpGetNextBreakPointNr(0) == 1 && HostObjectReferences == 1);
    HOST_CHECK(KdbpInsertBreakPoint(ALIAS, KdbBreakPointSoftware, 0, KdbAccessExec, NULL, FALSE, NULL) == STATUS_PROCESS_IS_TERMINATING);
    Owner.ProcessExiting = FALSE;
}

static VOID TestRetry(VOID)
{
    PCHAR Clear[] = {"bc", "*"};
    EXCEPTION_RECORD Record = {0};

    Set();
    Select(&Other);
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    Owner.ProcessExiting = TRUE;
    KdbCurrentTrapFrame = NULL;
    KdbProcessExit(&Owner);
    Owner.ProcessExiting = FALSE;
    HOST_CHECK(!HostObjectReferences && Code == 0x90 && !Pins);
    Record.ExceptionCode = STATUS_SINGLE_STEP;
    HOST_CHECK(KdIsThisAKdTrap(&Record, &Trap, UserMode));
    HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE + 1) == kdContinue);
    HOST_CHECK(!KdIsThisAKdTrap(&Record, &Trap, UserMode));
    HOST_CHECK(!(Trap.EFlags & EFLAGS_TF) && Code == 0x90);

    Set();
    Owner.ProcessExiting = TRUE;
    FailWrite = TRUE;
    KdbCurrentTrapFrame = NULL;
    KdbProcessExit(&Owner);
    HOST_CHECK(HostObjectReferences == 1 && Pins == 1 && Messages);
    FailWrite = FALSE;
    OwnerPage = 0;
    Select(&Other);
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    KdbReleaseBreakPointPages();
    HOST_CHECK(!HostObjectReferences && Code == 0x90 && !Stops);
    Owner.ProcessExiting = FALSE;

    Set();
    FailWrite = TRUE;
    KdbpBreakPointAction(2, Clear, 0);
    HOST_CHECK(HostObjectReferences == 1 && KdbpGetNextBreakPointNr(0) == 0 && Messages);
    FailWrite = FALSE;
    KdbpBreakPointAction(2, Clear, 0);
    KdbReleaseBreakPointPages();
    HOST_CHECK(!HostObjectReferences && KdbpGetNextBreakPointNr(0) < 0 && Code == 0x90);

    Set();
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    HOST_CHECK(KdbLastBreakPointNr == 0 && Stops == 1);
    HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE + 1) == kdContinue);
    KdbBreakRequestThread = KeGetCurrentThread();
    OtherPage = PRIVATE;
    Select(&Other);
    HOST_CHECK(Hit(STATUS_BREAKPOINT, SITE) == kdContinue);
    HOST_CHECK(Stops == 2 && KdbLastBreakPointNr < 0);

    Reset();
    Code = KD_BREAKPOINT_VALUE;
    HOST_CHECK(KdbpInsertBreakPoint(SITE, KdbBreakPointSoftware, 0, KdbAccessExec, NULL, FALSE, NULL) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(Code == KD_BREAKPOINT_VALUE && !HostObjectReferences);

    Reset();
    OwnerPage = 0;
    HOST_CHECK(!NT_SUCCESS(KdbpInsertBreakPoint(SITE, KdbBreakPointSoftware, 0, KdbAccessExec, NULL, FALSE, NULL)));
    HOST_CHECK(!Pins && !HostObjectReferences && KdbpGetNextBreakPointNr(0) < 0);
}

static VOID TestCopy(VOID)
{
    static UCHAR Source[PAGE_SIZE], Copy[PAGE_SIZE];
    EXCEPTION_RECORD Record = {0};

    Set();
    Source[1] = Code;
    Source[2] = KD_BREAKPOINT_VALUE;
    KdbCopyUserPage(Copy, Source, SHARED >> PAGE_SHIFT);
    HOST_CHECK(Copy[1] == 0x90 && Copy[2] == KD_BREAKPOINT_VALUE && Code == KD_BREAKPOINT_VALUE);
    KdbCopyUserPage(Copy, Source, PRIVATE >> PAGE_SHIFT);
    HOST_CHECK(Copy[1] == KD_BREAKPOINT_VALUE);
    Record.ExceptionCode = STATUS_BREAKPOINT;
    Record.ExceptionAddress = (PVOID)SITE;
    Record.NumberParameters = 1;
    Record.ExceptionInformation[0] = BREAKPOINT_BREAK;
    HOST_CHECK(KdIsThisAKdTrap(&Record, &Trap, UserMode));
    Record.ExceptionCode = STATUS_SINGLE_STEP;
    HOST_CHECK(KdIsThisAKdTrap(&Record, &Trap, UserMode));
    Record.ExceptionCode = STATUS_ACCESS_VIOLATION;
    HOST_CHECK(!KdIsThisAKdTrap(&Record, &Trap, UserMode));
    HOST_CHECK(KdbpDisableBreakPoint(0, NULL));
    KdbCopyUserPage(Copy, Source, SHARED >> PAGE_SHIFT);
    HOST_CHECK(Copy[1] == KD_BREAKPOINT_VALUE);
    HOST_CHECK(KdbpDeleteBreakPoint(0, NULL));
    HostIrql = HIGH_LEVEL;
    KdbReleaseBreakPointPages();
    HOST_CHECK(Pins == 1);
    HostIrql = PASSIVE_LEVEL;
    KdbReleaseBreakPointPages();
    HOST_CHECK(!Pins);
}

static VOID TestExecute(VOID)
{
    PCHAR Args[] = {"bpm", "x", "0x401001", "1"};
    PKSPECIAL_REGISTERS Registers = &KeGetCurrentPrcb()->ProcessorState.SpecialRegisters;

    for (ULONG Count = 3; Count <= 4; Count++)
    {
        Reset();
        KdbpCmdBreakPointMemory(Count, Args);
        HOST_CHECK(KdbpBreakPoints[0].Data.Hw.Size == 1);
        HOST_CHECK(KdbpBreakPoints[0].Process == &Owner);
        HOST_CHECK(Registers->KernelDr0 == SITE && (Registers->KernelDr7 & 0xF0003) == 1);
        HOST_CHECK(!Trap.Dr0 && !Trap.Dr7);
        Trap.Dr0 = Trap.Dr7 = 0;
        Registers->KernelDr6 = 1;
        HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE) == kdContinue);
        HOST_CHECK(Stops == 1 && KdbpBreakPoints[0].HitCount == 1);
        HOST_CHECK(!Trap.Dr0 && !Trap.Dr7);
        HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE + 1) == kdContinue);
        HOST_CHECK(!(Trap.EFlags & EFLAGS_TF) && (Registers->KernelDr7 & 1));
        Select(&Other);
        Registers->KernelDr6 = 1;
        HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE) == kdContinue);
        HOST_CHECK(Stops == 1 && KdbpBreakPoints[0].HitCount == 1);
        HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE + 1) == kdContinue);
        Select(&Owner);
        Trap.Dr0 = SITE;
        Trap.Dr6 = Trap.Dr7 = 1;
        HOST_CHECK(Hit(STATUS_SINGLE_STEP, SITE) == kdHandleException);
        HOST_CHECK(Trap.Dr6 == 1 && Stops == 1);
        Owner.ProcessExiting = TRUE;
        KdbCurrentTrapFrame = NULL;
        KdbProcessExit(&Owner);
        Owner.ProcessExiting = FALSE;
        HOST_CHECK(!(Registers->KernelDr7 & 1) && KdbpGetNextBreakPointNr(0) < 0);
    }
}

int main(void)
{
    KiProcessorBlock[0] = KeGetCurrentPrcb();
    TestClearFrozen();
    TestDelete();
    TestShared();
    TestStep();
    TestExit();
    TestRetry();
    TestCopy();
    TestExecute();
    Reset();
    return HOST_CHECK_DONE();
}
