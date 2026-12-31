/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A processor holding or waiting out a freeze runs with its hardware breakpoints disarmed, and resumes with the debugger's
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/amd64/freeze.c"
#include <hostrt.h>
#include <setjmp.h>

#define CPUS 2
#define DR7_ENABLE_BITS 0xFFULL
#define DR7_WATCH_WRITE_0 (0x1ULL | (0xDULL << 16))
#define DR7_WATCH_WRITE_1 (0x4ULL | (0xDULL << 20))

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

static KPRCB OtherCpu;
static PKPRCB Cpus[CPUS];
static ULONG Yields;
static ULONG64 Watched[2];
static ULONG64 DebuggerDr7;
static sigjmp_buf Stuck;
static BOOLEAN DebuggerThaws;
static ULONG64 Dr7WhileHeld;
static BOOLEAN Held;

static VOID NTAPI Halted(VOID)
{
    HOST_CHECK_MSG(FALSE, "a processor halted");
    siglongjmp(Stuck, 2);
}

BOOLEAN KiHasFreezeFailure(VOID) { return FALSE; }
BOOLEAN KiIsBugCheckEntryOwner(PKPRCB Prcb) { (void)Prcb; return FALSE; }

VOID KiSetFreezeFailure(VOID)
{
    HOST_CHECK_MSG(FALSE, "a freeze failed");
}

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Counter;

    if (PerformanceFrequency)
        PerformanceFrequency->QuadPart = 10000000;
    Counter.QuadPart = 1;
    return Counter;
}

KCONTINUE_STATUS NTAPI KdReportProcessorChange(VOID) { return ContinueSuccess; }
VOID MiAmd64ProcessTlbRequest(ULONG Source) { (void)Source; }

/* No MWAIT here: frozen processors spin */
VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction)
{
    (void)Function; (void)SubFunction;
    RtlZeroMemory(CpuInfo, 4 * sizeof(int));
}

VOID __cpuid(int CpuInfo[4], int Function) { __cpuidex(CpuInfo, Function, 0); }

/* The processor's debug registers as the saved state keeps them: saving disarms them, restoring loads what is saved */
VOID NTAPI KiSaveProcessorControlState(PKPROCESSOR_STATE ProcessorState)
{
    ProcessorState->SpecialRegisters.KernelDr0 = __readdr(0);
    ProcessorState->SpecialRegisters.KernelDr1 = __readdr(1);
    ProcessorState->SpecialRegisters.KernelDr2 = __readdr(2);
    ProcessorState->SpecialRegisters.KernelDr3 = __readdr(3);
    ProcessorState->SpecialRegisters.KernelDr6 = __readdr(6);
    ProcessorState->SpecialRegisters.KernelDr7 = __readdr(7);
    __writedr(7, 0);
}

VOID NTAPI KiRestoreProcessorControlState(PKPROCESSOR_STATE ProcessorState)
{
    __writedr(0, ProcessorState->SpecialRegisters.KernelDr0);
    __writedr(1, ProcessorState->SpecialRegisters.KernelDr1);
    __writedr(2, ProcessorState->SpecialRegisters.KernelDr2);
    __writedr(3, ProcessorState->SpecialRegisters.KernelDr3);
    __writedr(6, ProcessorState->SpecialRegisters.KernelDr6);
    __writedr(7, ProcessorState->SpecialRegisters.KernelDr7);
}

/* The other processor answers the freeze NMI at once */
VOID FASTCALL (KiIpiSendProcessor)(ULONG Number, ULONG IpiRequest)
{
    HOST_CHECK(IpiRequest == IPI_FREEZE);
    HOST_CHECK(Number == 1);
    if (OtherCpu.IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE)
        OtherCpu.IpiFrozen = IPI_FROZEN_STATE_FROZEN;
}

/*
 * A thawed processor goes back to running. While this processor waits out a freeze it does not own, the debugger, which
 * holds the machine, changes the breakpoints it is to resume with and lets it go.
 */
void _mm_pause(void)
{
    if (++Yields > 100000)
        siglongjmp(Stuck, 1);

    if (OtherCpu.IpiFrozen == IPI_FROZEN_STATE_THAW)
        OtherCpu.IpiFrozen = IPI_FROZEN_STATE_RUNNING;

    if (DebuggerThaws && Cpus[0]->IpiFrozen == IPI_FROZEN_STATE_FROZEN)
    {
        Held = TRUE;
        Dr7WhileHeld = __readdr(7);
        Cpus[0]->ProcessorState.SpecialRegisters.KernelDr1 = (ULONG64)(ULONG_PTR)&Watched[1];
        Cpus[0]->ProcessorState.SpecialRegisters.KernelDr7 = DebuggerDr7;
        Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_THAW;
    }
}

static VOID Reset(VOID)
{
    ULONG i;

    RtlZeroMemory(KiProcessorBlock, sizeof(KiProcessorBlock));
    for (i = 0; i < CPUS; i++)
    {
        RtlZeroMemory(&Cpus[i]->ProcessorState, sizeof(Cpus[i]->ProcessorState));
        Cpus[i]->Number = i;
        Cpus[i]->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
        KiProcessorBlock[i] = Cpus[i];
    }
    KeProcessorCount = CPUS;
    RtlZeroMemory(&KeActiveProcessors, sizeof(KeActiveProcessors));
    KeActiveProcessors.Count = 1;
    KeActiveProcessors.Size = 1;
    KeActiveProcessors.Bitmap[0] = 3;
    KiFreezeOwner = NULL;
    KdpPortOwnerPrcb = NULL;
    Yields = 0;
    DebuggerThaws = FALSE;
    Held = FALSE;
    Dr7WhileHeld = 0;
    for (i = 0; i < 8; i++)
        __writedr(i, 0);
}

static VOID Arm(VOID)
{
    __writedr(0, (ULONG64)(ULONG_PTR)&Watched[0]);
    __writedr(7, DR7_WATCH_WRITE_0);
}

/* The processor that stops the machine: the debugger's own code and the stop's run with nothing armed */
static VOID OwnerFreeze(VOID)
{
    PKSPECIAL_REGISTERS Saved = &Cpus[0]->ProcessorState.SpecialRegisters;

    Reset();
    Arm();

    if (sigsetjmp(Stuck, 0))
    {
        HOST_CHECK_MSG(FALSE, "the freeze never completed");
        return;
    }
    KxFreezeExecution();

    HOST_CHECK(KiFreezeOwner == Cpus[0]);
    HOST_CHECK_MSG((__readdr(7) & DR7_ENABLE_BITS) == 0, "the owner holds the machine with DR7 %#llx armed",
                   (unsigned long long)__readdr(7));
    HOST_CHECK_MSG(Saved->KernelDr7 == DR7_WATCH_WRITE_0, "the saved DR7 is %#llx", (unsigned long long)Saved->KernelDr7);
    HOST_CHECK(Saved->KernelDr0 == (ULONG64)(ULONG_PTR)&Watched[0]);

    /* A nested freeze of the owner keeps what the first one saved */
    __writedr(7, DR7_WATCH_WRITE_0);
    KxFreezeExecution();
    HOST_CHECK_MSG(Saved->KernelDr7 == DR7_WATCH_WRITE_0, "a nested freeze saved DR7 %#llx over the first",
                   (unsigned long long)Saved->KernelDr7);

    /* The debugger answers the stop with the breakpoints the machine is to run with */
    Saved->KernelDr1 = (ULONG64)(ULONG_PTR)&Watched[1];
    Saved->KernelDr7 = DR7_WATCH_WRITE_0 | DR7_WATCH_WRITE_1;

    if (sigsetjmp(Stuck, 0))
    {
        HOST_CHECK_MSG(FALSE, "the thaw never completed");
        return;
    }
    KxThawExecution();

    HOST_CHECK(KiFreezeOwner == NULL);
    HOST_CHECK(OtherCpu.IpiFrozen == IPI_FROZEN_STATE_RUNNING);
    HOST_CHECK_MSG(__readdr(7) == (DR7_WATCH_WRITE_0 | DR7_WATCH_WRITE_1), "the owner resumes with DR7 %#llx",
                   (unsigned long long)__readdr(7));
    HOST_CHECK(__readdr(0) == (ULONG64)(ULONG_PTR)&Watched[0]);
    HOST_CHECK(__readdr(1) == (ULONG64)(ULONG_PTR)&Watched[1]);
}

/* A processor that answers a freeze late, from the debug link's release, waits with nothing armed and resumes with the debugger's */
static VOID DeferredFreeze(VOID)
{
    Reset();
    Arm();
    KiFreezeOwner = Cpus[1];
    Cpus[0]->IpiFrozen = IPI_FROZEN_STATE_TARGET_FREEZE;
    DebuggerThaws = TRUE;
    DebuggerDr7 = DR7_WATCH_WRITE_1;

    if (sigsetjmp(Stuck, 0))
    {
        HOST_CHECK_MSG(FALSE, "the deferred freeze never ended");
        return;
    }
    KiFreezeIfRequested();

    HOST_CHECK_MSG(Held, "the deferred freeze did not wait");
    HOST_CHECK_MSG((Dr7WhileHeld & DR7_ENABLE_BITS) == 0, "the frozen processor waited with DR7 %#llx armed",
                   (unsigned long long)Dr7WhileHeld);
    HOST_CHECK(Cpus[0]->IpiFrozen == IPI_FROZEN_STATE_RUNNING);
    HOST_CHECK_MSG(__readdr(7) == DR7_WATCH_WRITE_1, "the processor resumes with DR7 %#llx", (unsigned long long)__readdr(7));
    HOST_CHECK(__readdr(1) == (ULONG64)(ULONG_PTR)&Watched[1]);
}

int main(void)
{
    Cpus[0] = KeGetCurrentPrcb();
    Cpus[1] = &OtherCpu;

    OwnerFreeze();
    DeferredFreeze();
    return HOST_CHECK_DONE();
}
