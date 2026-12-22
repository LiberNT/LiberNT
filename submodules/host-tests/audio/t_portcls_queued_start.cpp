/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The start request of an audio adapter completes once, with and without memory for its work item
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * A dispatch routine that returns STATUS_PENDING has marked the request pending and completes it later; one that
 * returns another status has completed the request with that status. A removal waits for the remove lock.
 */

#include "drivers/audio/portcls/adapter.cpp"
#include <hostrt.h>

static BOOLEAN WithoutMemory;
static ULONG Allocations, Completions, Starts, Locks, Forwards;
static NTSTATUS StartStatus;
static BOOLEAN StartedUnlocked;
static struct { PIO_WORKITEM_ROUTINE_EX Routine; PVOID Context; PVOID Object; BOOLEAN Queued; ULONG Freed; } Work;

extern "C"
{
PIO_WORKITEM NTAPI IoAllocateWorkItem(PDEVICE_OBJECT DeviceObject)
{
    Allocations++;
    Work.Object = DeviceObject;
    return WithoutMemory ? NULL : reinterpret_cast<PIO_WORKITEM>(&Work);
}

VOID NTAPI IoQueueWorkItemEx(PIO_WORKITEM WorkItem, PIO_WORKITEM_ROUTINE_EX Routine, WORK_QUEUE_TYPE Queue, PVOID Context)
{
    HOST_CHECK(WorkItem == reinterpret_cast<PIO_WORKITEM>(&Work) && !Work.Queued);
    HOST_CHECK(Queue == DelayedWorkQueue);
    Work.Routine = Routine;
    Work.Context = Context;
    Work.Queued = TRUE;
}

VOID NTAPI IoFreeWorkItem(PIO_WORKITEM WorkItem)
{
    HOST_CHECK(WorkItem == reinterpret_cast<PIO_WORKITEM>(&Work) && !Work.Queued);
    Work.Freed++;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR Boost)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Boost);
    Completions++;
}

NTSTATUS NTAPI IoAcquireRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{
    Locks++;
    return STATUS_SUCCESS;
}

VOID NTAPI IoReleaseRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    HOST_CHECK_MSG(Completions == 1, "the remove lock is released before the request is complete");
    Locks--;
}

NTSTATUS NTAPI KsForwardAndCatchIrp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PFILE_OBJECT FileObject, KSSTACK_USE StackUse)
{
    Forwards++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PcNewResourceList(PRESOURCELIST *List, PUNKNOWN Outer, POOL_TYPE PoolType, PCM_RESOURCE_LIST Translated, PCM_RESOURCE_LIST Raw)
{
    *List = NULL;
    return STATUS_SUCCESS;
}
}

static NTSTATUS NTAPI StartAdapter(PDEVICE_OBJECT DeviceObject, PIRP Irp, PRESOURCELIST Resources)
{
    Starts++;
    if (Locks != 1)
        StartedUnlocked = TRUE;
    return StartStatus;
}

static void Start(BOOLEAN NoMemory, NTSTATUS Result)
{
    static struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request;
    static DEVICE_OBJECT Object;
    static PCP_EXTENSION Extension;
    static PCP_DEVICE Device;
    const NTSTATUS Expected = NoMemory ? STATUS_INSUFFICIENT_RESOURCES : Result;
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Work, sizeof(Work));
    Allocations = Completions = Starts = Locks = Forwards = 0;
    WithoutMemory = NoMemory;
    StartStatus = Result;
    StartedUnlocked = FALSE;
    Extension.Device = &Device;
    Object.DeviceExtension = &Extension;
    Device.DeviceObject = &Object;
    Device.StartDevice = StartAdapter;
    InitializeListHead(&Device.Subdevices);
    InitializeListHead(&Device.Connections);
    ExInitializeFastMutex(&Device.Mutex);
    Request.Irp.StackCount = 2;
    Request.Irp.CurrentLocation = 2;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack[1];
    Request.Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Request.Stack[1].MajorFunction = IRP_MJ_PNP;
    Request.Stack[1].MinorFunction = IRP_MN_START_DEVICE;

    Status = PcpDispatchPnp(&Object, &Request.Irp);
    HOST_CHECK_MSG(Allocations == 1, "%u work items allocated", (unsigned)Allocations);
    if (NoMemory)
    {
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "dispatch returned 0x%08X", (unsigned)Status);
        HOST_CHECK((Request.Stack[1].Control & SL_PENDING_RETURNED) == 0);
        HOST_CHECK(!Work.Queued && Work.Freed == 0);
        HOST_CHECK_MSG(Starts == 0 && Forwards == 0, "the device is started without a work item");
        HOST_CHECK(!Device.Started);
    }
    else
    {
        HOST_CHECK_MSG(Status == STATUS_PENDING, "dispatch returned 0x%08X", (unsigned)Status);
        HOST_CHECK((Request.Stack[1].Control & SL_PENDING_RETURNED) != 0);
        HOST_CHECK_MSG(Starts == 0 && Completions == 0, "the start runs in the dispatch routine");
        HOST_CHECK_MSG(Locks == 1, "a removal does not wait for the start");
        HOST_CHECK(Work.Queued);
        if (Work.Queued)
        {
            Work.Queued = FALSE;
            Work.Routine(Work.Object, Work.Context, reinterpret_cast<PIO_WORKITEM>(&Work));
        }
        HOST_CHECK(Starts == 1 && Forwards == 1 && !StartedUnlocked);
        HOST_CHECK(Work.Freed == 1);
        HOST_CHECK(Device.Started == NT_SUCCESS(Result));
    }
    HOST_CHECK_MSG(Completions == 1, "the request is completed %u times", (unsigned)Completions);
    HOST_CHECK_MSG(Request.Irp.IoStatus.Status == Expected, "completed with 0x%08X", (unsigned)Request.Irp.IoStatus.Status);
    HOST_CHECK_MSG(Locks == 0, "a removal waits forever");
}

int main()
{
    Start(FALSE, STATUS_SUCCESS);
    Start(FALSE, STATUS_DEVICE_CONFIGURATION_ERROR);
    Start(TRUE, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
