/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A processor that is frozen while it waits for the machine does not count that time as waiting
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Two processors run the real freeze and thaw code in turn and hand over in their spin waits. A third one
 * leaves the freeze last, so the waiting processor looks at its clock while the machine is still held.
 */

#include "ntos/ke/amd64/freeze.c"
#include <hostrt.h>
#include <ucontext.h>

#define STOP_SECONDS (10 * KI_FREEZE_WAIT_SECONDS)

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
ULONG KeProcessorCount = 3;
ULONG KiProcessorSetWords = 1;
KAFFINITY_EX KeActiveProcessors;
BOOLEAN KiRelaxedTiming;
BOOLEAN KdEnteredDebugger;
volatile PKPRCB KdpPortOwnerPrcb;

enum { Holder, Waiter, Late };

static KIPCR Pcr[3];
static ucontext_t Contexts[2], Done;
static char Stacks[2][256 * 1024];
static ULONG Current, Spins, LateSpins, WaiterFreezes;
static LONG64 Clock;
static BOOLEAN WaiterEnded;

static VOID Play(ULONG Cpu)
{
    ULONG Self = Current;

    Current = Cpu;
    HostUseProcessorBlock(&Pcr[Cpu]);
    swapcontext(&Contexts[Self], &Contexts[Cpu]);
}

void _mm_pause(void)
{
    PKPRCB LatePrcb = KiProcessorBlock[Late];

    if (++Spins == 1000)
    {
        HOST_CHECK_MSG(FALSE, "the processors wait for each other");
        setcontext(&Done);
    }
    if (LatePrcb->IpiFrozen == IPI_FROZEN_STATE_THAW && ++LateSpins == 10)
        LatePrcb->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
    Play(Current == Holder ? Waiter : Holder);
}

VOID FASTCALL (KiIpiSendProcessor)(ULONG Number, ULONG IpiRequest)
{
    HOST_CHECK(IpiRequest == IPI_FREEZE);
    if (Number == Late)
        KiProcessorBlock[Late]->IpiFrozen = IPI_FROZEN_STATE_FROZEN;
}

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Result;

    PerformanceFrequency->QuadPart = 1000;
    Result.QuadPart = Clock++;
    return Result;
}

VOID NTAPI KeBugCheckEx(ULONG BugCheckCode, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HOST_CHECK_MSG(FALSE, "processor %u stops the machine with %#x after %llu s", Current, BugCheckCode,
                   (unsigned long long)((P2 - P3) / P1));
    setcontext(&Done);
    abort();
}

BOOLEAN KiHasFreezeFailure(VOID) { return FALSE; }
VOID KiSetFreezeFailure(VOID) { }
BOOLEAN KiIsBugCheckEntryOwner(PKPRCB Prcb) { return FALSE; }
VOID MiAmd64ProcessTlbRequest(ULONG Source) { }
unsigned __int64 __readeflags(void) { return 0; }
VOID _disable(VOID) { }
VOID _enable(VOID) { }

/* No MWAIT here: frozen processors spin */
VOID __cpuid(int CpuInfo[4], int Function)
{
    RtlZeroMemory(CpuInfo, 4 * sizeof(int));
}

VOID NTAPI KiSaveProcessorControlState(PKPROCESSOR_STATE ProcessorState)
{
    if (Current == Waiter && KiFreezeOwner == KiProcessorBlock[Holder])
        WaiterFreezes++;
}

VOID NTAPI KiRestoreProcessorControlState(PKPROCESSOR_STATE ProcessorState) { }

/* The first debugger stop: somebody reads the screen before the machine goes on */
static VOID Hold(VOID)
{
    KxFreezeExecution();
    HOST_CHECK(KiFreezeOwner == KiProcessorBlock[Holder]);
    HOST_CHECK(KiProcessorBlock[Waiter]->IpiFrozen == IPI_FROZEN_STATE_FROZEN);
    KdEnteredDebugger = TRUE;
    Clock += STOP_SECONDS * 1000;
    KdEnteredDebugger = FALSE;
    KxThawExecution();
    Play(Waiter);
}

/* The second one comes while the first holds the machine, and gets it afterwards */
static VOID Wait(VOID)
{
    PKPRCB Prcb = KiProcessorBlock[Waiter];

    HOST_CHECK(KiFreezeOwner == KiProcessorBlock[Holder] && Prcb->IpiFrozen == IPI_FROZEN_STATE_TARGET_FREEZE);
    KeActiveProcessors.Bitmap[0] = AFFINITY_MASK(Waiter);
    KxFreezeExecution();
    HOST_CHECK(KiFreezeOwner == Prcb);
    WaiterEnded = TRUE;
}

int main(void)
{
    volatile BOOLEAN Started = FALSE;
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        Pcr[i].CurrentPrcb = &Pcr[i].Prcb;
        KiProcessorBlock[i] = &Pcr[i].Prcb;
        KiProcessorBlock[i]->Number = i;
        KiProcessorBlock[i]->SetMember = AFFINITY_MASK(i);
        KiProcessorBlock[i]->IpiFrozen = IPI_FROZEN_STATE_RUNNING;
    }
    KeActiveProcessors.Size = 1;
    KeActiveProcessors.Count = 1;
    KeActiveProcessors.Bitmap[0] = 7;

    for (i = 0; i < 2; i++)
    {
        getcontext(&Contexts[i]);
        Contexts[i].uc_stack.ss_sp = Stacks[i];
        Contexts[i].uc_stack.ss_size = sizeof(Stacks[i]);
        Contexts[i].uc_link = &Done;
        makecontext(&Contexts[i], i == Holder ? Hold : Wait, 0);
    }

    getcontext(&Done);
    if (!Started)
    {
        Started = TRUE;
        Current = Holder;
        HostUseProcessorBlock(&Pcr[Holder]);
        setcontext(&Contexts[Holder]);
    }

    HOST_CHECK_MSG(WaiterFreezes == 1, "the waiting processor was frozen %u times", WaiterFreezes);
    HOST_CHECK_MSG(LateSpins >= 10, "the third processor did not leave the freeze last");
    HOST_CHECK_MSG(WaiterEnded, "the second stop never gets the machine");
    return HOST_CHECK_DONE();
}
