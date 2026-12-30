/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A miscellaneous flag of a thread is kept while another one changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/apcobj.c"
#include "ntos/ke/syncobj.c"
#include <hostrt.h>
#include <sys/mman.h>

#define PAGE 0x1000
#define THREAD_BYTES (4 * PAGE)
#define FLAGS_END ((FIELD_OFFSET(KTHREAD, MiscFlags) + sizeof(LONG) + 15) & ~15)
#define OTHER_FLAG 0x20000000

ULONG KeProcessorCount = 1;
PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];

static KIPCR Pcr;
static PUCHAR Pages;
static PKTHREAD Thread;
static ULONG Changes;

/* Only the start of the thread, up to these flags, is read-only: another processor sets a flag just before the store */
static BOOLEAN ChangeBeforeStore(PVOID Address)
{
    if (Address != (PVOID)&Thread->MiscFlags || Changes != 0)
        return FALSE;
    if (mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) != 0)
        return FALSE;
    Changes++;
    InterlockedOr((PLONG)&Thread->MiscFlags, OTHER_FLAG);
    return TRUE;
}

static VOID Arm(ULONG Flags)
{
    HostFaultHook = NULL;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) == 0);
    Thread->MiscFlags = Flags;
    Changes = 0;
    HostFaultHook = ChangeBeforeStore;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
}

static VOID CheckKept(PCSTR What)
{
    HOST_CHECK_MSG(Changes == 1, "%s: %u changes from the other processor", What, Changes);
    HOST_CHECK_MSG(((ULONG)Thread->MiscFlags & OTHER_FLAG) != 0, "%s: the other flag was lost, flags %#x", What, Thread->MiscFlags);
}

int main(void)
{
    KEVENT Event;

    Pages = mmap(NULL, THREAD_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED && sizeof(*Thread) <= THREAD_BYTES - PAGE);
    Thread = (PKTHREAD)(Pages + PAGE - FLAGS_END);
    Pcr.Self = (PKPCR)&Pcr;
    Pcr.CurrentPrcb = &Pcr.Prcb;
    Pcr.Prcb.CurrentThread = Thread;
    KiProcessorBlock[0] = &Pcr.Prcb;
    HostUseProcessorBlock(&Pcr);

    Arm(1UL << 14);
    HOST_CHECK(Thread->ApcQueueable == 1);
    HOST_CHECK(KeDisableThreadApcQueueing(Thread) == TRUE);
    CheckKept("APC queueing disabled");
    HOST_CHECK(Thread->ApcQueueable == 0);
    HOST_CHECK(KeDisableThreadApcQueueing(Thread) == FALSE);

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Arm(0);
    HOST_CHECK(KeSetEvent(&Event, IO_NO_INCREMENT, TRUE) == 0);
    CheckKept("wait announced");
    HOST_CHECK(Thread->WaitNext == 1 && Thread->WaitIrql == PASSIVE_LEVEL);
    KeLowerIrql(PASSIVE_LEVEL);

#if KI_THREAD_HANDOFF_USES_RUNNING
    HostIrql = DISPATCH_LEVEL;
    Thread->State = DeferredReady;
    Thread->Running = TRUE;
    Arm(0);
    HOST_CHECK(KiDeferReadyWhileLeavingProcessor(Thread) == TRUE);
    CheckKept("thread readied while it leaves its processor");
    HOST_CHECK(Thread->ReadyTransition == 1);
#endif

    return HOST_CHECK_DONE();
}
