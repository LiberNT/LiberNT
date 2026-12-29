/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     An alert by thread ID sent while the scheduler defers or honours a preemption is kept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/schedule.c"
#include <hostrt.h>
#include <signal.h>
#include <sys/mman.h>

#define PAGE 0x4000
#define THREAD_BYTES (2 * PAGE)
#define FLAGS_END ((FIELD_OFFSET(KTHREAD, ThreadFlags) + sizeof(LONG) + 15) & ~15)

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS };
KAFFINITY KiHeteroPerformanceSet[KE_MAXIMUM_GROUPS];
ULONG KiProcessorSetWords = 1;
ULONG KeProcessorCount = 1;
ULONG KiCyclesPerClockQuantum;
volatile KSYSTEM_TIME KeTickCount;
BOOLEAN SmpDbgEnabled;

VOID FASTCALL KiGetNonParkedProcessorSet(KAFFINITY *NonParkedSet) { KiCopyProcessorSet(NonParkedSet, KeActiveProcessors.Bitmap); }
VOID FASTCALL KiHeteroPreferredProcessorSet(PKTHREAD Thread, KAFFINITY *ProcessorSet) { (void)Thread; (void)ProcessorSet; }
VOID FASTCALL KiCheckProcessorUnpark(PKTHREAD Thread) { (void)Thread; }
BOOLEAN FASTCALL KiIsDpcThreadBusy(PKPRCB Prcb, PKTHREAD Thread) { (void)Prcb; (void)Thread; return FALSE; }
BOOLEAN FASTCALL KiShouldVacateProcessor(PKTHREAD Thread, PKPRCB Prcb) { (void)Thread; (void)Prcb; return FALSE; }
BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD CurrentThread) { (void)WaitIrql; (void)CurrentThread; return FALSE; }

static KIPCR Pcr;
static KTHREAD Idle, Waker;
static PUCHAR Pages;
static PKTHREAD Thread;
static volatile sig_atomic_t Alerts;
static volatile sig_atomic_t StoreByte;

static VOID AllowHere(PKTHREAD Target)
{
#ifdef KTHREAD_AFFINITY_EX
    KiAttachThreadAffinity(Target, calloc(1, sizeof(KI_THREAD_AFFINITY)));
#endif
    KiClearProcessorSet(KiThreadAffinity(Target));
    KiAddProcessorToSet(KiThreadAffinity(Target), 0);
}

/* Only the start of the thread, up to its flags, is read-only: another processor alerts the thread just before the store,
   with the same operation as KeAlertThreadByThreadId */
static BOOLEAN AlertBeforeStore(PVOID Address)
{
    ULONG_PTR Offset = (ULONG_PTR)Address - (ULONG_PTR)&Thread->ThreadFlags;

    if (Offset >= sizeof(Thread->ThreadFlags) || Alerts != 0)
        return FALSE;
    if (mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) != 0)
        return FALSE;
    StoreByte = (sig_atomic_t)Offset;
    Alerts++;
    InterlockedBitTestAndSet((PLONG)&Thread->ThreadFlags, KTHREAD_ALERTED_BY_THREAD_ID_BIT);
    return TRUE;
}

static VOID CheckAlertKept(const char *What)
{
    HOST_CHECK_MSG(Alerts == 1, "%s: %d alerts sent", What, (int)Alerts);
    if (Alerts == 1)
        printf("%s: store to ThreadFlags byte %d\n", What, (int)StoreByte);
    HOST_CHECK_MSG(Thread->AlertedByThreadId == 1, "%s: the alert was lost, flags %#x", What, Thread->ThreadFlags);
    HOST_CHECK_MSG(Thread->EnableStackSwap == 1, "%s: flags %#x", What, Thread->ThreadFlags);
}

/* A byte store to the preemption flags must trigger the same hook even on
   hosts where the scheduler uses a wider read-modify-write. */
static VOID CheckByteStore(void)
{
    volatile UCHAR *Byte = (volatile UCHAR *)&Thread->ThreadFlags + 1;
    UCHAR Saved = *Byte;

    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
    *Byte = Saved;
    CheckAlertKept("byte store");
    HOST_CHECK(StoreByte == 1 && *Byte == Saved);
    Thread->AlertedByThreadId = 0;
    Alerts = 0;
}

int main(void)
{
    PKPRCB Prcb = &Pcr.Prcb;
    ULONG Level;

    Pages = mmap(NULL, THREAD_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED && sizeof(*Thread) <= THREAD_BYTES - PAGE);
    Thread = (PKTHREAD)(Pages + PAGE - FLAGS_END);
    Pcr.Self = (PKPCR)&Pcr;
    Pcr.CurrentPrcb = Prcb;
    for (Level = 0; Level < MAXIMUM_PRIORITY; Level++)
        InitializeListHead(&Prcb->DispatcherReadyListHead[Level]);
    Prcb->IdleThread = &Idle;
    Prcb->CurrentThread = Thread;
    KiProcessorBlock[0] = Prcb;
    KiAddProcessorToSet(KeActiveProcessors.Bitmap, 0);
    KeNumberProcessors = 1;
    HostUseProcessorBlock(&Pcr);
    HostIrql = DISPATCH_LEVEL;

    Thread->Header.Type = ThreadObject;
    Thread->State = Running;
    Thread->Priority = 8;
    Thread->BasePriority = 8;
    Thread->QuantumTarget = ~0ULL;
    Thread->DeferPreemption = TRUE;
    Thread->EnableStackSwap = TRUE;
    AllowHere(Thread);
    Waker.State = DeferredReady;
    Waker.Priority = 10;
    Waker.BasePriority = 10;
    AllowHere(&Waker);

    HostFaultHook = AlertBeforeStore;
    CheckByteStore();
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
    KiDeferredReadyThread(&Waker);
    CheckAlertKept("preemption deferred");
    HOST_CHECK(Thread->QueueDeferPreemption == 1 && Thread->DeferPreemption == 1);
    HOST_CHECK(Prcb->NextThread == NULL && Waker.State == Ready);

    Thread->AlertedByThreadId = 0;
    Alerts = 0;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
    KiQuantumEnd();
    CheckAlertKept("deferred preemption honoured");
    HOST_CHECK(Thread->QueueDeferPreemption == 0 && Thread->DeferPreemption == 0);
    HOST_CHECK(Prcb->CurrentThread == &Waker && Waker.State == Running);

    return HOST_CHECK_DONE();
}
