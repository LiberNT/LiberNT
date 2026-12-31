/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AMD64 freeze marks, signals, waits for and thaws the same processors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ke/amd64/freeze.c"
#include <hostrt.h>
#include <setjmp.h>

#define CPUS 3

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
ULONG KeProcessorCount;
ULONG KiProcessorSetWords = 1;
KAFFINITY_EX KeActiveProcessors;
BOOLEAN KiRelaxedTiming;
BOOLEAN KdEnteredDebugger;
static VOID NTAPI Halted(VOID);
#pragma push_macro("HalHaltSystem")
#undef HalHaltSystem
HAL_PRIVATE_DISPATCH HalPrivateDispatchTable = { .HalHaltSystem = Halted };
#pragma pop_macro("HalHaltSystem")

static KPRCB OtherCpus[CPUS - 1];
static PKPRCB Cpus[CPUS];
static KAFFINITY Signalled, InHandler;
static ULONG Yields;
static sigjmp_buf Stuck;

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

VOID NTAPI KiSaveProcessorControlState(PKPROCESSOR_STATE ProcessorState) { (void)ProcessorState; }
VOID NTAPI KiRestoreProcessorControlState(PKPROCESSOR_STATE ProcessorState) { (void)ProcessorState; }

/* The watchdog never fires here: the clock does not move */
LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Counter;

    if (PerformanceFrequency)
        PerformanceFrequency->QuadPart = 10000000;
    Counter.QuadPart = 1;
    return Counter;
}

/* An active processor answers the freeze NMI at once */
VOID FASTCALL (KiIpiSendProcessor)(ULONG Number, ULONG IpiRequest)
{
    ULONG i;

    HOST_CHECK(IpiRequest == IPI_FREEZE);
    HOST_CHECK_MSG(!(Signalled & AFFINITY_MASK(Number)), "processor %u was signalled twice", Number);
    Signalled |= AFFINITY_MASK(Number);
    for (i = 0; i < CPUS; i++)
    {
        if (Cpus[i]->Number == Number && (KeActiveProcessors.Bitmap[0] & AFFINITY_MASK(i)) &&
            Cpus[i]->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE)
        {
            Cpus[i]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
            InHandler |= AFFINITY_MASK(i);
        }
    }
}

/* A frozen processor that is thawed goes back to running; one that never took the freeze is not looking */
void _mm_pause(void)
{
    ULONG i;

    if (++Yields > 100000)
        siglongjmp(Stuck, 1);
    for (i = 0; i < CPUS; i++)
    {
        if ((InHandler & AFFINITY_MASK(i)) && Cpus[i]->IpiFrozen == IPI_FROZEN_STATE_THAW)
        {
            Cpus[i]->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
            InHandler &= ~AFFINITY_MASK(i);
        }
    }
}

static VOID Reset(KAFFINITY Active, ULONG Published)
{
    ULONG i;

    RtlZeroMemory(KiProcessorBlock, sizeof(KiProcessorBlock));
    for (i = 0; i < CPUS; i++)
    {
        Cpus[i]->Number = i;
        Cpus[i]->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
        if (i < Published)
            KiProcessorBlock[i] = Cpus[i];
    }
    KeProcessorCount = CPUS;
    RtlZeroMemory(&KeActiveProcessors, sizeof(KeActiveProcessors));
    KeActiveProcessors.Count = 1;
    KeActiveProcessors.Size = 1;
    KeActiveProcessors.Bitmap[0] = Active;
    KiFreezeOwner = NULL;
    Signalled = InHandler = 0;
    Yields = 0;
}

static VOID FreezeAndThaw(PCSTR Name, KAFFINITY Expected)
{
    ULONG i;

    if (sigsetjmp(Stuck, 0))
    {
        HOST_CHECK_MSG(FALSE, "%s: the freeze waited for a processor it never signalled", Name);
        return;
    }
    KxFreezeExecution();
    HOST_CHECK_MSG(KiFreezeOwner == Cpus[0] && Signalled == Expected, "%s: signalled %#llx", Name, (unsigned long long)Signalled);
    for (i = 1; i < CPUS; i++)
        HOST_CHECK_MSG(Cpus[i]->IpiFrozen == ((Expected & AFFINITY_MASK(i)) ? IPI_FROZEN_STATE_FROZEN : IPI_FROZEN_STATE_RUNNING),
                       "%s: processor %u is in state %u", Name, i, (ULONG)Cpus[i]->IpiFrozen);

    if (sigsetjmp(Stuck, 0))
    {
        HOST_CHECK_MSG(FALSE, "%s: the thaw waited for a processor that was never frozen", Name);
        return;
    }
    KxThawExecution();
    HOST_CHECK(KiFreezeOwner == NULL);
    for (i = 0; i < CPUS; i++)
        HOST_CHECK_MSG(Cpus[i]->IpiFrozen == IPI_FROZEN_STATE_RUNNING, "%s: processor %u did not resume", Name, i);
}

int main(void)
{
    Cpus[0] = KeGetCurrentPrcb();
    Cpus[1] = &OtherCpus[0];
    Cpus[2] = &OtherCpus[1];

    Reset(7, 3);
    FreezeAndThaw("all active", 6);
    Reset(3, 3);
    FreezeAndThaw("counted, not active yet", 2);
    Reset(3, 2);
    FreezeAndThaw("counted, not published yet", 2);
    return HOST_CHECK_DONE();
}
