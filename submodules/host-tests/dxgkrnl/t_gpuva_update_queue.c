/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A GPU virtual address update waits for its fence in the queue, not in the calling thread
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/gpuva_update.c"
#include <hostrt.h>

#define TEST_FENCE 0x40
#define TEST_MAX_LOG 16
#define TEST_MAX_OPS 160

typedef struct _TEST_ARMED_WAIT
{
    PDXGKRNL_FENCE_WAIT Wait;
    PDXGK_SYNC_WAIT_CORE_COMPLETION Routine;
    PVOID Context;
    UINT64 Value;
} TEST_ARMED_WAIT;

static DXGKRNL_DEVICE TestDevice;
static DXGKRNL_CONTEXT ContextA;
static DXGKRNL_CONTEXT ContextB;
static UCHAR TestAdapter[64];
static UCHAR TestProcessRecord[64];
static UCHAR TestProcess[64];
static UINT64 FenceCurrent;
static ULONG HeldCalls;
static ULONG64 Applied[TEST_MAX_LOG];
static ULONG AppliedCount;
static UINT64 Signals[TEST_MAX_LOG];
static ULONG SignalCount;
static TEST_ARMED_WAIT Armed[TEST_MAX_LOG];
static ULONG ArmedCount;
static LONG DeviceRefs;
static LONG ProcessRefs;
static LONG Attached;
static ULONG Throttled;
static UCHAR FenceObject[64];
static LONG FenceRefs;
static BOOLEAN HandleClosed;
static BOOLEAN ProcessExiting;
static ULONG UnreferencedWaits;
static PWORK_QUEUE_ITEM WorkItems[TEST_MAX_LOG];
static ULONG WorkHead;
static ULONG WorkTail;
static D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Ops[TEST_MAX_OPS];
static ULONG64 ReachDuringApplyId;
static ULONG ReachDuringApplyWait = MAXULONG;
static UINT64 ReachDuringApplyValue;

static LIST_ENTRY TrackedUpdates;

static VOID RunWorkItems(VOID);

NTSTATUS
DxgkGpuVaTrackUpdate(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PROCESS Process, PDXGKRNL_GPUVA_PENDING_UPDATE Pending)
{
    HOST_CHECK(Adapter == (PDXGKRNL_ADAPTER)TestAdapter);
    HOST_CHECK(Process == (PDXGKRNL_PROCESS)TestProcessRecord);
    HOST_CHECK(Pending->Operations != NULL && Pending->NumOperations != 0 && IsListEmpty(&Pending->Link));
    InsertTailList(&TrackedUpdates, &Pending->Link);
    return STATUS_SUCCESS;
}

VOID
DxgkGpuVaForgetUpdate(PDXGKRNL_PROCESS Process, PDXGKRNL_GPUVA_PENDING_UPDATE Pending)
{
    HOST_CHECK(Process == (PDXGKRNL_PROCESS)TestProcessRecord);
    RemoveEntryList(&Pending->Link);
    InitializeListHead(&Pending->Link);
}

NTSTATUS
DxgkGpuVaApplyUpdate(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PROCESS Process, PDXGKRNL_GPUVA_PENDING_UPDATE Pending)
{
    CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operations = Pending->Operations;

    HOST_CHECK(Adapter == (PDXGKRNL_ADAPTER)TestAdapter);
    HOST_CHECK(Process == (PDXGKRNL_PROCESS)TestProcessRecord);
    HOST_CHECK(Pending->NumOperations != 0 && !IsListEmpty(&Pending->Link));
    HOST_CHECK_MSG(Attached != 0, "the update runs outside the program's address space");
    if (AppliedCount < TEST_MAX_LOG)
        Applied[AppliedCount++] = Operations[0].Map.BaseAddress;
    if (ReachDuringApplyWait != MAXULONG && Operations[0].Map.BaseAddress == ReachDuringApplyId)
    {
        ULONG Index = ReachDuringApplyWait;

        ReachDuringApplyWait = MAXULONG;
        FenceCurrent = ReachDuringApplyValue;
        Armed[Index].Routine(&Armed[Index].Wait->CoreRequest, STATUS_SUCCESS, Armed[Index].Context);
        RunWorkItems();
    }
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkGpuVaFlushPageTableUpdates(PDXGKRNL_PROCESS Process)
{
    HOST_CHECK(Process == (PDXGKRNL_PROCESS)TestProcessRecord);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DxgkSyncObjectCpuSignalBatch(PDXGKRNL_DEVICE Device, CONST D3DKMT_HANDLE *ObjectHandles, CONST UINT64 *FenceValues, ULONG ObjectCount, D3DDDICB_SIGNALFLAGS Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    HOST_CHECK(Device == &TestDevice);
    HOST_CHECK(ObjectCount == 1 && ObjectHandles[0] == TEST_FENCE);
    if (HandleClosed)
        return STATUS_INVALID_HANDLE;
    if (SignalCount < TEST_MAX_LOG)
        Signals[SignalCount++] = FenceValues[0];
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DxgkSyncObjectReferenceUpdateFence(PDXGKRNL_DEVICE Device, D3DKMT_HANDLE hSyncObject, BOOLEAN Wait, PVOID *Object)
{
    UNREFERENCED_PARAMETER(Wait);
    HOST_CHECK(Device == &TestDevice);
    HOST_CHECK(hSyncObject == TEST_FENCE);
    if (HandleClosed)
        return STATUS_INVALID_HANDLE;
    FenceRefs++;
    *Object = FenceObject;
    return STATUS_SUCCESS;
}

VOID
NTAPI
DxgkSyncObjectDereferenceUpdateFence(PVOID Object)
{
    HOST_CHECK(Object == (PVOID)FenceObject);
    HOST_CHECK_MSG(FenceRefs > 0, "a fence reference is dropped twice");
    FenceRefs--;
}

NTSTATUS
NTAPI
DxgkSyncObjectSignalUpdateFence(PVOID Object, UINT64 FenceValue)
{
    HOST_CHECK(Object == (PVOID)FenceObject);
    HOST_CHECK_MSG(FenceRefs > 0, "the fence is signalled without a reference");
    if (SignalCount < TEST_MAX_LOG)
        Signals[SignalCount++] = FenceValue;
    return STATUS_SUCCESS;
}

BOOLEAN
DxgkIsProcessExiting(PEPROCESS Process)
{
    HOST_CHECK(Process == (PEPROCESS)TestProcess);
    return ProcessExiting;
}

NTSTATUS
NTAPI
DxgkSyncObjectCpuWaitBatch(PDXGKRNL_DEVICE Device, CONST D3DKMT_HANDLE *ObjectHandles, CONST UINT64 *FenceValues, ULONG ObjectCount, HANDLE AsyncEventHandle, BOOLEAN WaitAny, KPROCESSOR_MODE WaitMode)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(ObjectHandles);
    UNREFERENCED_PARAMETER(ObjectCount);
    UNREFERENCED_PARAMETER(AsyncEventHandle);
    UNREFERENCED_PARAMETER(WaitAny);
    UNREFERENCED_PARAMETER(WaitMode);
    if (FenceValues[0] <= FenceCurrent)
        return STATUS_SUCCESS;
    HeldCalls++;
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS
NTAPI
DxgkSyncObjectArmFenceWait(PDXGKRNL_DEVICE Device, PVOID Object, UINT64 FenceValue, PDXGKRNL_FENCE_WAIT Wait, PDXGK_SYNC_WAIT_CORE_COMPLETION CompletionRoutine, PVOID CompletionContext, PBOOLEAN Reached)
{
    HOST_CHECK(Device == &TestDevice);
    HOST_CHECK(Object == (PVOID)FenceObject);
    RtlZeroMemory(Wait, sizeof(*Wait));
    *Reached = FenceCurrent >= FenceValue;
    if (*Reached)
        return STATUS_SUCCESS;
    HOST_CHECK(ArmedCount < TEST_MAX_LOG);
    Wait->Object = Object;
    Wait->Device = Device;
    InitializeListHead(&Wait->CoreRequest.RegistryEntry);
    Armed[ArmedCount].Wait = Wait;
    Armed[ArmedCount].Routine = CompletionRoutine;
    Armed[ArmedCount].Context = CompletionContext;
    Armed[ArmedCount].Value = FenceValue;
    ArmedCount++;
    return STATUS_SUCCESS;
}

BOOLEAN
DxgkReferenceDevice(PDXGKRNL_DEVICE Device)
{
    HOST_CHECK(Device == &TestDevice);
    DeviceRefs++;
    return TRUE;
}

VOID
DxgkDereferenceDevice(PDXGKRNL_DEVICE Device)
{
    HOST_CHECK(Device == &TestDevice);
    HOST_CHECK_MSG(DeviceRefs > 0, "a device reference is dropped twice");
    DeviceRefs--;
}

LONG_PTR
FASTCALL
ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(Object == (PVOID)TestProcess);
    return ++ProcessRefs;
}

LONG_PTR
FASTCALL
ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == (PVOID)TestProcess);
    HOST_CHECK_MSG(ProcessRefs > 0, "a process reference is dropped twice");
    return --ProcessRefs;
}

PEPROCESS
NTAPI
IoGetCurrentProcess(VOID)
{
    return (PEPROCESS)TestProcess;
}

VOID
NTAPI
KeStackAttachProcess(PRKPROCESS Process, PRKAPC_STATE ApcState)
{
    UNREFERENCED_PARAMETER(ApcState);
    HOST_CHECK(Process == (PRKPROCESS)TestProcess);
    Attached++;
}

VOID
NTAPI
KeUnstackDetachProcess(PRKAPC_STATE ApcState)
{
    UNREFERENCED_PARAMETER(ApcState);
    HOST_CHECK(Attached > 0);
    Attached--;
}

VOID
NTAPI
ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    UNREFERENCED_PARAMETER(QueueType);
    HOST_CHECK(WorkTail - WorkHead < TEST_MAX_LOG);
    WorkItems[WorkTail++ % TEST_MAX_LOG] = WorkItem;
}

NTSTATUS
NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    UNREFERENCED_PARAMETER(WaitReason);
    UNREFERENCED_PARAMETER(WaitMode);
    UNREFERENCED_PARAMETER(Alertable);
    HOST_CHECK(Timeout == NULL);
    HOST_CHECK(Object == &TestDevice.GpuVaUpdateQueue.Room);
    if (KeReadStateEvent((PRKEVENT)Object) == 0)
        Throttled++;
    if (DeviceRefs == 0)
        UnreferencedWaits++;
    return STATUS_SUCCESS;
}

static VOID
RunWorkItems(VOID)
{
    while (WorkHead != WorkTail)
    {
        PWORK_QUEUE_ITEM Item = WorkItems[WorkHead++ % TEST_MAX_LOG];

        Item->WorkerRoutine(Item->Parameter);
    }
}

static VOID
FireWait(ULONG Index, UINT64 Value, NTSTATUS Status)
{
    HOST_CHECK(Index < ArmedCount);
    if (Index >= ArmedCount)
        return;
    FenceCurrent = Value;
    Armed[Index].Routine(&Armed[Index].Wait->CoreRequest, Status, Armed[Index].Context);
    RunWorkItems();
}

static NTSTATUS
Submit(PDXGKRNL_CONTEXT Context, D3DKMT_HANDLE Fence, UINT64 Value, BOOLEAN DoNotWait, ULONG64 Id, UINT Count)
{
    UINT Index;

    for (Index = 0; Index < Count; ++Index)
    {
        RtlZeroMemory(&Ops[Index], sizeof(Ops[Index]));
        Ops[Index].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP;
        Ops[Index].Map.BaseAddress = Id + Index * 0x10000;
        Ops[Index].Map.SizeInBytes = 0x10000;
    }
    return DxgkGpuVaSubmitUpdate(&TestDevice, Context, Fence, Value, DoNotWait, Ops, Count, UserMode);
}

int
main(void)
{
    NTSTATUS Status;

    TestDevice.Adapter = (PDXGKRNL_ADAPTER)TestAdapter;
    TestDevice.ProcessRecord = (PDXGKRNL_PROCESS)TestProcessRecord;
    TestDevice.OwnerProcess = (PEPROCESS)TestProcess;
    TestDevice.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    ContextA.Device = &TestDevice;
    ContextB.Device = &TestDevice;
    DxgkGpuVaUpdateQueueInitialize(&TestDevice.GpuVaUpdateQueue);
    InitializeListHead(&TrackedUpdates);

    FenceCurrent = 0;
    Status = Submit(&ContextA, TEST_FENCE, 1, FALSE, 0x1000000, 1);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "an update behind an unreached fence returns 0x%08X", Status);
    HOST_CHECK_MSG(HeldCalls == 0, "the calling thread is held until the fence is reached");
    HOST_CHECK_MSG(AppliedCount == 0 && SignalCount == 0, "the update ran before its fence: %u applied, %u signals", AppliedCount, SignalCount);

    Status = Submit(&ContextA, 0, 0, FALSE, 0x2000000, 1);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a fenceless update of the same context returns 0x%08X", Status);
    HOST_CHECK_MSG(AppliedCount == 0, "a later update of the same context overtook the queued one");

    Status = Submit(&ContextB, TEST_FENCE, 0, FALSE, 0x3000000, 1);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "an update behind a reached fence returns 0x%08X", Status);
    HOST_CHECK_MSG(AppliedCount == 1 && Applied[0] == 0x3000000, "another context's ready update waited on the queued one");
    HOST_CHECK_MSG(SignalCount == 1 && Signals[0] == 1, "the ready update did not signal FenceValue + 1");

    FireWait(0, 1, STATUS_SUCCESS);
    HOST_CHECK_MSG(AppliedCount == 3, "%u updates applied once the fence was reached", AppliedCount);
    HOST_CHECK_MSG(Applied[1] == 0x1000000 && Applied[2] == 0x2000000, "the context's updates ran out of order");
    HOST_CHECK_MSG(SignalCount == 2 && Signals[1] == 2, "the queued update did not signal FenceValue + 1");

    Status = Submit(&ContextA, TEST_FENCE, 5, FALSE, 0x4000000, 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    FireWait(1, 1, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(AppliedCount == 3 && SignalCount == 2, "an update whose wait was cancelled still ran");

    Status = Submit(&ContextA, TEST_FENCE, 9, FALSE, 0x5000000, DXGK_GPUVA_UPDATE_QUEUE_LIMIT + 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(Throttled == 1, "the caller is not held past %u queued operations", DXGK_GPUVA_UPDATE_QUEUE_LIMIT);
    FireWait(2, 1, STATUS_DEVICE_REMOVED);
    Status = Submit(&ContextA, TEST_FENCE, 9, FALSE, 0x6000000, DXGK_GPUVA_UPDATE_QUEUE_LIMIT);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(Throttled == 1, "the caller is held at %u queued operations", DXGK_GPUVA_UPDATE_QUEUE_LIMIT);
    FireWait(3, 1, STATUS_DEVICE_REMOVED);
    
    Status = Submit(&ContextB, TEST_FENCE, 20, FALSE, 0x7000000, 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HandleClosed = TRUE;
    FireWait(4, 20, STATUS_SUCCESS);
    HandleClosed = FALSE;
    HOST_CHECK_MSG(AppliedCount == 4 && Applied[3] == 0x7000000, "the update did not run once its fence was reached");
    HOST_CHECK_MSG(SignalCount == 3 && Signals[2] == 21, "closing the fence handle lost the FenceValue + 1 signal");

    Status = Submit(&ContextB, TEST_FENCE, 30, FALSE, 0x8000000, 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    ProcessExiting = TRUE;
    FireWait(5, 30, STATUS_SUCCESS);
    ProcessExiting = FALSE;
    HOST_CHECK_MSG(AppliedCount == 4, "an update ran in a process that is exiting");

    Status = Submit(&ContextA, TEST_FENCE, 0, FALSE, 0x9000000, 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(AppliedCount == 5 && Applied[4] == 0x9000000, "an update on an empty queue behind a reached fence did not run at once");

    Status = Submit(&ContextB, TEST_FENCE, 40, FALSE, 0xA000000, 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    TestDevice.ExecutionState = D3DKMT_DEVICEEXECUTION_RESET;
    FireWait(ArmedCount - 1, 40, STATUS_SUCCESS);
    HOST_CHECK_MSG(AppliedCount == 5 && SignalCount == 4, "an update ran on a device that stopped while it waited: %u applied, %u signals", AppliedCount, SignalCount);
    Status = Submit(&ContextB, TEST_FENCE, 0, FALSE, 0xB000000, 1);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_REMOVED, "an update on a stopped device returns 0x%08X", Status);
    HOST_CHECK_MSG(AppliedCount == 5 && FenceRefs == 0 && DeviceRefs == 0 && ProcessRefs == 0,
                   "an update refused on a stopped device ran or kept references: %u applied, fence %d device %d process %d",
                   AppliedCount, FenceRefs, DeviceRefs, ProcessRefs);
    TestDevice.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;

    Status = Submit(&ContextA, TEST_FENCE, 50, FALSE, 0xC000000, 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    Status = Submit(&ContextB, TEST_FENCE, 60, FALSE, 0xD000000, 1);
    HOST_CHECK(Status == STATUS_SUCCESS);
    ReachDuringApplyId = 0xC000000;
    ReachDuringApplyWait = ArmedCount - 1;
    ReachDuringApplyValue = 60;
    FireWait(ArmedCount - 2, 50, STATUS_SUCCESS);
    HOST_CHECK_MSG(ReachDuringApplyWait == MAXULONG, "the second fence was not reached while the first update was applied");
    HOST_CHECK_MSG(AppliedCount == 7 && Applied[5] == 0xC000000 && Applied[6] == 0xD000000,
                   "an update whose fence was reached while another one was applied did not run after it: %u applied", AppliedCount);
    HOST_CHECK_MSG(SignalCount == 6 && Signals[4] == 51 && Signals[5] == 61, "the updates applied back to back signalled %u values", SignalCount);

    HOST_CHECK_MSG(UnreferencedWaits == 0, "%u waits for room on a device the caller held no reference to", UnreferencedWaits);
    HOST_CHECK_MSG(IsListEmpty(&TestDevice.GpuVaUpdateQueue.Pending), "updates are left in the queue");
    HOST_CHECK(TestDevice.GpuVaUpdateQueue.QueuedOperations == 0);
    HOST_CHECK(!TestDevice.GpuVaUpdateQueue.Applying);
    HOST_CHECK_MSG(FenceRefs == 0, "%d fence references left", FenceRefs);
    HOST_CHECK_MSG(DeviceRefs == 0 && ProcessRefs == 0, "references left: device %d process %d", DeviceRefs, ProcessRefs);
    HOST_CHECK(Attached == 0);
    HOST_CHECK_MSG(IsListEmpty(&TrackedUpdates), "a finished update is still tracked");
    return HOST_CHECK_DONE();
}
