/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stopping the machine with everything written and everybody told
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

LIST_ENTRY PopShutdownQueue;
KGUARDED_MUTEX PopShutdownListMutex;
BOOLEAN PopShutdownListAvailable = FALSE;
typedef struct _POP_SHUTDOWN_WAIT_ENTRY
{
    struct _POP_SHUTDOWN_WAIT_ENTRY *NextEntry;
    PETHREAD Thread;
} POP_SHUTDOWN_WAIT_ENTRY, *PPOP_SHUTDOWN_WAIT_ENTRY;

PPOP_SHUTDOWN_WAIT_ENTRY PopShutdownThreadList = NULL;
ULONG PopShutdownPowerOffPolicy = 0;
KEVENT PopShutdownEvent;

static KEVENT PopSleepFinished;
static volatile LONG PopShutdownStarted = FALSE;
static POWER_ACTION PopShutdownAction = PowerActionShutdown;

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Runs what asked to run while the machine is stopping, in the order it was
 * asked, and lets go of the list so that nothing new can be added.
 */
VOID
NTAPI
PopProcessShutDownLists(VOID)
{
    PPOP_SHUTDOWN_WAIT_ENTRY Waiting;
    PPOP_SHUTDOWN_WAIT_ENTRY Next;
    PWORK_QUEUE_ITEM WorkItem;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopShutdownListMutex);
    PopShutdownListAvailable = FALSE;
    Waiting = PopShutdownThreadList;
    PopShutdownThreadList = NULL;
    KeReleaseGuardedMutex(&PopShutdownListMutex);

    /* Whoever asked to be woken when the machine stops is woken now */
    while (Waiting != NULL)
    {
        Next = Waiting->NextEntry;

        KeSetEvent(&PopShutdownEvent, IO_NO_INCREMENT, FALSE);

        if (Waiting->Thread != NULL) ObDereferenceObject(Waiting->Thread);

        ExFreePoolWithTag(Waiting, 'wPoP');
        Waiting = Next;
    }

    while (!IsListEmpty(&PopShutdownQueue))
    {
        Entry = RemoveHeadList(&PopShutdownQueue);
        WorkItem = CONTAINING_RECORD(Entry, WORK_QUEUE_ITEM, List);

        WorkItem->WorkerRoutine(WorkItem->Parameter);
    }
}

/* A clean shutdown leaves its time in the registry, which a crash or a power loss does not */
static
VOID
PopRecordShutdownTime(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(
        L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Windows");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"ShutdownTime");
    OBJECT_ATTRIBUTES ObjectAttributes;
    LARGE_INTEGER SystemTime;
    HANDLE KeyHandle;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes,
                               &KeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenKey(&KeyHandle, KEY_SET_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Shutdown: the shutdown time is not recorded (0x%08lx)\n", Status);
        return;
    }

    KeQuerySystemTime(&SystemTime);
    Status = ZwSetValueKey(KeyHandle, &ValueName, 0, REG_BINARY, &SystemTime, sizeof(SystemTime));
    if (!NT_SUCCESS(Status))
        DPRINT1("Shutdown: the shutdown time is not recorded (0x%08lx)\n", Status);

    ZwClose(KeyHandle);
}

/* PUBLIC FUNCTIONS ***********************************************************/

CODE_SEG("INIT")
VOID
NTAPI
PopInitShutdownList(VOID)
{
    PAGED_CODE();

    InitializeListHead(&PopShutdownQueue);
    KeInitializeGuardedMutex(&PopShutdownListMutex);
    KeInitializeEvent(&PopShutdownEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&PopSleepFinished, NotificationEvent, TRUE);

    PopShutdownListAvailable = TRUE;
}

BOOLEAN
NTAPI
PopBeginSleep(VOID)
{
    KIRQL OldIrql;
    BOOLEAN Claimed = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeAcquireSpinLock(&PopDopeGlobalLock, &OldIrql);
    if (!PopShutdownStarted)
        Claimed = KeResetEvent(&PopSleepFinished) != 0;
    KeReleaseSpinLock(&PopDopeGlobalLock, OldIrql);
    return Claimed;
}

VOID
NTAPI
PopEndSleep(VOID)
{
    LONG Previous;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Previous = KeSetEvent(&PopSleepFinished, IO_NO_INCREMENT, FALSE);
    ASSERT(Previous == 0);
    UNREFERENCED_PARAMETER(Previous);
}

/* What the machine is to do once it has stopped is read from the registry */
VOID
NTAPI
PopReadShutdownPolicy(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(
        L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"PowerdownAfterShutdown");
    PKEY_VALUE_PARTIAL_INFORMATION Told;
    UCHAR Room[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 8];
    HANDLE KeyHandle;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes,
                               &KeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenKey(&KeyHandle, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return;

    Told = (PKEY_VALUE_PARTIAL_INFORMATION)Room;

    Status = ZwQueryValueKey(KeyHandle,
                             &ValueName,
                             KeyValuePartialInformation,
                             Told,
                             sizeof(Room),
                             &Length);
    if (NT_SUCCESS(Status) && Told->Type == REG_SZ && Told->DataLength >= sizeof(WCHAR))
    {
        /* The value is written as a character, so one is what it says */
        PopShutdownPowerOffPolicy = (*(PWCHAR)Told->Data == L'1') ? 1 : 0;
    }

    ZwClose(KeyHandle);
}

/*
 * Asks to run while the machine is stopping. What is asked after the lists
 * have been closed is refused, because nothing would run it.
 */
NTSTATUS
NTAPI
PoQueueShutdownWorkItem(
    _Inout_ PWORK_QUEUE_ITEM WorkItem)
{
    NTSTATUS Status = STATUS_SYSTEM_SHUTDOWN;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopShutdownListMutex);

    if (PopShutdownListAvailable)
    {
        InsertTailList(&PopShutdownQueue, &WorkItem->List);
        Status = STATUS_SUCCESS;
    }

    KeReleaseGuardedMutex(&PopShutdownListMutex);

    return Status;
}

NTSTATUS
NTAPI
PoRequestShutdownEvent(
    _Out_ PVOID *Event)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (Event != NULL) *Event = NULL;

    Status = PoRequestShutdownWait(PsGetCurrentThread());
    if (!NT_SUCCESS(Status)) return Status;

    if (Event != NULL)
    {
        *Event = &PopShutdownEvent;
    }

    return STATUS_SUCCESS;
}

/* Asks to be woken when the machine stops, rather than to run something */
NTSTATUS
NTAPI
PoRequestShutdownWait(
    _In_ PETHREAD Thread)
{
    PPOP_SHUTDOWN_WAIT_ENTRY Waiting;
    NTSTATUS Status = STATUS_SYSTEM_SHUTDOWN;

    PAGED_CODE();

    Waiting = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Waiting), 'wPoP');
    if (Waiting == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    ObReferenceObject(Thread);
    Waiting->Thread = Thread;

    KeAcquireGuardedMutex(&PopShutdownListMutex);

    if (PopShutdownListAvailable)
    {
        Waiting->NextEntry = PopShutdownThreadList;
        PopShutdownThreadList = Waiting;
        Status = STATUS_SUCCESS;
    }

    KeReleaseGuardedMutex(&PopShutdownListMutex);

    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Thread);
        ExFreePoolWithTag(Waiting, 'wPoP');
    }

    return Status;
}

VOID
NTAPI
PopRemoveShutdownWait(
    _In_ PETHREAD Thread)
{
    PPOP_SHUTDOWN_WAIT_ENTRY *Link;
    PPOP_SHUTDOWN_WAIT_ENTRY Removed = NULL;
    PPOP_SHUTDOWN_WAIT_ENTRY Entry;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopShutdownListMutex);
    Link = &PopShutdownThreadList;
    while (*Link != NULL)
    {
        Entry = *Link;
        if (Entry->Thread == Thread)
        {
            *Link = Entry->NextEntry;
            Entry->NextEntry = Removed;
            Removed = Entry;
        }
        else
        {
            Link = &Entry->NextEntry;
        }
    }
    KeReleaseGuardedMutex(&PopShutdownListMutex);

    while (Removed != NULL)
    {
        Entry = Removed;
        Removed = Entry->NextEntry;
        ObDereferenceObject(Entry->Thread);
        ExFreePoolWithTag(Entry, 'wPoP');
    }
}

static
VOID
PopHoldUserThreads(VOID)
{
    PETHREAD CurrentThread = PsGetCurrentThread();
    PEPROCESS Process;
    PETHREAD Thread;

    PAGED_CODE();
    ASSERT(ReadAcquire(&PopShutdownStarted) != FALSE);
    ASSERT(CurrentThread->HardErrorsAreDisabled);

    for (Process = PsGetNextProcess(NULL); Process != NULL; Process = PsGetNextProcess(Process))
    {
        for (Thread = PsGetNextProcessThread(Process, NULL);
             Thread != NULL;
             Thread = PsGetNextProcessThread(Process, Thread))
        {
            if (Thread != CurrentThread && !Thread->SystemThread)
                (VOID)PsSuspendThread(Thread, NULL);
        }
    }
}

/*
 * Stops the machine with everything in order: what asked to run runs, the
 * volumes are written out, the devices are told, and then it is over.
 */
VOID
NTAPI
PopGracefulShutdown(
    _In_ PVOID Context)
{
    POWER_STATE_HANDLER Handler;
    POWER_ACTION Action;
    LONG volatile Number = 0;
    BOOLEAN PowerOff;

    UNREFERENCED_PARAMETER(Context);

    PAGED_CODE();

    DPRINT1("Shutdown: running the queued shutdown work\n");
    PopProcessShutDownLists();

    /* TODO: the processes still running are not asked to stop first */

    KdpLogWatchdogDisable();

    DPRINT1("Shutdown: notifying the drivers registered for shutdown\n");
    IoShutdownSystem(0);
    DPRINT1("Shutdown: holding the user-mode threads\n");
    /* The process that answers hard errors is held too, so no write of this thread may ask for one */
    IoSetThreadHardErrorMode(FALSE);
    PopHoldUserThreads();
    DPRINT1("Shutdown: flushing the registry\n");
    PopRecordShutdownTime();
    CmShutdownSystem();

    DPRINT1("Shutdown: closing the boot log\n");
    KdShutdownBootLog();
    KdStopPrintWriter();

    DPRINT1("Shutdown: flushing the cache\n");
    CcShutdownSystem();
    DPRINT1("Shutdown: stopping the memory manager\n");
    MmShutdownSystem(0);

    DPRINT1("Shutdown: flushing the volumes\n");
    PopFlushVolumes(TRUE);

    DPRINT1("Shutdown: notifying the file systems\n");
    IoShutdownSystem(1);
    DPRINT1("Shutdown: notifying the last-chance drivers\n");
    IoShutdownSystem(2);

    Action = PopShutdownAction;
    if (Action == PowerActionShutdown && PopShutdownPowerOffPolicy)
        Action = PowerActionShutdownOff;

    DPRINT1("Shutdown: powering the devices down for action %d\n", Action);
    PopShutdownSendDevices(Action);

    DPRINT1("Shutdown: handing the machine to the firmware\n");
    if (Action == PowerActionShutdownReset)
    {
        HalReturnToFirmware(HalRebootRoutine);
    }
    else
    {
        PowerOff = PopGetPowerOffHandler(&Handler);

        /* The devices are off: no other processor may go on driving them, nor wait for this one */
        KeFreezeExecution(NULL, NULL);
        if (PowerOff)
            Handler.Handler(Handler.Context, NULL, NULL, 1, &Number);
        HalReturnToFirmware(HalPowerDownRoutine);
    }
}

NTSTATUS
NTAPI
PopShutdownSystem(
    _In_ POWER_ACTION SystemAction)
{
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(SystemAction == PowerActionShutdown || SystemAction == PowerActionShutdownReset || SystemAction == PowerActionShutdownOff);

    KeAcquireSpinLock(&PopDopeGlobalLock, &OldIrql);
    if (PopShutdownStarted)
    {
        KeReleaseSpinLock(&PopDopeGlobalLock, OldIrql);
        return STATUS_SUCCESS;
    }
    WriteRelease(&PopShutdownStarted, TRUE);
    KeReleaseSpinLock(&PopDopeGlobalLock, OldIrql);

    KeWaitForSingleObject(&PopSleepFinished, Executive, KernelMode, FALSE, NULL);
    ASSERT(KeReadStateEvent(&PopSleepFinished) != 0);
    PopShutdownAction = SystemAction;
    PopGracefulShutdown(NULL);
    return STATUS_SUCCESS;
}

/*
 * Stopping the machine because something went wrong: there is no asking
 * anybody anything, only writing out what can still be written.
 */
VOID
NTAPI
PoShutdownBugCheck(
    _In_ BOOLEAN PowerOff,
    _In_ ULONG BugCheckCode,
    _In_ ULONG_PTR BugCheckParameter1,
    _In_ ULONG_PTR BugCheckParameter2,
    _In_ ULONG_PTR BugCheckParameter3,
    _In_ ULONG_PTR BugCheckParameter4)
{
    /* TODO: the devices are not told the machine is going down this way */
    UNREFERENCED_PARAMETER(PowerOff);

    KeBugCheckEx(BugCheckCode,
                 BugCheckParameter1,
                 BugCheckParameter2,
                 BugCheckParameter3,
                 BugCheckParameter4);
}
