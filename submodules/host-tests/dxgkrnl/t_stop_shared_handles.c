/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program's shared resource handle does not keep a stopping adapter waiting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include "drivers/directx/dxgkrnl/residency_core.c"
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"
#include "drivers/directx/dxgkrnl/d3dkmt.c"
#include <hostrt.h>

VOID DxgkGpuVaReapRetiredPageTables(PDXGKRNL_ADAPTER Adapter, BOOLEAN Force)
{
    HOST_CHECK(Force && Adapter->MiniportDeviceStopped);
    while (Adapter->RetiredPageTables.Next != NULL)
        ExFreePool(CONTAINING_RECORD(PopEntryList(&Adapter->RetiredPageTables), DXGKRNL_GPUVA_PAGE_TABLE, RetiredListEntry));
}

static VOID RetirePageTable(PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table = ExAllocatePoolZero(NonPagedPool, sizeof(*Table), TAG_VIDMM_ALLOC);

    HOST_CHECK(Table != NULL);
    PushEntryList(&Adapter->RetiredPageTables, &Table->RetiredListEntry);
}

static DXGKRNL_SHARED_RESOURCE_OBJECT Shared[3];
static ULONG SharedCount;
static OBJECT_TYPE SharedType;
static ULONG Handles;

/* With no queued work left, only a program can still release something. */
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    (void)WaitMode; (void)Alertable; (void)Interval;
    if (HostRunWorkItems() != 0)
        return STATUS_SUCCESS;
    HOST_CHECK_MSG(FALSE, "the teardown waits for a program to close its handle");
    exit(HOST_CHECK_DONE());
}

NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES ObjectAttributes,
                              KPROCESSOR_MODE AccessMode, PVOID ParseContext, ULONG ObjectSize, ULONG PagedPoolCharge,
                              ULONG NonPagedPoolCharge, PVOID *Object)
{
    (void)ProbeMode; (void)ObjectAttributes; (void)AccessMode; (void)ParseContext; (void)PagedPoolCharge;
    (void)NonPagedPoolCharge;
    HOST_CHECK(Type == &SharedType && ObjectSize == sizeof(Shared[0]) && SharedCount < ARRAYSIZE(Shared));
    *Object = &Shared[SharedCount++];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObInsertObject(PVOID Object, PACCESS_STATE AccessState, ACCESS_MASK DesiredAccess, ULONG References,
                              PVOID *NewObject, PHANDLE Handle)
{
    (void)AccessState; (void)DesiredAccess; (void)References; (void)NewObject;
    *Handle = (HANDLE)(ULONG_PTR)(((PDXGKRNL_SHARED_RESOURCE_OBJECT)Object - Shared + 1) * 4);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObCreateObjectType(PUNICODE_STRING TypeName, POBJECT_TYPE_INITIALIZER Initializer,
                                  PVOID SecurityDescriptor, POBJECT_TYPE *Type)
{
    (void)TypeName; (void)Initializer; (void)SecurityDescriptor;
    *Type = &SharedType;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE Type,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    (void)DesiredAccess; (void)AccessMode; (void)Information;
    HOST_CHECK(Type == &SharedType);
    *Object = &Shared[(ULONG_PTR)Handle / 4 - 1];
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    (void)Object;
    return 1;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Adapter) { return Adapter->MiniportContext != NULL; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { return Adapter->MiniportContext != NULL; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; }
BOOLEAN DxgkReserveKmdCall(PDXGKRNL_ADAPTER Adapter) { return DxgkAcquireKmdCall(Adapter); }
VOID DxgkReleaseReservedKmdCall(PDXGKRNL_ADAPTER Adapter) { DxgkReleaseKmdCall(Adapter); }

VOID DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; }

/* Without its thread, the memory manager retires a batch in place. */
NTSTATUS NTAPI PsCreateSystemThread(PHANDLE Thread, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE Process, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID Context)
{
    (void)Thread; (void)DesiredAccess; (void)ObjectAttributes; (void)Process; (void)ClientId; (void)StartRoutine;
    (void)Context;
    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS DxgkSyncSharedObjectsInitialize(VOID) { return STATUS_SUCCESS; }
NTSTATUS DxgkSwapChainInitialize(VOID) { return STATUS_SUCCESS; }
NTSTATUS DxgkCompositionSurfaceInitialize(VOID) { return STATUS_SUCCESS; }

static PDXGKVMM_RESOURCE NewResource(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device)
{
    PDXGKVMM_RESOURCE Resource = ExAllocatePoolZero(NonPagedPool, sizeof(*Resource), TAG_VIDMM_RESOURCE);
    PDXGKVMM_ALLOCATION Allocation = ExAllocatePoolZero(NonPagedPool, sizeof(*Allocation), TAG_VIDMM_ALLOC);

    HOST_CHECK(Resource != NULL && Allocation != NULL);
    DxgkpVidMmInitializeResourceLifetime(Resource);
    InitializeListHead(&Resource->AllocationList);
    InitializeListHead(&Resource->ShareHashEntry);
    InitializeListHead(&Resource->SharedAccessList);
    Resource->Adapter = Adapter;
    Resource->Device = Device;
    Resource->Shareable = TRUE;
    Resource->NtSecuritySharing = TRUE;
    Handles += 4;
    Resource->Handle = 0x40000000 + Handles;
    Resource->GlobalShareHandle = Resource->Handle + 1;

    DxgkpVidMmInitializeAllocationLifetime(Allocation);
    KeInitializeMutex(&Resource->ResourceOperationLock, 0);
    KeInitializeMutex(&Resource->MiniportResourceLock, 0);
    KeInitializeMutex(&Allocation->ResidencyLock, 0);
    Allocation->Magic = DXGKVMM_ALLOCATION_MAGIC;
    Allocation->Adapter = Adapter;
    Allocation->Device = Device;
    Allocation->Resource = Resource;
    Allocation->Handle = Resource->Handle + 2;
    InsertTailList(&Resource->AllocationList, &Allocation->ResourceEntry);
    Resource->AllocationCount = 1;
    InterlockedIncrement(&Resource->ReferenceCount);
    DxgkpVidMmTrackBacking(Adapter);
    DxgkpVidMmTrackBacking(Adapter);

    ExAcquireFastMutex(&DxgkVidMmResourceListLock);
    DxgkpVidMmPublishResourceLocked(Resource);
    ExAcquireFastMutex(&DxgkVidMmAllocationListLock);
    DxgkpVidMmPublishAllocationLocked(Allocation);
    ExReleaseFastMutex(&DxgkVidMmAllocationListLock);
    ExReleaseFastMutex(&DxgkVidMmResourceListLock);
    return Resource;
}

static ULONGLONG Share(PDXGKVMM_RESOURCE Resource)
{
    RXGK_SHAREOBJECTS_PACKET Packet = {0};
    NTSTATUS Status;

    Packet.Size = RXGK_SHAREOBJECTS_PACKET_V3_SIZE;
    Packet.Version = RXGK_SHAREOBJECTS_PACKET_VERSION_3;
    Packet.ObjectCount = 1;
    Packet.ObjectHandles[0] = Resource->Handle;
    Packet.ObjectAttributesPresent = 1;
    Status = DxgkpShareObjects(&Packet);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "sharing returned %#x", (unsigned)Status);
    return Packet.SharedNtHandle;
}

static NTSTATUS Resolve(ULONGLONG Handle)
{
    RXGK_RESOLVESHAREDRESOURCENTHANDLE_PACKET Packet = {0};

    Packet.Size = RXGK_RESOLVESHAREDRESOURCENTHANDLE_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.NtHandle = Handle;
    return DxgkpResolveSharedResourceNtHandle(&Packet);
}

static VOID Stop(PDXGKRNL_ADAPTER Adapter, BOOLEAN Removed)
{
    Adapter->MiniportDeviceStopped = TRUE;
    Adapter->MiniportRemoveDeviceComplete = Removed;
    DxgkVidMmTeardownAdapter(Adapter);
    HOST_CHECK(Adapter->VidMmBackingCount == 0);
}

static VOID StopWithHandles(BOOLEAN Removed)
{
    static DXGKRNL_MINIPORT_CONTEXT Miniport;
    static DXGKRNL_ADAPTER Stopping, Other;
    static DXGKRNL_DEVICE StoppingDevice, OtherDevice;
    ULONGLONG First, Second, Kept;
    ULONG Allocations;
    ULONG Index;

    SharedCount = 0;
    RtlZeroMemory(&Stopping, sizeof(Stopping));
    RtlZeroMemory(&Other, sizeof(Other));
    Stopping.MiniportContext = Other.MiniportContext = &Miniport;
    StoppingDevice.Adapter = &Stopping;
    OtherDevice.Adapter = &Other;
    KeInitializeEvent(&Stopping.VidMmBackingsDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Stopping.VidMmDestroyWorkersDrainedEvent, NotificationEvent, TRUE);
    ExInitializeFastMutex(&Stopping.RetiredBackingLock);
    InitializeListHead(&Stopping.RetiredBackingListHead);
    ExInitializeFastMutex(&Other.RetiredBackingLock);
    InitializeListHead(&Other.RetiredBackingListHead);
    KeInitializeEvent(&Other.VidMmBackingsDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Other.VidMmDestroyWorkersDrainedEvent, NotificationEvent, TRUE);
    StoppingDevice.OwnerProcess = OtherDevice.OwnerProcess = PsGetCurrentProcess();
    Allocations = HostPoolAllocations - HostPoolFrees;

    First = Share(NewResource(&Stopping, &StoppingDevice));
    Kept = Share(NewResource(&Other, &OtherDevice));
    Second = Share(NewResource(&Stopping, &StoppingDevice));
    HOST_CHECK(NT_SUCCESS(Resolve(First)) && NT_SUCCESS(Resolve(Second)) && NT_SUCCESS(Resolve(Kept)));

    RetirePageTable(&Stopping);
    RetirePageTable(&Stopping);
    RetirePageTable(&Other);
    Stop(&Stopping, Removed);
    HOST_CHECK_MSG(Stopping.RetiredPageTables.Next == NULL, "the stop leaves page tables of processes that are gone");
    HOST_CHECK(Other.RetiredPageTables.Next != NULL);
    HOST_CHECK_MSG(Resolve(First) == STATUS_INVALID_HANDLE, "a handle still opens the first resource of a stopped adapter");
    HOST_CHECK_MSG(Resolve(Second) == STATUS_INVALID_HANDLE, "a handle still opens the second resource of a stopped adapter");
    HOST_CHECK_MSG(NT_SUCCESS(Resolve(Kept)), "the handle of another adapter's resource was lost");
    HOST_CHECK(Other.VidMmBackingCount == 2);

    for (Index = 0; Index < SharedCount; ++Index)
        DxgkpDeleteSharedResourceObject(&Shared[Index]);
    HOST_CHECK(Other.VidMmBackingCount == 2);
    Stop(&Other, TRUE);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocations, "%lu pool blocks were left",
                   (unsigned long)(HostPoolAllocations - HostPoolFrees - Allocations));
}

int main(void)
{
    DxgkpVidMmEnsureGlobalsInitialized();
    HOST_CHECK(NT_SUCCESS(DxgkSharedObjectsInitialize()));
    StopWithHandles(FALSE);
    StopWithHandles(TRUE);
    return HOST_CHECK_DONE();
}
