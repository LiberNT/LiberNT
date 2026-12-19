#include <debug.h>
#include <lwip/sys.h>
#include <lwip/tcpip.h>

#include "lwip_glue.h"

static LIST_ENTRY ThreadListHead;
static KSPIN_LOCK ThreadListLock;
static KSPIN_LOCK GlobalLock;
static ULONG GlobalLockOwner = MAXULONG;
static KIRQL GlobalLockIrql;
static ULONG GlobalLockLevel = 0;

KEVENT TerminationEvent;
NPAGED_LOOKASIDE_LIST QueueEntryLookasideList;
static NPAGED_LOOKASIDE_LIST MessageContainerLookasideList;

static LARGE_INTEGER StartSystemTime;
static ULONGLONG StartTick;

typedef struct _thread_t
{
    HANDLE Handle;
    void (* ThreadFunction)(void *arg);
    void *ThreadContext;
    LIST_ENTRY ListEntry;
} *thread_t;

u32_t sys_now(void)
{
    return (u32_t)(KeQueryInterruptTime() / 10000);
}

LONGLONG
LibSysNowToSystemTime(u32_t Tick)
{
    ULONGLONG Now = KeQueryInterruptTime() / 10000;
    ULONGLONG Then = Now - (u32_t)((u32_t)Now - Tick);

    return StartSystemTime.QuadPart + (LONGLONG)(Then - StartTick) * 10000;
}

void
sys_arch_protect(sys_prot_t *lev)
{
    ULONG Processor;
    KIRQL OldIrql;

    /* lwIP nests this protection and takes it up to DISPATCH_LEVEL, so it is a spin lock the holding processor re-enters */
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Processor = KeGetCurrentProcessorNumberEx(NULL);
    if (*(volatile ULONG *)&GlobalLockOwner != Processor)
    {
        KeAcquireSpinLockAtDpcLevel(&GlobalLock);
        ASSERT(GlobalLockLevel == 0);
        ASSERT(GlobalLockOwner == MAXULONG);
        GlobalLockOwner = Processor;
        GlobalLockIrql = OldIrql;
    }
    else
    {
        ASSERT(OldIrql == DISPATCH_LEVEL);
        ASSERT(GlobalLockLevel > 0);
    }
    *lev = ++GlobalLockLevel;
}

void
sys_arch_unprotect(sys_prot_t lev)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(GlobalLockOwner == KeGetCurrentProcessorNumberEx(NULL));
    ASSERT(GlobalLockLevel > 0);
    ASSERT(lev == GlobalLockLevel);
    if (--GlobalLockLevel == 0)
    {
        KIRQL OldIrql = GlobalLockIrql;

        GlobalLockOwner = MAXULONG;
        KeReleaseSpinLock(&GlobalLock, OldIrql);
    }
}

err_t
sys_sem_new(sys_sem_t *sem, u8_t count)
{
    ASSERT(count == 0 || count == 1);

    /* It seems lwIP uses the semaphore implementation as either a completion event or a lock
     * so I optimize for this case by using a synchronization event and setting its initial state
     * to signalled for a lock and non-signalled for a completion event */

    KeInitializeEvent(&sem->Event, SynchronizationEvent, count);

    sem->Valid = 1;

    return ERR_OK;
}

int sys_sem_valid(sys_sem_t *sem)
{
    return sem->Valid;
}

void sys_sem_set_invalid(sys_sem_t *sem)
{
    sem->Valid = 0;
}

void
sys_sem_free(sys_sem_t* sem)
{
    /* No op (allocated in stack) */

    sys_sem_set_invalid(sem);
}

void
sys_sem_signal(sys_sem_t* sem)
{
    KeSetEvent(&sem->Event, IO_NO_INCREMENT, FALSE);
}

u32_t
sys_arch_sem_wait(sys_sem_t* sem, u32_t timeout)
{
    LARGE_INTEGER LargeTimeout, PreWaitTime, PostWaitTime;
    UINT64 TimeDiff;
    NTSTATUS Status;
    PVOID WaitObjects[] = {&sem->Event, &TerminationEvent};

    LargeTimeout.QuadPart = Int32x32To64(timeout, -10000);

    PreWaitTime.QuadPart = KeQueryInterruptTime();

    Status = KeWaitForMultipleObjects(2,
                                      WaitObjects,
                                      WaitAny,
                                      Executive,
                                      KernelMode,
                                      FALSE,
                                      timeout != 0 ? &LargeTimeout : NULL,
                                      NULL);
    if (Status == STATUS_WAIT_0)
    {
        PostWaitTime.QuadPart = KeQueryInterruptTime();
        TimeDiff = PostWaitTime.QuadPart - PreWaitTime.QuadPart;
        TimeDiff /= 10000;

        return TimeDiff;
    }
    else if (Status == STATUS_WAIT_1)
    {
        /* DON'T remove ourselves from the thread list! */
        PsTerminateSystemThread(STATUS_SUCCESS);

        /* We should never get here! */
        ASSERT(FALSE);

        return 0;
    }

    return SYS_ARCH_TIMEOUT;
}

err_t
sys_mbox_new(sys_mbox_t *mbox, int size)
{
    KeInitializeSpinLock(&mbox->Lock);

    InitializeListHead(&mbox->ListHead);

    KeInitializeSemaphore(&mbox->Semaphore, 0, MAXLONG);

    mbox->Valid = 1;

    return ERR_OK;
}

int sys_mbox_valid(sys_mbox_t *mbox)
{
    return mbox->Valid;
}

void sys_mbox_set_invalid(sys_mbox_t *mbox)
{
    mbox->Valid = 0;
}

void
sys_mbox_free(sys_mbox_t *mbox)
{
    ASSERT(IsListEmpty(&mbox->ListHead));

    sys_mbox_set_invalid(mbox);
}

static
BOOLEAN
sys_mbox_enqueue(sys_mbox_t *mbox, void *msg)
{
    PLWIP_MESSAGE_CONTAINER Container;

    Container = ExAllocateFromNPagedLookasideList(&MessageContainerLookasideList);
    if (!Container)
        return FALSE;

    Container->Message = msg;

    ExInterlockedInsertTailList(&mbox->ListHead,
                                &Container->ListEntry,
                                &mbox->Lock);

    KeReleaseSemaphore(&mbox->Semaphore, IO_NO_INCREMENT, 1, FALSE);
    return TRUE;
}

void
sys_mbox_post(sys_mbox_t *mbox, void *msg)
{
    BOOLEAN Posted;

    Posted = sys_mbox_enqueue(mbox, msg);
    /* FIXME: lwIP gives a post no way to fail, so a container allocation failure loses the message */
    ASSERT(Posted);
}

u32_t
sys_arch_mbox_fetch(sys_mbox_t *mbox, void **msg, u32_t timeout)
{
    LARGE_INTEGER LargeTimeout, PreWaitTime, PostWaitTime;
    UINT64 TimeDiff;
    NTSTATUS Status;
    PVOID Message;
    PLWIP_MESSAGE_CONTAINER Container;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    PVOID WaitObjects[] = {&mbox->Semaphore, &TerminationEvent};

    LargeTimeout.QuadPart = Int32x32To64(timeout, -10000);

    PreWaitTime.QuadPart = KeQueryInterruptTime();

    Status = KeWaitForMultipleObjects(2,
                                      WaitObjects,
                                      WaitAny,
                                      Executive,
                                      KernelMode,
                                      FALSE,
                                      timeout != 0 ? &LargeTimeout : NULL,
                                      NULL);

    if (Status == STATUS_WAIT_0)
    {
        KeAcquireSpinLock(&mbox->Lock, &OldIrql);
        ASSERT(!IsListEmpty(&mbox->ListHead));
        Entry = RemoveHeadList(&mbox->ListHead);
        KeReleaseSpinLock(&mbox->Lock, OldIrql);

        Container = CONTAINING_RECORD(Entry, LWIP_MESSAGE_CONTAINER, ListEntry);
        Message = Container->Message;
        ExFreeToNPagedLookasideList(&MessageContainerLookasideList, Container);

        if (msg)
            *msg = Message;

        PostWaitTime.QuadPart = KeQueryInterruptTime();
        TimeDiff = PostWaitTime.QuadPart - PreWaitTime.QuadPart;
        TimeDiff /= 10000;

        return TimeDiff;
    }
    else if (Status == STATUS_WAIT_1)
    {
        /* DON'T remove ourselves from the thread list! */
        PsTerminateSystemThread(STATUS_SUCCESS);

        /* We should never get here! */
        ASSERT(FALSE);

        return 0;
    }

    return SYS_ARCH_TIMEOUT;
}

u32_t
sys_arch_mbox_tryfetch(sys_mbox_t *mbox, void **msg)
{
    if (sys_arch_mbox_fetch(mbox, msg, 1) != SYS_ARCH_TIMEOUT)
        return 0;
    else
        return SYS_MBOX_EMPTY;
}

err_t
sys_mbox_trypost(sys_mbox_t *mbox, void *msg)
{
    return sys_mbox_enqueue(mbox, msg) ? ERR_OK : ERR_MEM;
}

VOID
NTAPI
LwipThreadMain(PVOID Context)
{
    thread_t Container = (thread_t)Context;
    KIRQL OldIrql;

    ExInterlockedInsertHeadList(&ThreadListHead, &Container->ListEntry, &ThreadListLock);
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);

    Container->ThreadFunction(Container->ThreadContext);

    KeAcquireSpinLock(&ThreadListLock, &OldIrql);
    RemoveEntryList(&Container->ListEntry);
    KeReleaseSpinLock(&ThreadListLock, OldIrql);

    ExFreePool(Container);

    PsTerminateSystemThread(STATUS_SUCCESS);
}

sys_thread_t
sys_thread_new(const char *name, lwip_thread_fn thread, void *arg, int stacksize, int prio)
{
    thread_t Container;
    NTSTATUS Status;

    Container = ExAllocatePool(NonPagedPool, sizeof(*Container));
    if (!Container)
        return 0;

    Container->ThreadFunction = thread;
    Container->ThreadContext = arg;

    Status = PsCreateSystemThread(&Container->Handle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  LwipThreadMain,
                                  Container);

    if (!NT_SUCCESS(Status))
    {
        ExFreePool(Container);
        return 0;
    }

    return 0;
}

void
sys_init(void)
{
    KeInitializeSpinLock(&ThreadListLock);
    InitializeListHead(&ThreadListHead);
    KeInitializeSpinLock(&GlobalLock);

    KeQuerySystemTime(&StartSystemTime);
    StartTick = KeQueryInterruptTime() / 10000;

    KeInitializeEvent(&TerminationEvent, NotificationEvent, FALSE);

    ExInitializeNPagedLookasideList(&QueueEntryLookasideList,
                                    NULL,
                                    NULL,
                                    0,
                                    sizeof(QUEUE_ENTRY),
                                    LWIP_QUEUE_TAG,
                                    0);
    ExInitializeNPagedLookasideList(&MessageContainerLookasideList,
                                    NULL,
                                    NULL,
                                    0,
                                    sizeof(LWIP_MESSAGE_CONTAINER),
                                    LWIP_MESSAGE_TAG,
                                    0);
    LibMemInitialize();
}

void
sys_shutdown(void)
{
    PLIST_ENTRY CurrentEntry;
    thread_t Container;

    /* Set the termination event */
    KeSetEvent(&TerminationEvent, IO_NO_INCREMENT, FALSE);

    /* Loop through the thread list and wait for each to die */
    while ((CurrentEntry = ExInterlockedRemoveHeadList(&ThreadListHead, &ThreadListLock)))
    {
        Container = CONTAINING_RECORD(CurrentEntry, struct _thread_t, ListEntry);

        if (Container->ThreadFunction)
        {
            PVOID Thread;

            if (NT_SUCCESS(ObReferenceObjectByHandle(Container->Handle, SYNCHRONIZE, *PsThreadType,
                                                     KernelMode, &Thread, NULL)))
            {
                KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
                ObDereferenceObject(Thread);
            }

            ZwClose(Container->Handle);
        }
    }

    ExDeleteNPagedLookasideList(&QueueEntryLookasideList);
    ExDeleteNPagedLookasideList(&MessageContainerLookasideList);
    LibMemShutdown();
}

static PVOID volatile LibTCPCoreOwner;

void
LibTCPLockCore(void)
{
    sys_mutex_lock(&lock_tcpip_core);
    ASSERT(ReadPointerAcquire(&LibTCPCoreOwner) == NULL);
    WritePointerRelease(&LibTCPCoreOwner, KeGetCurrentThread());
}

void
LibTCPUnlockCore(void)
{
    ASSERT(LibTCPCoreHeld());
    WritePointerRelease(&LibTCPCoreOwner, NULL);
    sys_mutex_unlock(&lock_tcpip_core);
}

BOOLEAN
LibTCPCoreHeld(void)
{
    return ReadPointerAcquire(&LibTCPCoreOwner) == KeGetCurrentThread();
}
