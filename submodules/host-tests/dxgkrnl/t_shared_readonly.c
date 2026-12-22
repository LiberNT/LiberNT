/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify creator and shared allocation access at miniport, GPU VA and user MDL boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/gpuva_core.c"
#include "drivers/directx/dxgkrnl/gpuva.c"
#include "drivers/directx/dxgkrnl/d3dkmt.c"
#include "drivers/directx/dxgkrnl/vidpn.c"
#include <hostrt.h>

static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_DEVICE Creator, Consumer;
static DXGK_OPENALLOCATIONFLAGS Received;
static ULONG Priority, Opens;
static UCHAR Pixels[4096], ReadView[4096];

static DXGKRNL_SHARED_RESOURCE_OBJECT SharedObject;
static ULONG Lookups, Maps, KeyedHandles, SyncHandles;

NTSTATUS
DxgkKeyedMutexOpenNtShared(PDXGKRNL_KEYED_MUTEX Mutex, PVOID Private, ULONG Size,
                           KPROCESSOR_MODE Mode, D3DKMT_HANDLE *Handle)
{
    HOST_CHECK(Mutex == SharedObject.KeyedMutex && !Private && !Size && Mode == KernelMode);
    *Handle = 37;
    ++KeyedHandles;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkSyncOpenNtShared(PDXGKRNL_SYNC_OBJECT Sync, D3DKMT_HANDLE Device, D3DKMT_HANDLE *Handle)
{
    HOST_CHECK(Sync == SharedObject.SyncObject && Device == 2 && KeyedHandles == 1);
    *Handle = 38;
    ++SyncHandles;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
DxgkDestroySynchronizationObject(D3DKMT_DESTROYSYNCHRONIZATIONOBJECT *Destroy)
{
    HOST_CHECK(Destroy->hSyncObject == 38 && SyncHandles == 1);
    --SyncHandles;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkDestroyKeyedMutex(const D3DKMT_DESTROYKEYEDMUTEX *Destroy)
{
    HOST_CHECK(Destroy->hKeyedMutex == 37 && KeyedHandles == 1 && !SyncHandles);
    --KeyedHandles;
    return STATUS_SUCCESS;
}

PDXGKRNL_DEVICE DxgkLookupDeviceByHandle(D3DKMT_HANDLE Handle, PDXGKRNL_ADAPTER *Owner)
{
    HOST_CHECK(Handle == 2);
    *Owner = &Adapter;
    return &Consumer;
}

VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE Device) { HOST_CHECK(Device == &Consumer); }

NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Desired, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                          PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    ++Lookups;
    HOST_CHECK(Type == DxgkSharedResourceObjectType && Mode == UserMode && !Desired);
    HOST_CHECK(Information != NULL);
    if (Handle != (HANDLE)12 && Handle != (HANDLE)16)
        return STATUS_INVALID_HANDLE;
    if (Information)
        Information->GrantedAccess = STANDARD_RIGHTS_READ | (Handle == (HANDLE)16 ? SHARED_ALLOCATION_WRITE : 0);
    *Object = &SharedObject;
    ObReferenceObject(*Object);
    return STATUS_SUCCESS;
}

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }

NTSTATUS
DxgkReferenceOwnedDeviceByHandle(D3DKMT_HANDLE Handle, PEPROCESS Process, PDXGKRNL_ADAPTER *Owner,
                                PDXGKRNL_DEVICE *Device)
{
    HOST_CHECK(Process == Consumer.OwnerProcess);
    *Device = DxgkLookupDeviceByHandle(Handle, Owner);
    return STATUS_SUCCESS;
}

BOOLEAN DxgkBeginKmdTransactionPastMonitorPower(PDXGKRNL_ADAPTER Owner) { return Owner == &Adapter; }
BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Owner) { return Owner == &Adapter; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Owner) { HOST_CHECK(Owner == &Adapter); }
BOOLEAN DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER Owner) { return Owner == &Adapter; }
VOID DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER Owner) { HOST_CHECK(Owner == &Adapter); }

static NTSTATUS APIENTRY
Open(HANDLE Device, const DXGKARG_OPENALLOCATION *Args)
{
    HOST_CHECK(Device == &Creator || Device == &Consumer);
    HOST_CHECK(Args->NumAllocations == 1 && !Args->Flags.Reserved);
    Received = Args->Flags;
    Args->pOpenAllocation->hDeviceSpecificAllocation = Device;
    ++Opens;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
Close(HANDLE Device, const DXGKARG_CLOSEALLOCATION *Args)
{
    return STATUS_SUCCESS;
}

PVOID NTAPI
MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE Mode, MEMORY_CACHING_TYPE Cache,
                             PVOID Address, ULONG BugCheck, ULONG MapPriority)
{
    HOST_CHECK(Mode == UserMode && !Address && !BugCheck);
    ++Maps;
    Priority = MapPriority;
    HOST_CHECK(MmGetMdlVirtualAddress(Mdl) == Pixels);
    return (MapPriority & MdlMappingNoWrite) ? ReadView : Pixels;
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    HOST_CHECK(Address == Pixels);
    Physical.QuadPart = 0x300000;
    return Physical;
}

BOOLEAN
DxgkPagingOperationSupported(PDXGKRNL_ADAPTER Owner, DXGKRNL_PAGING_OP_TYPE Type)
{
    return FALSE;
}

static VOID
CheckGpuVa(PDXGKVMM_ALLOCATION Binding, PDXGKVMM_ALLOCATION Backing, BOOLEAN ReadOnly, BOOLEAN RequirePte)
{
    DXGKRNL_PROCESS Process = {0};
    DXGKRNL_GPUVA_PAGE_TABLE Leaf = {0};
    DXGK_PTE Entries[512] = {0};
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = {0};
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Ops[2] = {0};
    const D3DGPU_VIRTUAL_ADDRESS Base = 0x100000;
    DXGK_PTE *Pte = &Entries[Base / GPUVA_PAGE_SIZE];
    D3DGPU_VIRTUAL_ADDRESS Va;
    LONG LogicalRefs = Binding->LogicalReferenceCount;
    LONG BackingRefs = Backing->ReferenceCount;
    NTSTATUS Status, Expected = ReadOnly ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;

    Process.Adapter = &Adapter;
    Binding->Device->ProcessRecord = &Process;
    GpuVaInitializeRanges(&Process);
    InitializeListHead(&Process.GpuVaPinList);
    ExInitializeFastMutex(&Process.GpuVaLock);
    Process.hRootPageTable = &Leaf;
    Leaf.EntryCount = RTL_NUMBER_OF(Entries);
    Leaf.Entries = Entries;
    Adapter.GpuMmuCaps.ReadOnlyMemorySupported = FALSE;
    Status = DxgkGpuVaMap(&Adapter, &Process, Backing, Binding->Handle, 0, Base, 0, 0, GPUVA_PAGE_SIZE,
                           Protection, 0, 0, &Va);
    HOST_CHECK(Status == (RequirePte ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS));
    if (RequirePte)
    {
        HOST_CHECK(!Va && !Pte->Valid && !Process.GpuVaRangeCount);
        Status = DxgkGpuVaReserve(&Process, Base, 0, 0, GPUVA_PAGE_SIZE,
                                  D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Va);
        HOST_CHECK(Status == STATUS_SUCCESS && Va == Base);
        Ops[0].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT;
        Ops[0].MapProtect.BaseAddress = Base;
        Ops[0].MapProtect.SizeInBytes = GPUVA_PAGE_SIZE;
        Ops[0].MapProtect.hAllocation = Binding->Handle;
        HOST_CHECK(DxgkGpuVaValidateUpdate(&Adapter, &Process, Ops, 1) == STATUS_NOT_SUPPORTED);
        HOST_CHECK(DxgkGpuVaApplyUpdate(&Adapter, &Process, Ops, 1) == STATUS_NOT_SUPPORTED);
        HOST_CHECK(!Pte->Valid && Process.GpuVaRangeCount == 1 && !Process.GpuVaTotalMapped);
        HOST_CHECK(DxgkGpuVaFree(&Process, Base, GPUVA_PAGE_SIZE) == STATUS_SUCCESS);
    }
    else
    {
        HOST_CHECK(Va == Base && Pte->Valid && !Pte->ReadOnly);
        HOST_CHECK(DxgkGpuVaFree(&Process, Base, GPUVA_PAGE_SIZE) == STATUS_SUCCESS);
    }
    Adapter.GpuMmuCaps.ReadOnlyMemorySupported = TRUE;
    Protection.Write = 1;
    Status = DxgkGpuVaMap(&Adapter, &Process, Backing, Binding->Handle, 0, 0, 0, 0, GPUVA_PAGE_SIZE,
                           Protection, 0, Base, &Va);
    HOST_CHECK(Status == Expected);
    if (ReadOnly)
    {
        HOST_CHECK(!Va && !Pte->Valid && !Process.GpuVaRangeCount && !Process.GpuVaTotalMapped);
        HOST_CHECK(Binding->LogicalReferenceCount == LogicalRefs && Backing->ReferenceCount == BackingRefs);
    }
    else
        HOST_CHECK(Va == Base && Pte->Valid && !Pte->ReadOnly);

    Protection.Write = 0;
    Status = DxgkGpuVaMap(&Adapter, &Process, Backing, Binding->Handle, 0, Base, 0, 0, GPUVA_PAGE_SIZE,
                           Protection, 0, 0, &Va);
    HOST_CHECK(Status == STATUS_SUCCESS && Va == Base && Pte->Valid && Pte->ReadOnly);
    Ops[0].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT;
    Ops[0].MapProtect.BaseAddress = Base;
    Ops[0].MapProtect.SizeInBytes = GPUVA_PAGE_SIZE;
    Ops[0].MapProtect.hAllocation = Binding->Handle;
    HOST_CHECK(DxgkGpuVaApplyUpdate(&Adapter, &Process, Ops, 1) == STATUS_SUCCESS);
    Ops[1] = Ops[0];
    Ops[1].MapProtect.Protection.Write = 1;
    HOST_CHECK(DxgkGpuVaValidateUpdate(&Adapter, &Process, Ops, 2) == Expected);
    HOST_CHECK(DxgkGpuVaApplyUpdate(&Adapter, &Process, Ops, 2) == Expected);
    HOST_CHECK(Pte->Valid && Pte->ReadOnly == ReadOnly);
    Ops[0].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP;
    Ops[0].Map.BaseAddress = Base;
    Ops[0].Map.SizeInBytes = GPUVA_PAGE_SIZE;
    Ops[0].Map.hAllocation = Binding->Handle;
    HOST_CHECK(DxgkGpuVaApplyUpdate(&Adapter, &Process, Ops, 1) == Expected);
    HOST_CHECK(Pte->Valid && Pte->ReadOnly == ReadOnly);
    HOST_CHECK(DxgkGpuVaFree(&Process, Base, GPUVA_PAGE_SIZE) == STATUS_SUCCESS);
    HOST_CHECK(!Process.GpuVaRangeCount && !Process.GpuVaTotalMapped && !Pte->Valid);
    HOST_CHECK(Binding->LogicalReferenceCount == LogicalRefs && Backing->ReferenceCount == BackingRefs);
    Binding->Device->ProcessRecord = NULL;
}

static VOID
ReleaseOpen(PDXGKVMM_RESOURCE Opened)
{
    PDXGKVMM_ALLOCATION Alias = Opened->OpenAllocations[0];

    ExAcquireFastMutex(&DxgkVidMmResourceListLock);
    DxgkpVidMmUnpublishResourceLocked(Opened);
    ExReleaseFastMutex(&DxgkVidMmResourceListLock);
    ExAcquireFastMutex(&DxgkVidMmAllocationListLock);
    DxgkpVidMmUnpublishAllocationLocked(Alias);
    ExReleaseFastMutex(&DxgkVidMmAllocationListLock);
    DxgkpVidMmDereferenceOpenBindingGroup(Alias->OpenBindingGroup);
    DxgkVidMmDereferenceAllocation(Alias->BackingAllocation);
    DxgkVidMmDereferenceResource(Opened->BackingResource);
    ExFreePool(Alias);
    ExFreePool(Opened->OpenAllocations);
    ExFreePool(Opened->OpenBindingScratch);
    ExFreePool(Opened);
    DxgkpVidMmReleaseBacking(&Adapter);
}

static VOID
CheckOpen(BOOLEAN ReadOnly, BOOLEAN NtShare, BOOLEAN ReadOnlyHandle)
{
    DXGKVMM_RESOURCE Resource = {0}, *Opened = NULL;
    DXGKVMM_ALLOCATION Allocation = {0}, *Backing = &Allocation, *Resolved;
    D3DKMT_CREATEALLOCATION Create = {0};
    D3DDDI_ALLOCATIONINFO Info = {0};
    BOOLEAN Standard, Rollback, ResolvedReadOnly;
    BOOLEAN AliasReadOnly = ReadOnly || ReadOnlyHandle;
    HANDLE Alias;
    PVOID Address;
    NTSTATUS Status;

    Opens = Priority = Lookups = Maps = 0;
    Create.Flags.CreateResource = Create.Flags.CreateShared = 1;
    Create.Flags.ReadOnly = ReadOnly;
    Create.Flags.NtSecuritySharing = NtShare;
    Create.NumAllocations = 1;
    Create.pAllocationInfo = &Info;
    HOST_CHECK(DxgkpValidateCreateAllocationFlags(&Create.Flags, DXGK_CAPS_CORE_LEVEL_WDDM_2_0,
                                                  TRUE, &Standard) == STATUS_SUCCESS);
    DxgkpVidMmInitializeResourceLifetime(&Resource);
    Resource.Adapter = &Adapter;
    Resource.Device = &Creator;
    Resource.Shareable = TRUE;
    Resource.NtSecuritySharing = NtShare;
    Resource.Handle = 78;
    Resource.GlobalShareHandle = 73;
    Resource.AllocationCount = 1;
    InitializeListHead(&Resource.AllocationList);
    InitializeListHead(&Resource.SharedAccessList);
    ExAcquireFastMutex(&DxgkVidMmResourceListLock);
    DxgkpVidMmPublishResourceLocked(&Resource);
    ExReleaseFastMutex(&DxgkVidMmResourceListLock);
    DxgkpVidMmInitializeAllocationLifetime(&Allocation);
    KeInitializeMutex(&Allocation.ResidencyLock, 0);
    Allocation.Device = &Creator;
    Allocation.Adapter = &Adapter;
    Allocation.Magic = DXGKVMM_ALLOCATION_MAGIC;
    Allocation.Handle = Info.hAllocation = 71;
    Allocation.Resource = &Resource;
    InsertTailList(&Resource.AllocationList, &Allocation.ResourceEntry);
    Allocation.SystemMemory = Pixels;
    Allocation.Size = sizeof(Pixels);
    Allocation.Initializing = TRUE;
    ExAcquireFastMutex(&DxgkVidMmAllocationListLock);
    DxgkpVidMmPublishAllocationLocked(&Allocation);
    ExReleaseFastMutex(&DxgkVidMmAllocationListLock);
    Status = DxgkpVidMmOpenCreatorAllocations(&Adapter, &Creator, &Create, DxgkpAllocationInfoVersion1, &Rollback);
    HOST_CHECK(Status == STATUS_SUCCESS && !Rollback && Opens == 1);
    HOST_CHECK(Received.Create && Received.ReadOnly == ReadOnly);
    HOST_CHECK(DxgkpVidMmCommitInitializingAllocations(&Adapter, &Creator, &Create,
                                                       DxgkpAllocationInfoVersion1) == STATUS_SUCCESS);
    D3DKMT_OPENRESOURCE Request = {0};
    D3DDDI_OPENALLOCATIONINFO Entry = {0};
    Request.hDevice = 2;
    Request.hGlobalShare = Resource.GlobalShareHandle;
    Request.NumAllocations = 1;
    Request.pOpenAllocationInfo = &Entry;
    if (NtShare)
    {
        RXGK_OPENSHAREDBUNDLE_PACKET Bundle = {0};
        Bundle.Size = sizeof(Bundle);
        Bundle.Version = RXGK_WDDM_PACKET_VERSION_1;
        Bundle.hDevice = 2;
        SharedObject.Resource = &Resource;
        HOST_CHECK(DxgkOpenResource(&Request) == STATUS_ACCESS_DENIED && Opens == 1);
        Request.hGlobalShare = 0;
        Bundle.NtHandle = 20;
        HOST_CHECK(DxgkpOpenSharedBundle(&Bundle, &Request, KernelMode) == STATUS_INVALID_PARAMETER && !Lookups);
        Bundle.Size = sizeof(DXGK_SHARED_OPEN);
        HOST_CHECK(DxgkpOpenSharedBundle(&Bundle, &Request, KernelMode) == STATUS_INVALID_HANDLE && Opens == 1);
        Bundle.NtHandle = ReadOnlyHandle ? 12 : 16;
        SharedObject.KeyedMutex = (PDXGKRNL_KEYED_MUTEX)&KeyedHandles;
        SharedObject.SyncObject = (PDXGKRNL_SYNC_OBJECT)&SyncHandles;
        Request.NumAllocations = 0;
        HOST_CHECK(DxgkpOpenSharedBundle(&Bundle, &Request, KernelMode) == STATUS_INVALID_PARAMETER);
        HOST_CHECK(!Bundle.hKeyedMutex && !Bundle.hSyncObject && !KeyedHandles && !SyncHandles);
        HOST_CHECK(!Request.hResource && Opens == 1 && Lookups == 2 && !HostObjectReferences);
        Request.NumAllocations = 1;
        SharedObject.KeyedMutex = NULL;
        SharedObject.SyncObject = NULL;
        DXGK_SHARED_OPEN Packet = {Bundle, Request};
        DXGKP_KMT_REQUEST Io = {&Packet, sizeof(Packet), sizeof(Packet), IOCTL_RXGK_OPENSHAREDBUNDLE,
                                FALSE, UserMode, 0};
        HOST_CHECK(DxgkpDispatchBufferedIoctlWorker(&Io) == STATUS_ACCESS_DENIED && Lookups == 2);
        Io.Internal = TRUE;
        HOST_CHECK(DxgkpDispatchBufferedIoctlWorker(&Io) == STATUS_ACCESS_DENIED && Lookups == 2);
        Io.RequestorMode = KernelMode;
        Io.OutputLength--;
        HOST_CHECK(DxgkpDispatchBufferedIoctlWorker(&Io) == STATUS_INFO_LENGTH_MISMATCH && !Io.Information);
        Io.OutputLength = sizeof(Packet);
        Status = DxgkpDispatchBufferedIoctlWorker(&Io);
        HOST_CHECK(Io.Information == sizeof(Packet) && Lookups == 3 && !HostObjectReferences);
        Request = Packet.Resource;
    }
    else
        Status = DxgkOpenResource(&Request);
    Alias = (HANDLE)(ULONG_PTR)Entry.hAllocation;
    if (NT_SUCCESS(Status))
    {
        ExAcquireFastMutex(&DxgkVidMmResourceListLock);
        Opened = DxgkpVidMmLookupResourceLocked(Request.hResource);
        ExReleaseFastMutex(&DxgkVidMmResourceListLock);
    }
    HOST_CHECK(Status == STATUS_SUCCESS && Opened && Opens == 2);
    HOST_CHECK(!Received.Create && Received.ReadOnly == AliasReadOnly);
    if (!Opened)
        goto Cleanup;
    HOST_CHECK(Backing->ReadOnly == ReadOnly && Opened->OpenAllocations[0]->ReadOnly == AliasReadOnly);
    HOST_CHECK(Opened->ReadOnlyOpen == ReadOnlyHandle);
    CheckGpuVa(Backing, Backing, ReadOnly, ReadOnly);
    CheckGpuVa(Opened->OpenAllocations[0], Backing, AliasReadOnly, AliasReadOnly);
    if (ReadOnlyHandle)
    {
        RXGK_SHAREOBJECTS_PACKET Share = {0};

        Share.Size = RXGK_SHAREOBJECTS_PACKET_V3_SIZE;
        Share.Version = RXGK_SHAREOBJECTS_PACKET_VERSION_3;
        Share.ObjectAttributesPresent = 1;
        Share.ObjectCount = 1;
        Share.ObjectHandles[0] = Opened->Handle;
        Share.DesiredAccess = SHARED_ALLOCATION_WRITE;
        HOST_CHECK(DxgkpShareObjects(&Share) == STATUS_ACCESS_DENIED && !Share.SharedNtHandle);
        Share.DesiredAccess = GENERIC_WRITE;
        HOST_CHECK(DxgkpShareObjects(&Share) == STATUS_ACCESS_DENIED && !Share.SharedNtHandle);
    }
    {
        DXGKVMM_VIRTUAL_DMA_BACKING Dma = {0};
        D3DGPU_VIRTUAL_ADDRESS Va = 0;
        PDXGKVMM_ALLOCATION Binding = Opened->OpenAllocations[0];

        Dma.Device = &Consumer;
        Dma.DataMappingCount = 1;
        Dma.DataMappings[0].Binding = Binding;
        Dma.DataMappings[0].Write = TRUE;
        Dma.DataMappings[0].Pinned = TRUE;
        Dma.DataMappings[0].Size = Allocation.Size;
        Dma.DataMappings[0].Address = 0x100000;
        Status = DxgkVidMmMapVirtualPresentAllocation(&Dma, Binding, Backing, NULL, TRUE, &Va);
        HOST_CHECK(Status == (AliasReadOnly ? STATUS_ACCESS_DENIED : STATUS_SUCCESS));
        HOST_CHECK(Va == (AliasReadOnly ? 0 : Dma.DataMappings[0].Address));
        Dma.DataMappings[0].Write = FALSE;
        Va = 0;
        HOST_CHECK(DxgkVidMmMapVirtualPresentAllocation(&Dma, Binding, Backing, NULL, FALSE, &Va) == STATUS_SUCCESS);
        HOST_CHECK(Va == Dma.DataMappings[0].Address);
        Adapter.GpuMmuCaps.ReadOnlyMemorySupported = FALSE;
        Va = 0;
        Status = DxgkVidMmMapVirtualPresentAllocation(&Dma, Binding, Backing, NULL, FALSE, &Va);
        HOST_CHECK(Status == (AliasReadOnly ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS));
        HOST_CHECK(Va == (AliasReadOnly ? 0 : Dma.DataMappings[0].Address));
        Adapter.GpuMmuCaps.ReadOnlyMemorySupported = TRUE;
    }
    if (ReadOnly)
    {
        PDXGKVMM_ALLOCATION Present;
        HANDLE Handle;

        Status = DxgkVidMmCreatePresentBinding(&Consumer, Backing, FALSE, FALSE, &Handle, &Present);
        HOST_CHECK(Status == STATUS_ACCESS_DENIED && !Handle && !Present && Opens == 2);
    }
    {
        PDXGKVMM_ALLOCATION Present;
        HANDLE Handle;

        Status = DxgkVidMmCreatePresentBinding(&Consumer, Backing, TRUE, FALSE, &Handle, &Present);
        HOST_CHECK(Status == STATUS_SUCCESS && Handle && Present && Received.ReadOnly && !Received.Create);
        if (Present)
        {
            CheckGpuVa(Present, Backing, TRUE, ReadOnly);
            DxgkVidMmDereferenceLogicalAllocation(Present);
            ExAcquireFastMutex(&DxgkVidMmAllocationListLock);
            DxgkpVidMmUnpublishAllocationLocked(Present);
            ExReleaseFastMutex(&DxgkVidMmAllocationListLock);
            DxgkpVidMmDereferenceOpenBindingGroup(Present->OpenBindingGroup);
            DxgkVidMmDereferenceAllocation(Backing);
            ExFreePool(Present);
            DxgkpVidMmReleaseBacking(&Adapter);
        }
    }
    Status = DxgkVidMmReferenceAllocationAccess(Alias, &Adapter, &Consumer, TRUE, NULL, &Resolved);
    HOST_CHECK(Status == (AliasReadOnly ? STATUS_ACCESS_DENIED : STATUS_SUCCESS));
    HOST_CHECK(Resolved == (AliasReadOnly ? NULL : Backing));
    if (Resolved)
        DxgkVidMmDereferenceAllocation(Resolved);
    Status = DxgkVidMmReferenceAllocationAccess(Alias, &Adapter, &Consumer, FALSE, &ResolvedReadOnly, &Resolved);
    HOST_CHECK(Status == STATUS_SUCCESS && Resolved == Backing && ResolvedReadOnly == AliasReadOnly);
    if (!ReadOnly && ReadOnlyHandle)
    {
        DXGK_SHARED_OPEN Other = {0};
        D3DDDI_OPENALLOCATIONINFO OtherEntry = {0};
        PDXGKVMM_RESOURCE Second;

        Other.Bundle.Size = sizeof(Other);
        Other.Bundle.Version = RXGK_WDDM_PACKET_VERSION_1;
        Other.Bundle.NtHandle = 16;
        Other.Bundle.hDevice = Other.Resource.hDevice = 2;
        Other.Resource.NumAllocations = 1;
        Other.Resource.pOpenAllocationInfo = &OtherEntry;
        for (ULONG Inherited = 0; Inherited < 2; ++Inherited)
        {
            SharedObject.ReadOnlyOpen = Inherited;
            Other.Resource.hResource = 0;
            HOST_CHECK(DxgkpOpenSharedBundle(&Other.Bundle, &Other.Resource, KernelMode) == STATUS_SUCCESS);
            HOST_CHECK(Received.ReadOnly == Inherited && OtherEntry.hAllocation != Entry.hAllocation);
            ExAcquireFastMutex(&DxgkVidMmResourceListLock);
            Second = DxgkpVidMmLookupResourceLocked(Other.Resource.hResource);
            ExReleaseFastMutex(&DxgkVidMmResourceListLock);
            HOST_CHECK(Second && Second->ReadOnlyOpen == Inherited && Opened->ReadOnlyOpen);
            if (Second)
            {
                HOST_CHECK(Second->OpenAllocations[0]->BackingAllocation == Backing);
                HOST_CHECK(Opened->OpenAllocations[0]->ReadOnly && !Backing->ReadOnly);
                CheckGpuVa(Second->OpenAllocations[0], Backing, Inherited, Inherited);
                ReleaseOpen(Second);
            }
        }
        SharedObject.ReadOnlyOpen = FALSE;
        HOST_CHECK(DxgkVidMmMapAllocationUser(Backing, 1, FALSE, &Address) == STATUS_SUCCESS);
        HOST_CHECK(Address == Pixels && Priority == NormalPagePriority && Maps == 1);
    }
    D3DKMT_LOCK Lock = {0};
    DXGKP_KMT_REQUEST Io = {&Lock, sizeof(Lock), sizeof(Lock), IOCTL_D3DKMT_LOCK, TRUE, KernelMode, 0};
    Lock.hDevice = 2;
    Lock.hAllocation = Entry.hAllocation;
    if (AliasReadOnly)
    {
        Lock.Flags.WriteOnly = 1;
        HOST_CHECK(DxgkpDispatchBufferedIoctlWorker(&Io) == STATUS_ACCESS_DENIED && !Lock.pData && !Io.Information);
        Lock.Flags.WriteOnly = 0;
        Lock.Flags.Discard = 1;
        HOST_CHECK(DxgkpDispatchBufferedIoctlWorker(&Io) == STATUS_ACCESS_DENIED && !Lock.pData && !Io.Information);
        Lock.Flags.Discard = 0;
    }
    Lock.Flags.IgnoreSync = Lock.Flags.LockEntire = 1;
    HOST_CHECK(DxgkpDispatchBufferedIoctlWorker(&Io) == STATUS_SUCCESS);
    HOST_CHECK(Lock.pData == (AliasReadOnly ? ReadView : Pixels));
    HOST_CHECK(Io.Information == sizeof(Lock));
    HOST_CHECK(Priority == (NormalPagePriority | (AliasReadOnly ? MdlMappingNoWrite : 0)));
    if (!ReadOnly && ReadOnlyHandle)
    {
        HOST_CHECK(Maps == 2 && Backing->UserModeMappingCount == 2);
        D3DKMT_UNLOCK Unlock = {0};
        Unlock.hDevice = Lock.hDevice;
        Unlock.NumAllocations = 1;
        Unlock.phAllocations = &Lock.hAllocation;
        Io = (DXGKP_KMT_REQUEST){&Unlock, sizeof(Unlock), 0, IOCTL_D3DKMT_UNLOCK, TRUE, KernelMode, 0};
        HOST_CHECK(DxgkpDispatchBufferedIoctlWorker(&Io) == STATUS_SUCCESS && Backing->UserModeMappingCount == 1);
        HOST_CHECK(!DxgkVidMmUnmapAllocationUser(Resolved, TRUE) && Backing->UserModeMappingCount == 1);
        HOST_CHECK(DxgkVidMmUnmapAllocationUser(Backing, FALSE) && !Backing->UserModeMappingCount);
        HOST_CHECK(DxgkVidMmMapAllocationUser(Resolved, 2, TRUE, &Address) == STATUS_SUCCESS && Address == ReadView);
        HOST_CHECK(DxgkVidMmMapAllocationUser(Backing, 1, FALSE, &Address) == STATUS_SUCCESS && Address == Pixels);
        HOST_CHECK(Maps == 2 && Backing->UserModeMappingCount == 2);
        DxgkVidMmProcessCleanup(PsGetCurrentProcess());
        HOST_CHECK(!Backing->UserModeMappingCount && IsListEmpty(&Backing->UserModeMappingList));
    }
    HOST_CHECK(DxgkpVidMmUnmapUserMappings(Resolved, TRUE) == STATUS_SUCCESS);
    DxgkVidMmDereferenceAllocation(Resolved);

    ExAcquireFastMutex(&DxgkVidMmUserMappingListLock);
    RemoveEntryList(&Allocation.UserModeMappingGlobalEntry);
    ExReleaseFastMutex(&DxgkVidMmUserMappingListLock);
    ReleaseOpen(Opened);
Cleanup:
    SharedObject.Resource = NULL;
    ExAcquireFastMutex(&DxgkVidMmResourceListLock);
    DxgkpVidMmUnpublishResourceLocked(&Resource);
    ExReleaseFastMutex(&DxgkVidMmResourceListLock);
    ExAcquireFastMutex(&DxgkVidMmAllocationListLock);
    DxgkpVidMmUnpublishAllocationLocked(&Allocation);
    ExReleaseFastMutex(&DxgkVidMmAllocationListLock);
    DxgkpVidMmDereferenceOpenBindingGroup(Allocation.OpenBindingGroup);
    HOST_CHECK(Backing->ReferenceCount == 1 && Resource.ReferenceCount == 1);
    DxgkpVidMmReleaseBacking(&Adapter);
}

int main(void)
{
    DxgkpVidMmEnsureGlobalsInitialized();
    DxgkSharedResourceObjectType = (POBJECT_TYPE)&SharedObject;
    KeInitializeEvent(&Adapter.VidMmBackingsDrainedEvent, NotificationEvent, TRUE);
    Miniport.InitData.s.DxgkDdiOpenAllocation = Open;
    Miniport.InitData.s.DxgkDdiCloseAllocation = Close;
    Adapter.MiniportContext = &Miniport;
    Adapter.GpuMmuCapsValid = Adapter.PageTableLevelsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    Adapter.GpuMmuCaps.ReadOnlyMemorySupported = TRUE;
    Adapter.GpuMmuCaps.PageTableLevelCount = 1;
    Adapter.PageTableLevels[0].PageTableIndexBitCount = 9;
    Creator.Adapter = Consumer.Adapter = &Adapter;
    Creator.hMiniportDevice = &Creator;
    Consumer.hMiniportDevice = &Consumer;
    Creator.ExecutionState = Consumer.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Consumer.OwnerProcess = PsGetCurrentProcess();
    CheckOpen(FALSE, FALSE, FALSE);
    CheckOpen(TRUE, FALSE, FALSE);
    CheckOpen(TRUE, TRUE, FALSE);
    CheckOpen(FALSE, TRUE, FALSE);
    CheckOpen(FALSE, TRUE, TRUE);
    CheckOpen(TRUE, TRUE, TRUE);
    HOST_CHECK(HostObjectReferences == 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
