/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The debugger moves between frozen AMD64 processors and always has one that serves it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/amd64/freeze.c"
#include <hostrt.h>
#include <setjmp.h>

#define CPUS 3

enum { Owner, Frozen, Outside };

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
ULONG KeProcessorCount = CPUS;
ULONG KiProcessorSetWords = 1;
KAFFINITY_EX KeActiveProcessors;
BOOLEAN KiRelaxedTiming;
BOOLEAN KdEnteredDebugger;
volatile PKPRCB KdpPortOwnerPrcb;

static KIPCR Pcr[CPUS];
static ULONG Current, Reports, Yields, TlbLooks;
static KCONTINUE_STATUS Last;
static BOOLEAN BackAtOnce, OwnerReselected;
static sigjmp_buf Stuck;

static VOID Play(ULONG Cpu)
{
    Current = Cpu;
    HostUseProcessorBlock(&Pcr[Cpu]);
}

/* Each spin lets the other processors act: the owner thaws the machine when the debugger is done with it */
void _mm_pause(void)
{
    if (++Yields > 1000)
        siglongjmp(Stuck, 1);
    if (Current == Frozen && KiProcessorBlock[Owner]->IpiFrozen == IPI_FROZEN_STATE_THAW)
        KiProcessorBlock[Frozen]->IpiFrozen = IPI_FROZEN_STATE_THAW;
    if (Current == Owner && OwnerReselected)
        InterlockedOr((PLONG)&KiProcessorBlock[Owner]->IpiFrozen, IPI_FROZEN_FLAG_ACTIVE);
}

/* The first report ends in a switch to the owner, and the debugger can be back before that report has returned */
KCONTINUE_STATUS NTAPI KdReportProcessorChange(VOID)
{
    PKPRCB OwnerPrcb = KiProcessorBlock[Owner];
    KCONTINUE_STATUS Status;

    HOST_CHECK(Current == Frozen);
    if (++Reports > 1 || !BackAtOnce)
        return Last;

    Status = KxSwitchKdProcessor(Owner);
    HOST_CHECK(Status == ContinueNextProcessor);
    HOST_CHECK(OwnerPrcb->IpiFrozen == (IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE));
    InterlockedAnd((PLONG)&OwnerPrcb->IpiFrozen, ~IPI_FROZEN_FLAG_ACTIVE);
    InterlockedOr((PLONG)&KiProcessorBlock[Frozen]->IpiFrozen, IPI_FROZEN_FLAG_ACTIVE);
    return Status;
}

VOID MiAmd64ProcessTlbRequest(ULONG Source) { TlbLooks++; }
BOOLEAN KiHasFreezeFailure(VOID) { return FALSE; }
VOID KiSetFreezeFailure(VOID) { HOST_CHECK_MSG(FALSE, "a freeze failed"); }
BOOLEAN KiIsBugCheckEntryOwner(PKPRCB Prcb) { return FALSE; }
VOID NTAPI KiSaveProcessorControlState(PKPROCESSOR_STATE ProcessorState) { }
VOID NTAPI KiRestoreProcessorControlState(PKPROCESSOR_STATE ProcessorState) { }
VOID __cpuid(int CpuInfo[4], int Function) { RtlZeroMemory(CpuInfo, 4 * sizeof(int)); }

static VOID Reset(ULONG OwnerState, ULONG FrozenState)
{
    KiFreezeOwner = KiProcessorBlock[Owner];
    KiProcessorBlock[Owner]->IpiFrozen = OwnerState;
    KiProcessorBlock[Frozen]->IpiFrozen = FrozenState;
    KiProcessorBlock[Outside]->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
    Reports = Yields = TlbLooks = 0;
    BackAtOnce = OwnerReselected = FALSE;
}

/* The frozen processor has the debugger and ends the stop, or gives the debugger away and gets it back first */
static VOID ServeWhileFrozen(PCSTR Name, KCONTINUE_STATUS Status, BOOLEAN Back, ULONG Expected)
{
    Reset(IPI_FROZEN_STATE_OWNER, IPI_FROZEN_STATE_FROZEN | IPI_FROZEN_FLAG_ACTIVE);
    Last = Status;
    BackAtOnce = Back;
    Play(Frozen);
    if (sigsetjmp(Stuck, 1) == 0)
        KiFreezeWaitForThaw(KiProcessorBlock[Frozen]);
    HOST_CHECK_MSG(Yields <= 1000, "%s: no processor serves the debugger after %u reports", Name, Reports);
    HOST_CHECK_MSG(Reports == Expected, "%s: %u reports", Name, Reports);
    HOST_CHECK_MSG(KiProcessorBlock[Owner]->IpiFrozen == IPI_FROZEN_STATE_THAW, "%s: owner %#x", Name, KiProcessorBlock[Owner]->IpiFrozen);
}

static VOID Refuse(PCSTR Name, ULONG Index)
{
    Reset(IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE, IPI_FROZEN_STATE_FROZEN);
    Play(Owner);
    if (sigsetjmp(Stuck, 1) == 0)
        HOST_CHECK_MSG(KxSwitchKdProcessor(Index) == ContinueProcessorReselected, "%s", Name);
    HOST_CHECK_MSG(Yields <= 1000, "%s: no processor serves the debugger", Name);
    HOST_CHECK_MSG(KiProcessorBlock[Owner]->IpiFrozen == (IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE), "%s: owner %#x", Name, KiProcessorBlock[Owner]->IpiFrozen);
    HOST_CHECK_MSG(KiProcessorBlock[Outside]->IpiFrozen == IPI_FROZEN_STATE_RUNNING, "%s: running processor %#x", Name, KiProcessorBlock[Outside]->IpiFrozen);
}

int main(void)
{
    ULONG i;

    for (i = 0; i < CPUS; i++)
    {
        Pcr[i].Self = (PKPCR)&Pcr[i];
        Pcr[i].CurrentPrcb = &Pcr[i].Prcb;
        Pcr[i].Prcb.Number = i;
        KiProcessorBlock[i] = &Pcr[i].Prcb;
    }

    ServeWhileFrozen("continued", ContinueSuccess, FALSE, 1);
    ServeWhileFrozen("continued, not handled", ContinueError, FALSE, 1);
    ServeWhileFrozen("back at once", ContinueSuccess, TRUE, 2);

    /* The owner waits for its turn and still answers the processor that has the debugger */
    Reset(IPI_FROZEN_STATE_OWNER | IPI_FROZEN_FLAG_ACTIVE, IPI_FROZEN_STATE_FROZEN);
    OwnerReselected = TRUE;
    Play(Owner);
    HOST_CHECK(KxSwitchKdProcessor(Frozen) == ContinueProcessorReselected);
    HOST_CHECK(KiProcessorBlock[Frozen]->IpiFrozen == (IPI_FROZEN_STATE_FROZEN | IPI_FROZEN_FLAG_ACTIVE));
    HOST_CHECK_MSG(TlbLooks != 0, "the owner answers no TLB request while it waits");

    Refuse("the same processor", Owner);
    Refuse("a processor that is not frozen", Outside);

    return HOST_CHECK_DONE();
}
