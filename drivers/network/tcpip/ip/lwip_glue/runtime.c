/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network worker, mailbox, monotonic clock and core serialization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "precomp.h"
#include <lwip/tcpip.h>

NPAGED_LOOKASIDE_LIST QueueEntryLookasideList;

static KSPIN_LOCK Protection;
static ULONG Processor = MAXULONG;
static ULONG Depth;
static KIRQL PreviousIrql;
static LARGE_INTEGER StartSystemTime;
static ULONGLONG StartTick;
static KEVENT Stopping;
static HANDLE Worker;
static NTSTATUS StartupStatus;
static lwip_thread_fn Entry;
static PVOID Argument;
static PVOID volatile CoreOwner;

u32_t
sys_now(void)
{
    return (u32_t)(KeQueryInterruptTime() / 10000);
}

LONGLONG
LibSysNowToSystemTime(u32_t Tick)
{
    ULONGLONG Now = KeQueryInterruptTime() / 10000;
    LONGLONG Elapsed = (LONGLONG)(Now - StartTick) - (u32_t)((u32_t)Now - Tick);

    return StartSystemTime.QuadPart + Elapsed * 10000;
}

void
sys_arch_protect(sys_prot_t *Level)
{
    KIRQL Irql;
    ULONG Current;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    Current = KeGetCurrentProcessorNumberEx(NULL);
    if (ReadULongAcquire(&Processor) != Current)
    {
        KeAcquireSpinLockAtDpcLevel(&Protection);
        ASSERT(Depth == 0);
        ASSERT(Processor == MAXULONG);
        PreviousIrql = Irql;
        WriteULongRelease(&Processor, Current);
    }
    else
    {
        ASSERT(Irql == DISPATCH_LEVEL);
        ASSERT(Depth > 0);
    }
    *Level = ++Depth;
}

void
sys_arch_unprotect(sys_prot_t Level)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Processor == KeGetCurrentProcessorNumberEx(NULL));
    ASSERT(Depth == Level);
    ASSERT(Depth > 0);
    if (!--Depth)
    {
        KIRQL Irql = PreviousIrql;

        WriteULongRelease(&Processor, MAXULONG);
        KeReleaseSpinLock(&Protection, Irql);
    }
}

void
LibTCPLockCore(void)
{
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(!LibTCPCoreHeld());
    sys_mutex_lock(&lock_tcpip_core);
    ASSERT(ReadPointerAcquire(&CoreOwner) == NULL);
    WritePointerRelease(&CoreOwner, KeGetCurrentThread());
}

void
LibTCPUnlockCore(void)
{
    ASSERT(LibTCPCoreHeld());
    WritePointerRelease(&CoreOwner, NULL);
    sys_mutex_unlock(&lock_tcpip_core);
}

BOOLEAN
LibTCPCoreHeld(void)
{
    return ReadPointerAcquire(&CoreOwner) == KeGetCurrentThread();
}

err_t
sys_sem_new(sys_sem_t *Sem, u8_t Count)
{
    ASSERT(Count <= 1);
    KeInitializeEvent(&Sem->Event, SynchronizationEvent, Count != 0);
    Sem->Valid = TRUE;
    return ERR_OK;
}

void
sys_sem_signal(sys_sem_t *Sem)
{
    ASSERT(Sem->Valid);
    KeSetEvent(&Sem->Event, IO_NO_INCREMENT, FALSE);
}

u32_t
sys_arch_sem_wait(sys_sem_t *Sem, u32_t Timeout)
{
    u32_t Start = sys_now();
    LARGE_INTEGER Due;
    NTSTATUS Status;

    ASSERT(Sem->Valid);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    Due.QuadPart = -10000LL * Timeout;
    Status = KeWaitForSingleObject(&Sem->Event, Executive, KernelMode, FALSE, Timeout ? &Due : NULL);
    return Status == STATUS_SUCCESS ? sys_now() - Start : SYS_ARCH_TIMEOUT;
}

int
sys_sem_valid(sys_sem_t *Sem)
{
    return Sem && Sem->Valid;
}

void
sys_sem_set_invalid(sys_sem_t *Sem)
{
    Sem->Valid = FALSE;
}

void
sys_sem_free(sys_sem_t *Sem)
{
    sys_sem_set_invalid(Sem);
}

err_t
sys_mbox_new(sys_mbox_t *Box, int Size)
{
    if (Size < 0 || (UINT)Size > RTL_NUMBER_OF(Box->Messages))
        return ERR_MEM;
    Box->Head = Box->Tail = 0;
    Box->Capacity = Size ? (ULONG)Size : RTL_NUMBER_OF(Box->Messages);
    KeInitializeSpinLock(&Box->Lock);
    KeInitializeSemaphore(&Box->Available, 0, Box->Capacity);
    KeInitializeSemaphore(&Box->Space, Box->Capacity, Box->Capacity);
    return ERR_OK;
}

int
sys_mbox_valid(sys_mbox_t *Box)
{
    return Box && Box->Capacity != 0;
}

void
sys_mbox_set_invalid(sys_mbox_t *Box)
{
    Box->Capacity = 0;
}

void
sys_mbox_free(sys_mbox_t *Box)
{
    ASSERT(KeReadStateSemaphore(&Box->Available) == 0);
    sys_mbox_set_invalid(Box);
}

static err_t
Post(sys_mbox_t *Box, PVOID Message, BOOLEAN Wait)
{
    KIRQL Irql;
    LARGE_INTEGER Zero = {0};
    NTSTATUS Status;

    ASSERT(sys_mbox_valid(Box));
    ASSERT(KeGetCurrentIrql() <= (Wait ? APC_LEVEL : DISPATCH_LEVEL));
    Status = KeWaitForSingleObject(&Box->Space, Executive, KernelMode, FALSE, Wait ? NULL : &Zero);
    if (Status != STATUS_SUCCESS)
        return ERR_MEM;
    KeAcquireSpinLock(&Box->Lock, &Irql);
    ASSERT(Box->Tail < Box->Capacity);
    Box->Messages[Box->Tail] = Message;
    if (++Box->Tail == Box->Capacity)
        Box->Tail = 0;
    KeReleaseSpinLock(&Box->Lock, Irql);
    KeReleaseSemaphore(&Box->Available, IO_NO_INCREMENT, 1, FALSE);
    return ERR_OK;
}

void
sys_mbox_post(sys_mbox_t *Box, PVOID Message)
{
    err_t Result = Post(Box, Message, TRUE);

    ASSERT(Result == ERR_OK);
    UNREFERENCED_PARAMETER(Result);
}

err_t
sys_mbox_trypost(sys_mbox_t *Box, PVOID Message)
{
    return Post(Box, Message, FALSE);
}

static VOID
Consume(sys_mbox_t *Box, void **Message)
{
    KIRQL Irql;

    KeAcquireSpinLock(&Box->Lock, &Irql);
    ASSERT(Box->Head < Box->Capacity);
    if (Message)
        *Message = Box->Messages[Box->Head];
    Box->Messages[Box->Head] = NULL;
    if (++Box->Head == Box->Capacity)
        Box->Head = 0;
    KeReleaseSpinLock(&Box->Lock, Irql);
    KeReleaseSemaphore(&Box->Space, IO_NO_INCREMENT, 1, FALSE);
}

u32_t
sys_arch_mbox_tryfetch(sys_mbox_t *Box, void **Message)
{
    LARGE_INTEGER Zero = {0};

    ASSERT(sys_mbox_valid(Box));
    if (KeWaitForSingleObject(&Box->Available, Executive, KernelMode, FALSE, &Zero) != STATUS_SUCCESS)
        return SYS_MBOX_EMPTY;
    Consume(Box, Message);
    return 0;
}

u32_t
sys_arch_mbox_fetch(sys_mbox_t *Box, void **Message, u32_t Timeout)
{
    PVOID Objects[] = {&Box->Available, &Stopping};
    u32_t Start = sys_now();
    LARGE_INTEGER Due;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(sys_mbox_valid(Box));
    ASSERT(!LibTCPCoreHeld());
    Due.QuadPart = -10000LL * Timeout;
    Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(Objects), Objects, WaitAny, Executive, KernelMode, FALSE, Timeout ? &Due : NULL, NULL);
    if (Status == STATUS_WAIT_1)
    {
        sys_mbox_free(Box);
        PsTerminateSystemThread(STATUS_SUCCESS);
    }
    if (Status != STATUS_WAIT_0)
        return SYS_ARCH_TIMEOUT;
    Consume(Box, Message);
    return sys_now() - Start;
}

static VOID NTAPI
RunCore(PVOID Context)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);
    Entry(Argument);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

sys_thread_t
sys_thread_new(const char *Name, lwip_thread_fn Function, void *Context, int StackSize, int Priority)
{
    OBJECT_ATTRIBUTES Attributes;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Worker);
    Entry = Function;
    Argument = Context;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    StartupStatus = PsCreateSystemThread(&Worker, SYNCHRONIZE, &Attributes, NULL, NULL, RunCore, NULL);
    if (!NT_SUCCESS(StartupStatus))
        Worker = NULL;
    return Worker;
}

void
sys_init(void)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeInitializeSpinLock(&Protection);
    KeInitializeEvent(&Stopping, NotificationEvent, FALSE);
    KeQuerySystemTime(&StartSystemTime);
    StartTick = KeQueryInterruptTime() / 10000;
    LibIPPoolInit();
    ExInitializeNPagedLookasideList(&QueueEntryLookasideList, NULL, NULL, 0, sizeof(QUEUE_ENTRY), LWIP_QUEUE_TAG, 0);
    StartupStatus = STATUS_UNSUCCESSFUL;
}

NTSTATUS
LibWorkerStatus(VOID)
{
    return StartupStatus;
}

VOID
LibIPShutdown(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Worker)
    {
        NTSTATUS Status;

        KeSetEvent(&Stopping, IO_NO_INCREMENT, FALSE);
        Status = ZwWaitForSingleObject(Worker, FALSE, NULL);
        ASSERT(Status == STATUS_SUCCESS);
        ZwClose(Worker);
        Worker = NULL;
    }
    ExDeleteNPagedLookasideList(&QueueEntryLookasideList);
    LibIPPoolShutdown();
}
