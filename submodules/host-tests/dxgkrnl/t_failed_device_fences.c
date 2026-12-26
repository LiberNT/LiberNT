/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device that enters an error state signals its monitored fences to the maximum value and keeps them usable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/context.c"
#include <hostrt.h>

#define FENCE_HANDLE 0x40000040
#define KEPT_HANDLE 0x40000080
#define EVENT_HANDLE ((HANDLE)(ULONG_PTR)0x1234)
#define KEPT_EVENT_HANDLE ((HANDLE)(ULONG_PTR)0x1238)

typedef enum _FAILURE
{
    PageFault,
    DmaFault,
    FailedPresent,
    PresentWithoutMemory,
    PresentAfterReset,
    MissingMemory,
    FailureCount
} FAILURE;

typedef struct _TEST_DEVICE
{
    DXGKRNL_DEVICE Device;
    DXGKRNL_SYNC_OBJECT Fence;
    DXGKRNL_SYNC_OBJECT Kept;
    UINT64 FenceWord;
    UINT64 KeptWord;
} TEST_DEVICE;

static const struct
{
    PCSTR Name;
    LONG State;
} Failures[FailureCount] =
{
    { "page fault", D3DKMT_DEVICEEXECUTION_ERROR_DMAPAGEFAULT },
    { "DMA fault", D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT },
    { "failed present", D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT },
    { "present without memory", D3DKMT_DEVICEEXECUTION_ERROR_OUTOFMEMORY },
    { "present after a reset", D3DKMT_DEVICEEXECUTION_RESET },
    { "missing memory", D3DKMT_DEVICEEXECUTION_ERROR_OUTOFMEMORY },
};

DPT_BANK g_DxgPresentTrace;
static POBJECT_TYPE EventType;
POBJECT_TYPE *ExEventObjectType = &EventType;
static DXGKRNL_ADAPTER Adapter;
static LONG AdapterReferences;
static TEST_DEVICE *Current;
static KEVENT Event;
static KEVENT KeptEvent;
static ULONG UpdatesEnded;
static NTSTATUS UpdateStatus;
static PCSTR Case;

BOOLEAN NTAPI DxgkReferenceAdapter(_In_ PDXGKRNL_ADAPTER Referenced) { HOST_CHECK(Referenced == &Adapter); AdapterReferences++; return TRUE; }
VOID NTAPI DxgkDereferenceAdapter(_In_ PDXGKRNL_ADAPTER Referenced) { HOST_CHECK(Referenced == &Adapter); AdapterReferences--; }

VOID
DxgkContextOrderWakeDevice(_Inout_ PDXGKRNL_DEVICE Woken)
{
    HOST_CHECK_MSG(Woken == &Current->Device, "%s: another device is woken", Case);
    HOST_CHECK_MSG(KeGetCurrentIrql() <= APC_LEVEL, "%s: the contexts are woken at IRQL %u", Case, KeGetCurrentIrql());
}

VOID
DxgkContextOrderQueueDeviceWake(_Inout_ PDXGKRNL_DEVICE Woken)
{
    HOST_CHECK_MSG(Woken == &Current->Device, "%s: a fence of another device is signalled", Case);
}

NTSTATUS
DxgkReferenceOwnedHandle(
    _In_ D3DKMT_HANDLE Handle,
    _In_ DXGKRNL_HANDLE_TYPE Type,
    _In_opt_ PEPROCESS OwnerProcess,
    _In_ PDXGKRNL_HANDLE_REFERENCE_ROUTINE ReferenceObject,
    _Out_ PVOID *Object)
{
    PDXGKRNL_SYNC_OBJECT SyncObj = Handle == KEPT_HANDLE ? &Current->Kept : &Current->Fence;

    (void)Type; (void)OwnerProcess;
    HOST_CHECK(Handle == FENCE_HANDLE || Handle == KEPT_HANDLE);
    *Object = NULL;
    if (!ReferenceObject(SyncObj))
        return STATUS_INVALID_HANDLE;
    *Object = SyncObj;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    (void)Access; (void)Type; (void)Mode; (void)Information;
    HOST_CHECK(Handle == EVENT_HANDLE || Handle == KEPT_EVENT_HANDLE);
    *Object = Handle == KEPT_EVENT_HANDLE ? &KeptEvent : &Event;
    return STATUS_SUCCESS;
}

#undef ObDereferenceObject
VOID NTAPI ObDereferenceObject(_In_ PVOID Object) { HOST_CHECK(Object == &Event || Object == &KeptEvent); }
LONG_PTR FASTCALL ObfDereferenceObject(_In_ PVOID Object) { HOST_CHECK(Object == &Event || Object == &KeptEvent); return 1; }

static VOID
AddFence(_Inout_ TEST_DEVICE *Test, _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj, _Inout_ UINT64 *Word, _In_ BOOLEAN NoSignalMaxValueOnTdr)
{
    *Word = 5;
    SyncObj->Device = &Test->Device;
    SyncObj->RefCount = 1;
    SyncObj->PublicType = D3DDDI_MONITORED_FENCE;
    SyncObj->Info.Type = D3DDDI_MONITORED_FENCE;
    SyncObj->Flags.NoSignalMaxValueOnTdr = NoSignalMaxValueOnTdr;
    SyncObj->MonitoredValueKernelVa = Word;
    SyncObj->FenceValue = 5;
    KeInitializeEvent(&SyncObj->CpuEvent, NotificationEvent, FALSE);
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
    ExInitializeRundownProtection(&SyncObj->MonitoredInterruptRundown);
#endif
    InsertTailList(&Test->Device.SyncObjListHead, &SyncObj->DeviceSyncObjListEntry);
}

static VOID
SetUp(_Out_ TEST_DEVICE *Test)
{
    RtlZeroMemory(Test, sizeof(*Test));
    Test->Device.Adapter = &Adapter;
    Test->Device.ReferenceCount = 1;
    Test->Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    KeInitializeEvent(&Test->Device.ReferencesDrainedEvent, NotificationEvent, FALSE);
    ExInitializeFastMutex(&Test->Device.DeviceMutex);
    InitializeListHead(&Test->Device.SyncObjListHead);
    InitializeListHead(&Test->Device.ContextListHead);
    DxgkDeviceWorkCoreInitializeLedger(&Test->Device.WorkLedger, NULL);
    DxgkSyncWaitCoreInitializeRegistry(&Test->Device.SyncWaitRegistry);
    AddFence(Test, &Test->Fence, &Test->FenceWord, FALSE);
    AddFence(Test, &Test->Kept, &Test->KeptWord, TRUE);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    KeInitializeEvent(&KeptEvent, NotificationEvent, FALSE);
    AdapterReferences = 0;
    UpdatesEnded = 0;
}

static NTSTATUS
Wait(_In_ TEST_DEVICE *Test, _In_ D3DKMT_HANDLE Handle, _In_ UINT64 Value)
{
    KeClearEvent(Handle == KEPT_HANDLE ? &KeptEvent : &Event);
    return DxgkSyncObjectCpuWaitBatch(&Test->Device, &Handle, &Value, 1, Handle == KEPT_HANDLE ? KEPT_EVENT_HANDLE : EVENT_HANDLE, FALSE, UserMode);
}

static NTSTATUS
Signal(_In_ TEST_DEVICE *Test, _In_ D3DKMT_HANDLE Handle, _In_ UINT64 Value, _In_ BOOLEAN Rewind)
{
    D3DDDICB_SIGNALFLAGS Flags = { 0 };

    Flags.AllowFenceRewind = Rewind;
    return DxgkSyncObjectCpuSignalBatch(&Test->Device, &Handle, &Value, 1, Flags);
}

static VOID
NTAPI
UpdateReached(_Inout_ PDXGK_SYNC_WAIT_CORE_REQUEST Request, _In_ NTSTATUS Status, _In_opt_ PVOID Context)
{
    HOST_CHECK(Context == Request);
    UpdatesEnded++;
    UpdateStatus = Status;
}

static VOID
Fail(_In_ TEST_DEVICE *Test, _In_ FAILURE Failure)
{
    KIRQL OldIrql;

    /* A miniport reports its faults to the completion DPC */
    KeRaiseIrql(Failure == MissingMemory ? PASSIVE_LEVEL : DISPATCH_LEVEL, &OldIrql);
    switch (Failure)
    {
        case PageFault:
            HOST_CHECK_MSG(DxgkDeviceSetPageFaultExecutionState(&Test->Device), "%s: the device did not fail", Case);
            break;
        case DmaFault:
            HOST_CHECK_MSG(DxgkDeviceSetDmaFaultExecutionState(&Test->Device), "%s: the device did not fail", Case);
            break;
        case FailedPresent:
            DxgkDeviceCompletePresent(&Test->Device, NULL, STATUS_IO_DEVICE_ERROR);
            break;
        case PresentWithoutMemory:
            DxgkDeviceCompletePresent(&Test->Device, NULL, STATUS_NO_MEMORY);
            break;
        case PresentAfterReset:
            DxgkDeviceCompletePresent(&Test->Device, NULL, STATUS_GRAPHICS_ADAPTER_WAS_RESET);
            break;
        default:
            DxgkDeviceSetExecutionState(&Test->Device, D3DKMT_DEVICEEXECUTION_ERROR_OUTOFMEMORY);
            break;
    }
    KeLowerIrql(OldIrql);
}

static VOID
CheckFences(_In_ TEST_DEVICE *Failed)
{
    NTSTATUS Status;

    Status = Wait(Failed, FENCE_HANDLE, 9);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: a wait of the failed device returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(KeReadStateEvent(&Event), "%s: a wait of the failed device does not end", Case);
    Status = Signal(Failed, FENCE_HANDLE, 3, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: a signal of a moved fence returns 0x%08X", Case, Status);
    Status = Signal(Failed, FENCE_HANDLE, 9, TRUE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: rewinding a moved fence returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(Failed->FenceWord == ~0ull && (UINT64)Failed->Fence.FenceValue == ~0ull, "%s: a signal took the moved fence back to 0x%llx", Case, (unsigned long long)Failed->FenceWord);

    Status = Signal(Failed, KEPT_HANDLE, 7, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: a signal of a kept fence returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(Failed->KeptWord == 7 && !KeReadStateEvent(&KeptEvent), "%s: a kept fence is at 0x%llx", Case, (unsigned long long)Failed->KeptWord);
    Status = Signal(Failed, KEPT_HANDLE, 9, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: a signal of a kept fence returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(Failed->KeptWord == 9 && KeReadStateEvent(&KeptEvent), "%s: the signal did not end the wait of a kept fence", Case);
    Status = Wait(Failed, KEPT_HANDLE, 12);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && !KeReadStateEvent(&KeptEvent), "%s: a later wait of a kept fence returns 0x%08X", Case, Status);
    Status = Signal(Failed, KEPT_HANDLE, 8, FALSE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER && Failed->KeptWord == 9, "%s: a kept fence goes backwards: 0x%08X", Case, Status);
    Status = Signal(Failed, KEPT_HANDLE, 12, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && KeReadStateEvent(&KeptEvent), "%s: the later wait of a kept fence did not end", Case);
}

static VOID
TestFailure(_In_ FAILURE Failure)
{
    static TEST_DEVICE Failed;
    static TEST_DEVICE Untouched;
    static DXGKRNL_FENCE_WAIT Update;
    BOOLEAN Reached;
    NTSTATUS Status;

    Case = Failures[Failure].Name;
    SetUp(&Untouched);
    SetUp(&Failed);
    Current = &Failed;
    Status = Wait(&Failed, FENCE_HANDLE, 9);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: wait 0x%08X", Case, Status);
    Status = Wait(&Failed, KEPT_HANDLE, 9);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: wait of a kept fence 0x%08X", Case, Status);
    HOST_CHECK_MSG(!KeReadStateEvent(&Event) && !KeReadStateEvent(&KeptEvent), "%s: a wait ended before the failure", Case);
    Status = DxgkSyncObjectArmFenceWait(&Failed.Device, &Failed.Kept, 9, &Update, UpdateReached, &Update.CoreRequest, &Reached);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && !Reached, "%s: the wait of an address space update 0x%08X", Case, Status);

    Fail(&Failed, Failure);
    HOST_CHECK_MSG(Failed.Device.ExecutionState == Failures[Failure].State, "%s: state %d", Case, Failed.Device.ExecutionState);
    HostRunWorkItems();
    HOST_CHECK_MSG(KeReadStateEvent(&Event), "%s: the pending wait never ends", Case);
    HOST_CHECK_MSG(Failed.FenceWord == ~0ull, "%s: the fence page reads 0x%llx", Case, (unsigned long long)Failed.FenceWord);
    HOST_CHECK_MSG((UINT64)Failed.Fence.FenceValue == ~0ull, "%s: the fence is at 0x%llx", Case, (unsigned long long)Failed.Fence.FenceValue);
    HOST_CHECK_MSG(Failed.KeptWord == 5 && Failed.Kept.FenceValue == 5, "%s: a NoSignalMaxValueOnTdr fence moved", Case);
    HOST_CHECK_MSG(!KeReadStateEvent(&KeptEvent), "%s: the failure ended the wait of a NoSignalMaxValueOnTdr fence", Case);
    HOST_CHECK_MSG(UpdatesEnded == 1 && UpdateStatus == STATUS_DEVICE_REMOVED, "%s: %u address space updates ended, 0x%08X", Case, UpdatesEnded, UpdateStatus);
    HOST_CHECK_MSG(Untouched.FenceWord == 5 && Untouched.Device.ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE, "%s: another device changed", Case);
    CheckFences(&Failed);

    HOST_CHECK_MSG(!DxgkDeviceSetPageFaultExecutionState(&Failed.Device), "%s: the device failed twice", Case);
    HostRunWorkItems();
    HOST_CHECK_MSG(Failed.Device.ExecutionState == Failures[Failure].State, "%s: a later fault replaced the state with %d", Case, Failed.Device.ExecutionState);
    HOST_CHECK_MSG(UpdatesEnded == 1, "%s: an address space update ended twice", Case);
    HOST_CHECK_MSG(Failed.Device.ReferenceCount == 1, "%s: %d device references are left", Case, Failed.Device.ReferenceCount);
    HOST_CHECK_MSG(AdapterReferences == 0, "%s: %d adapter references are left", Case, AdapterReferences);
    HOST_CHECK_MSG(Failed.Fence.RefCount == 1 && Failed.Kept.RefCount == 1, "%s: fence references are left", Case);

    /* Only a stopped device refuses its fences */
    Status = Wait(&Failed, KEPT_HANDLE, 20);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: wait before the stop 0x%08X", Case, Status);
    DxgkDeviceSetExecutionState(&Failed.Device, D3DKMT_DEVICEEXECUTION_STOPPED);
    HOST_CHECK_MSG(KeReadStateEvent(&KeptEvent), "%s: the stop left a wait pending", Case);
    Status = Wait(&Failed, KEPT_HANDLE, 20);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_REMOVED && KeReadStateEvent(&KeptEvent), "%s: a wait of a stopped device returns 0x%08X", Case, Status);
    Status = Signal(&Failed, KEPT_HANDLE, 20, FALSE);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_REMOVED && Failed.KeptWord == 12, "%s: a signal of a stopped device returns 0x%08X", Case, Status);
    HostRunWorkItems();
    HOST_CHECK_MSG(Failed.Kept.RefCount == 1, "%s: fence references are left after the stop", Case);
}

/* The state changes at once, the fences follow at PASSIVE_LEVEL: a wait between the two must not be refused */
static VOID
TestWaitBeforeSignal(_In_ FAILURE Failure)
{
    static TEST_DEVICE Failed;
    NTSTATUS Status;

    Case = Failures[Failure].Name;
    SetUp(&Failed);
    Current = &Failed;
    Fail(&Failed, Failure);
    Status = Wait(&Failed, FENCE_HANDLE, 9);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: a wait right after the failure returns 0x%08X", Case, Status);
    HostRunWorkItems();
    HOST_CHECK_MSG(KeReadStateEvent(&Event), "%s: a wait right after the failure never ends", Case);
    HOST_CHECK_MSG(Failed.Fence.RefCount == 1, "%s: fence references are left", Case);
}

/* Nothing may touch a closing device from a work item: the close ends its waits itself */
static VOID
TestClosingDevice(_In_ FAILURE Failure, _In_ BOOLEAN FailFirst)
{
    static TEST_DEVICE Closing;
    NTSTATUS Status;

    Case = Failures[Failure].Name;
    SetUp(&Closing);
    Current = &Closing;
    Status = Wait(&Closing, FENCE_HANDLE, 9);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: wait 0x%08X", Case, Status);
    if (FailFirst)
        Fail(&Closing, Failure);
    DxgkDeviceBeginDestroy(&Closing.Device);
    HOST_CHECK_MSG(KeReadStateEvent(&Event), "%s: closing the device leaves its wait pending", Case);
    if (!FailFirst)
        Fail(&Closing, Failure);
    HOST_CHECK_MSG(FailFirst || Closing.Device.ReferenceCount == 1, "%s: a closing device is referenced", Case);
    HostRunWorkItems();
    HOST_CHECK_MSG(Closing.Device.ReferenceCount == 1, "%s: %d references of the closing device are left", Case, Closing.Device.ReferenceCount);
    HOST_CHECK_MSG(AdapterReferences == 0, "%s: %d adapter references are left", Case, AdapterReferences);
    HOST_CHECK_MSG(Closing.Fence.RefCount == 1, "%s: fence references are left", Case);
}

int main(void)
{
    FAILURE Failure;

    for (Failure = PageFault; Failure < FailureCount; ++Failure)
    {
        TestFailure(Failure);
        TestWaitBeforeSignal(Failure);
        TestClosingDevice(Failure, TRUE);
        TestClosingDevice(Failure, FALSE);
    }
    return HOST_CHECK_DONE();
}
