/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     After a failed freeze only the owner of the stop goes on, without the debugger and without a thaw
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "ntos/ke/freezecpu.c"
#include "ntos/ke/crash.c"
#include "ntos/kd64/kdenable.c"
#include "ntos/kd64/kdexception.c"
#include <hostrt.h>
#include <setjmp.h>

BOOLEAN KdEnteredDebugger;
BOOLEAN KdDebuggerEnabled;
BOOLEAN KdIgnoreUmExceptions;
BOOLEAN KdAutoEnableOnEvent;
BOOLEAN KdpReportedFirstChance;
BOOLEAN KdpPrintDeferred;
KPROCESSOR_MODE KdpReportedMode;
PKEVENT KdpTimeSlipEvent = (PKEVENT)&KdpTimeSlipEvent;
KDPC KdpTimeSlipDpc;
LARGE_INTEGER KdTimerStart, KdTimerStop, KdTimerDifference;
static VOID NTAPI Halt(VOID);
#pragma push_macro("HalHaltSystem")
#undef HalHaltSystem
HAL_PRIVATE_DISPATCH HalPrivateDispatchTable = { .HalHaltSystem = Halt };
#pragma pop_macro("HalHaltSystem")

static KIPCR Pcr[2];
static KTHREAD Threads[2];
static ULONG Halts, Freezes, Thaws, PortLocks, PortUnlocks, Reports, TimeSlips, DisplayRestores;
static BOOLEAN SimulateFailure, FailWhileReporting, ReportHandled;
static sigjmp_buf Halted;

static VOID NTAPI Halt(VOID)
{
    Halts++;
    siglongjmp(Halted, 1);
}

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Counter;

    (void)PerformanceFrequency;
    Counter.QuadPart = 0;
    return Counter;
}

/* The freeze of the other processors is where a freeze fails */
VOID NTAPI KxFreezeExecution(VOID)
{
    Freezes++;
    if (SimulateFailure)
        KiSetFreezeFailure();
}

VOID NTAPI KxThawExecution(VOID) { Thaws++; }
BOOLEAN NTAPI KxIsFreezeOwner(PKPRCB Prcb) { (void)Prcb; return FALSE; }
/* The display goes back only with every processor running and the port let go */
VOID NTAPI InbvRestoreDriverDisplay(VOID)
{
    HOST_CHECK(Thaws == 1 && PortUnlocks == 1 && !KdEnteredDebugger);
    DisplayRestores++;
}

/* A page a breakpoint kept is given back only once the locks of the frozen processors can move again */
VOID KdbReleaseBreakPointPages(VOID) { HOST_CHECK(Thaws == 1 && PortUnlocks == 1); }
BOOLEAN KdbIsUserBreakPointTrap(NTSTATUS Code) { (void)Code; return FALSE; }

VOID KiFreezeInterruptTime(VOID) { }
VOID KiThawInterruptTime(VOID) { }
VOID NTAPI KdpPortLock(VOID) { PortLocks++; }
VOID NTAPI KdpPortUnlock(VOID) { PortUnlocks++; }
BOOLEAN NTAPI KdpShowPrintLog(VOID) { return FALSE; }
VOID NTAPI KdSetOwedBreakpoints(VOID) { }

BOOLEAN NTAPI KdpReportExceptionStateChange(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT Context, BOOLEAN SecondChanceException)
{
    (void)ExceptionRecord; (void)Context; (void)SecondChanceException;
    Reports++;
    if (FailWhileReporting)
        KiSetFreezeFailure();
    return ReportHandled;
}

BOOLEAN NTAPI KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    (void)SystemArgument1; (void)SystemArgument2;
    HOST_CHECK(Dpc == &KdpTimeSlipDpc);
    TimeSlips++;
    return TRUE;
}

static VOID Reset(ULONG Cpu, BOOLEAN Failed)
{
    HostUseProcessorBlock(&Pcr[Cpu]);
    HostIrql = PASSIVE_LEVEL;
    KiFreezeFailure = Failed;
    KeBugCheckOwner = &Threads[0];
    KiFreezeDepth = KiFreezeFlag = 0;
    KiFreezeHolder = NULL;
    KdEnteredDebugger = FALSE;
    KdDebuggerEnabled = TRUE;
    Halts = Freezes = Thaws = PortLocks = PortUnlocks = Reports = TimeSlips = DisplayRestores = 0;
    SimulateFailure = FailWhileReporting = ReportHandled = FALSE;
}

int main(void)
{
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Pcr[i].Self = (PVOID)&Pcr[i];
        Pcr[i].CurrentPrcb = &Pcr[i].Prcb;
        Pcr[i].Prcb.Number = i;
        Pcr[i].Prcb.CurrentThread = &Threads[i];
    }

    /* owner */
    Reset(0, FALSE);
    HOST_CHECK(KiIsBugCheckEntryOwner(&Pcr[0].Prcb) && !KiIsBugCheckEntryOwner(&Pcr[1].Prcb));
    KeBugCheckOwner = NULL;
    HOST_CHECK(!KiIsBugCheckEntryOwner(&Pcr[0].Prcb) && !KiIsBugCheckEntryOwner(&Pcr[1].Prcb));
    KiSetFreezeFailure();
    HOST_CHECK(KiHasFreezeFailure());

    /* Once a freeze has failed, a processor that does not own the stop halts where it is */
    Reset(1, TRUE);
    if (sigsetjmp(Halted, 0) == 0)
    {
        (void)KdEnterDebugger(NULL, NULL);
        HOST_CHECK_MSG(FALSE, "entered the debugger");
    }
    HOST_CHECK(Halts == 1 && Freezes == 0 && PortLocks == 0);
    Reset(1, TRUE);
    if (sigsetjmp(Halted, 0) == 0)
    {
        KdExitDebugger(TRUE);
        HOST_CHECK_MSG(FALSE, "left the debugger");
    }
    HOST_CHECK(Halts == 1 && Thaws == 0 && PortUnlocks == 0);
    Reset(1, TRUE);
    if (sigsetjmp(Halted, 0) == 0)
    {
        KeThawExecution(TRUE);
        HOST_CHECK_MSG(FALSE, "thawed");
    }
    HOST_CHECK(Halts == 1 && Thaws == 0);

    /* The owner of the stop goes on, without the debugger and without letting anything go */
    Reset(0, TRUE);
    HOST_CHECK(KdEnterDebugger(NULL, NULL) == FALSE);
    HOST_CHECK(Halts == 0 && Freezes == 0 && PortLocks == 0 && !KdEnteredDebugger);
    KdExitDebugger(FALSE);
    HOST_CHECK(Thaws == 0 && PortUnlocks == 0 && DisplayRestores == 0);
    Reset(0, TRUE);
    KeThawExecution(TRUE);
    HOST_CHECK(Halts == 0 && Thaws == 0);

    /* Its breakpoints go to the handlers of the stop: claiming one without moving past it would run it for ever */
    Reset(0, TRUE);
    HOST_CHECK(KdpReport(NULL, NULL, NULL, NULL, KernelMode, FALSE) == FALSE);
    HOST_CHECK(Reports == 0 && Freezes == 0 && PortLocks == 0 && TimeSlips == 0);

    /* A freeze that fails on the way in leaves the port alone */
    Reset(0, FALSE);
    SimulateFailure = TRUE;
    HOST_CHECK(KdEnterDebugger(NULL, NULL) == TRUE);
    HOST_CHECK(Freezes == 1 && KiHasFreezeFailure() && PortLocks == 0 && !KdEnteredDebugger);
    Reset(0, FALSE);
    SimulateFailure = TRUE;
    HOST_CHECK(KdpReport(NULL, NULL, NULL, NULL, KernelMode, FALSE) == FALSE);
    HOST_CHECK(Freezes == 1 && Reports == 0 && PortLocks == 0 && TimeSlips == 0);

    /* A freeze that fails while the owner of the stop reports: nothing is let go, no time slip is told, and the answer counts */
    Reset(0, FALSE);
    FailWhileReporting = ReportHandled = TRUE;
    HOST_CHECK(KdpReport(NULL, NULL, NULL, NULL, KernelMode, FALSE) == TRUE);
    Reset(0, FALSE);
    FailWhileReporting = TRUE;
    HOST_CHECK(KdpReport(NULL, NULL, NULL, NULL, KernelMode, FALSE) == FALSE);
    HOST_CHECK_MSG(Freezes == 1 && Reports == 1 && PortLocks == 1 && PortUnlocks == 0 && Thaws == 0 && TimeSlips == 0,
                   "%u reports, %u/%u port, %u thaws, %u time slips", Reports, PortLocks, PortUnlocks, Thaws, TimeSlips);

    /* Without a failure nothing changes */
    Reset(0, FALSE);
    HOST_CHECK(KdpReport(NULL, NULL, NULL, NULL, KernelMode, FALSE) == FALSE);
    HOST_CHECK_MSG(Freezes == 1 && Reports == 1 && PortLocks == 1 && PortUnlocks == 1 && Thaws == 1 && TimeSlips == 1,
                   "%u freezes, %u reports, %u/%u port, %u thaws, %u time slips", Freezes, Reports, PortLocks, PortUnlocks, Thaws, TimeSlips);
    HOST_CHECK_MSG(DisplayRestores == 1, "going on gave the display back %u times", DisplayRestores);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return HOST_CHECK_DONE();
}
