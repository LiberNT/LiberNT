/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AMD64 freeze waits end in the watchdog stop, or in a return for the processor that owns the stop
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "ntos/ke/amd64/freeze.c"
#include <hostrt.h>
#include <setjmp.h>

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
ULONG KeProcessorCount;
ULONG KiProcessorSetWords = 1;
KAFFINITY_EX KeActiveProcessors;
BOOLEAN KiRelaxedTiming;
BOOLEAN KdEnteredDebugger;
volatile PKPRCB KdpPortOwnerPrcb;
static VOID NTAPI Halted(VOID);
#pragma push_macro("HalHaltSystem")
#undef HalHaltSystem
HAL_PRIVATE_DISPATCH HalPrivateDispatchTable = { .HalHaltSystem = Halted };
#pragma pop_macro("HalHaltSystem")

static KPRCB OtherCpus[2];
static PKPRCB Cpus[3];
static BOOLEAN Failure, CrashOwner, TargetCrashOwner, LaterCrashOwner;
static ULONG Mode, Yields, ExitReason;
static LONG64 Clock;
static KAFFINITY Signalled;
static sigjmp_buf Exit;

static VOID NTAPI Halted(VOID)
{
    ExitReason = 2;
    siglongjmp(Exit, 1);
}

BOOLEAN KiHasFreezeFailure(VOID) { return Failure; }
VOID KiSetFreezeFailure(VOID) { Failure = TRUE; }

BOOLEAN KiIsBugCheckEntryOwner(PKPRCB Prcb)
{
    return Prcb == Cpus[0] ? CrashOwner : Prcb == Cpus[1] ? TargetCrashOwner : LaterCrashOwner;
}

/* Every reading is one tick later; the tenth is where a late answer lands */
LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Result;

    PerformanceFrequency->QuadPart = 1;
    Result.QuadPart = Clock++;
    if (Result.QuadPart == 10)
    {
        if (Mode == 6)
            Cpus[1]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
        if (Mode == 7)
            Cpus[1]->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
        if (Mode == 8)
            KiFreezeActiveSetOwner = NULL;
        if (Mode == 9)
            KiFreezeOwner = NULL;
    }
    return Result;
}

VOID NTAPI KeBugCheckEx(ULONG BugCheckCode, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HOST_CHECK_MSG(BugCheckCode == IPI_WATCHDOG_TIMEOUT && P1 == 1 && P2 - P3 >= KI_FREEZE_WAIT_SECONDS && P4 == 0,
                   "stop %#x (%#llx, %#llx, %#llx, %#llx)", BugCheckCode, (unsigned long long)P1, (unsigned long long)P2,
                   (unsigned long long)P3, (unsigned long long)P4);
    HOST_CHECK_MSG(Failure, "the watchdog stop came before the freeze failure was set");
    ExitReason = 1;
    siglongjmp(Exit, 1);
}

KCONTINUE_STATUS NTAPI KdReportProcessorChange(VOID) { return ContinueSuccess; }
VOID MiAmd64ProcessTlbRequest(ULONG Source) { (void)Source; }

VOID NTAPI KiSaveProcessorState(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame)
{
    (void)TrapFrame; (void)ExceptionFrame;
    HOST_CHECK_MSG(FALSE, "a processor saved its state");
}

VOID NTAPI KiRestoreProcessorState(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame)
{
    (void)TrapFrame; (void)ExceptionFrame;
    HOST_CHECK_MSG(FALSE, "a processor restored its state");
}

VOID NTAPI KiSaveProcessorControlState(PKPROCESSOR_STATE ProcessorState) { (void)ProcessorState; }
VOID NTAPI KiRestoreProcessorControlState(PKPROCESSOR_STATE ProcessorState) { (void)ProcessorState; }

/* No MWAIT here: frozen processors spin */
VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction)
{
    (void)Function; (void)SubFunction;
    RtlZeroMemory(CpuInfo, 4 * sizeof(int));
}

VOID __cpuid(int CpuInfo[4], int Function) { __cpuidex(CpuInfo, Function, 0); }

/* A processor that owns the stop never disables its interrupts to freeze */
VOID _disable(VOID)
{
    HOST_CHECK_MSG(FALSE, "a deferred freeze went past its checks");
}

VOID FASTCALL (KiIpiSendProcessor)(ULONG Number, ULONG IpiRequest)
{
    HOST_CHECK_MSG((Number == 1 || (Mode == 12 && Number == 2)) && IpiRequest == IPI_FREEZE, "IPI %u to processor %u", IpiRequest, Number);
    HOST_CHECK_MSG(!(Signalled & AFFINITY_MASK(Number)), "processor %u signalled twice", Number);
    Signalled |= AFFINITY_MASK(Number);
    if (Number == 1 && Mode != 10 && Mode != 12)
        Cpus[1]->IpiFrozen = (Mode == 9) ? IPI_FROZEN_STATE_FROZEN : IPI_FROZEN_STATE_SAVING;
}

void _mm_pause(void)
{
    Yields++;
    if (Yields >= 1000)
    {
        HOST_CHECK_MSG(FALSE, "mode %u spun %u times", Mode, Yields);
        ExitReason = 3;
        siglongjmp(Exit, 1);
    }
    if (Mode == 4 && Yields == 25)
        Cpus[1]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
    if (Mode == 5 && Yields == 3)
        Failure = TRUE;
    if (Mode == 11 && Yields == 2)
        Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_TARGET_FREEZE;
    if (Mode == 11 && Yields == 5)
        Failure = TRUE;
}

static VOID Reset(VOID)
{
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        Cpus[i]->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
        Cpus[i]->Number = 0;
        Cpus[i]->SetMember = 0;
    }
    Cpus[0]->SetMember = 1;
    Cpus[1]->SetMember = 2;
    Cpus[1]->Number = 1;
    KiFreezeOwner = KiFreezeActiveSetOwner = NULL;
    KiFreezeEpoch = 0;
    Clock = 0;
    Yields = ExitReason = 0;
    KiRelaxedTiming = KdEnteredDebugger = Failure = CrashOwner = TargetCrashOwner = LaterCrashOwner = FALSE;
    Mode = 0;
    KeProcessorCount = 2;
    KeActiveProcessors.Bitmap[0] = 3;
    Signalled = 0;
}

#define RUN(Call) do { if (!sigsetjmp(Exit, 0)) { Call; } } while (0)

int main(void)
{
    KTRAP_FRAME TrapFrame;
    KEXCEPTION_FRAME ExceptionFrame;

    Cpus[0] = KeGetCurrentPrcb();
    Cpus[1] = &OtherCpus[0];
    Cpus[2] = &OtherCpus[1];
    KiProcessorBlock[0] = Cpus[0];
    KiProcessorBlock[1] = Cpus[1];
    KiProcessorBlock[2] = Cpus[2];
    KeActiveProcessors.Size = 1;
    KeActiveProcessors.Count = 1;

    /* A target that never finishes saving its state: the watchdog stops the machine */
    Reset();
    RUN(KxFreezeExecution(); HOST_CHECK_MSG(FALSE, "freeze returned"));
    HOST_CHECK(ExitReason == 1 && KiFreezeOwner == Cpus[0] && Cpus[1]->IpiFrozen == IPI_FROZEN_STATE_SAVING);

    /* The same, on the processor that owns the stop: it returns instead */
    Reset();
    CrashOwner = TRUE;
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && Failure && KiFreezeOwner == Cpus[0] && Cpus[1]->IpiFrozen == IPI_FROZEN_STATE_SAVING);

    /* A frozen processor that never resumes */
    Reset();
    KiFreezeOwner = Cpus[0];
    Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE;
    Cpus[1]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
    RUN(KxThawExecution(); HOST_CHECK_MSG(FALSE, "thaw returned"));
    HOST_CHECK(ExitReason == 1 && KiFreezeOwner == Cpus[0] && Cpus[1]->IpiFrozen == IPI_FROZEN_STATE_THAW);

    /* An owner that never lets go */
    Reset();
    KiFreezeOwner = Cpus[1];
    RUN(KxFreezeExecution(); HOST_CHECK_MSG(FALSE, "owner wait returned"));
    HOST_CHECK(ExitReason == 1 && KiFreezeOwner == Cpus[1]);

    /* An active set owner that never lets go */
    Reset();
    KiFreezeActiveSetOwner = Cpus[1];
    RUN(KxFreezeExecution(); HOST_CHECK_MSG(FALSE, "active-set wait returned"));
    HOST_CHECK(ExitReason == 1 && KiFreezeActiveSetOwner == Cpus[1]);

    /* Relaxed timing never fires the watchdog */
    Reset();
    Mode = 4;
    KiRelaxedTiming = TRUE;
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && !Failure && Yields == 25 && Cpus[1]->IpiFrozen == IPI_FROZEN_STATE_FROZEN);

    /* A failure set elsewhere: the stop owner returns, anyone else halts */
    Reset();
    Mode = 5;
    CrashOwner = TRUE;
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && Failure && Yields == 3 && KiFreezeOwner == Cpus[0]);
    Reset();
    Mode = 5;
    RUN(KxFreezeExecution(); HOST_CHECK_MSG(FALSE, "failed freeze returned"));
    HOST_CHECK(ExitReason == 2 && KiFreezeOwner == Cpus[0]);

    /* A frozen processor after a failure: the stop owner returns, anyone else halts */
    Reset();
    Failure = CrashOwner = TRUE;
    Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
    RUN(KiFreezeWaitForThaw(Cpus[0]));
    HOST_CHECK(ExitReason == 0 && Cpus[0]->IpiFrozen == IPI_FROZEN_STATE_FROZEN);
    Reset();
    Failure = TRUE;
    Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
    RUN(KiFreezeWaitForThaw(Cpus[0]); HOST_CHECK_MSG(FALSE, "failed frozen processor returned"));
    HOST_CHECK(ExitReason == 2);

    /* The stop owner takes no freeze request */
    Reset();
    CrashOwner = TRUE;
    Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_TARGET_FREEZE;
    HOST_CHECK(KiProcessorFreezeHandler(&TrapFrame, &ExceptionFrame));
    RUN(KiFreezeIfRequested());
    HOST_CHECK(ExitReason == 0 && Cpus[0]->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE);

    /* Answers that land at the last reading before the watchdog are taken */
    Reset();
    Mode = 6;
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && !Failure && Cpus[1]->IpiFrozen == IPI_FROZEN_STATE_FROZEN);
    Reset();
    Mode = 7;
    KiFreezeOwner = Cpus[0];
    Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE;
    Cpus[1]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
    RUN(KxThawExecution());
    HOST_CHECK(ExitReason == 0 && !Failure && KiFreezeOwner == NULL);
    Reset();
    Mode = 8;
    KiFreezeActiveSetOwner = Cpus[1];
    Cpus[1]->SetMember = 0;
    KeActiveProcessors.Bitmap[0] = 1;
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && !Failure && KiFreezeOwner == Cpus[0]);
    KeActiveProcessors.Bitmap[0] = 3;
    Reset();
    Mode = 9;
    KiFreezeOwner = Cpus[1];
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && !Failure && KiFreezeOwner == Cpus[0]);

    /* A target that owns the stop never freezes: the owner gives up before the watchdog */
    Reset();
    Mode = 10;
    TargetCrashOwner = TRUE;
    RUN(KxFreezeExecution(); HOST_CHECK_MSG(FALSE, "freeze of the stop owner returned"));
    HOST_CHECK(ExitReason == 2 && Failure && Clock < 10 && Cpus[1]->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE);

    /* A stop owner waiting for another freeze owner returns once the failure is set */
    Reset();
    Mode = 11;
    KiFreezeOwner = Cpus[1];
    CrashOwner = TRUE;
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && Failure && Clock < 10 && KiFreezeOwner == Cpus[1] && Cpus[0]->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE);
    Reset();
    Mode = 11;
    KiFreezeOwner = Cpus[1];
    CrashOwner = TRUE;
    KiRelaxedTiming = TRUE;
    RUN(KxFreezeExecution());
    HOST_CHECK(ExitReason == 0 && Failure && Yields == 5 && KiFreezeOwner == Cpus[1] && Cpus[0]->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE);

    /* A later target that owns the stop ends the wait for an earlier silent one */
    Reset();
    Mode = 12;
    KeProcessorCount = 3;
    KeActiveProcessors.Bitmap[0] = 7;
    Cpus[2]->SetMember = 4;
    Cpus[2]->Number = 2;
    LaterCrashOwner = TRUE;
    RUN(KxFreezeExecution(); HOST_CHECK_MSG(FALSE, "freeze behind a silent target returned"));
    HOST_CHECK(ExitReason == 2 && Failure && Clock < 10 && Cpus[1]->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE &&
               Cpus[2]->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE);
    return HOST_CHECK_DONE();
}
