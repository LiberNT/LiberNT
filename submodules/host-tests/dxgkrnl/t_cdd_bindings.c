/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Follow the creating open of a shared desktop allocation through CDD binding retirement
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"
#include "drivers/directx/dxgkrnl/present.c"
#include <hostrt.h>

typedef struct
{
    DXGKVMM_ALLOCATION Backing;
    BOOLEAN Created;
    ULONG Live;
} SURFACE;

typedef struct
{
    HANDLE Device;
    SURFACE *Surface;
    D3DKMT_HANDLE Handle;
    BOOLEAN Closed;
} OPEN;

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Cdd, Replacement, Client;
static SURFACE Primary, Shadow, NewShadow;
static OPEN Opens[16];
static ULONG Count, References, Reservations;
static BOOLEAN FailPrimary;
static OPEN *FailedOutput;
static ULONG FailedOpens, Destroyed;

BOOLEAN
DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(a == &Adapter && a->KmdTransactionOwnerThread == NULL);
    a->KmdTransactionOwnerThread = PsGetCurrentThread();
    return TRUE;
}

BOOLEAN DxgkBeginKmdTransactionAcrossReset(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d) { return DxgkBeginKmdTransaction(a); }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter && a->KmdTransactionOwnerThread == PsGetCurrentThread()); a->KmdTransactionOwnerThread = NULL; }
BOOLEAN DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER a) { return a == &Adapter; }
VOID DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter); }
BOOLEAN DxgkReferenceAdapter(PDXGKRNL_ADAPTER a) { References++; return a == &Adapter; }
VOID DxgkDereferenceAdapter(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter && References != 0); References--; }
BOOLEAN DxgkReserveKmdCall(PDXGKRNL_ADAPTER a) { Reservations++; return a == &Adapter; }
VOID DxgkReleaseReservedKmdCall(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter && Reservations != 0); Reservations--; }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }
VOID NTAPI DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter); }

static NTSTATUS APIENTRY
OpenAllocation(CONST HANDLE Device, CONST DXGKARG_OPENALLOCATION *Args)
{
    DXGK_OPENALLOCATIONINFO *Info = Args->pOpenAllocation;
    SURFACE *Surface = DxgkVidMmGetHandleData(DXGK_HANDLE_ALLOCATION, Info->hAllocation, FALSE);
    OPEN *Open;
    BOOLEAN Creator;

    HOST_CHECK(Args->NumAllocations == 1);
    HOST_CHECK(Device == &Cdd || Device == &Replacement || Device == &Client);
    if (FailedOutput != NULL)
    {
        HOST_CHECK(FailedOutput->Device == Device);
        HOST_CHECK(Args->Flags.Create == (Surface != &Primary));
        Info->hDeviceSpecificAllocation = FailedOutput;
        FailedOpens++;
        return STATUS_NO_MEMORY;
    }
    if (Count >= ARRAYSIZE(Opens) || (Surface != &Primary && Surface != &Shadow && Surface != &NewShadow))
        HostFail("unexpected allocation %p at open %u", Surface, Count);
    Creator = Device != &Client && !Surface->Created;
    HOST_CHECK_MSG(Args->Flags.Create == Creator, "%s open %u on %p, %u still live, Create %u expected %u",
                   Surface == &Primary ? "primary" : "shadow", Count, Device, Surface->Live, Args->Flags.Create, Creator);
    HOST_CHECK(Args->Flags.ReadOnly == (Surface != &Primary || Device == &Client));
    if (Surface == &Primary && FailPrimary)
        return STATUS_NO_MEMORY;

    Open = &Opens[Count++];
    Open->Device = Device;
    Open->Surface = Surface;
    Open->Handle = Info->hAllocation;
    Info->hDeviceSpecificAllocation = Open;
    if (Creator)
        Surface->Created = TRUE;
    Surface->Live++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
CloseAllocation(CONST HANDLE Device, CONST DXGKARG_CLOSEALLOCATION *Args)
{
    ULONG Index;

    HOST_CHECK(Args->NumAllocations == 1);
    for (Index = 0; Index < Count; ++Index)
    {
        OPEN *Open = &Opens[Index];

        if (Open != Args->pOpenHandleList[0])
            continue;
        HOST_CHECK(Open->Device == Device);
        HOST_CHECK(!Open->Closed);
        HOST_CHECK(Open->Surface->Live != 0);
        HOST_CHECK_MSG(DxgkVidMmGetHandleData(DXGK_HANDLE_ALLOCATION, Open->Handle, TRUE) == NULL,
                       "close of published open %u during failure %u", Index, FailedOpens);
        if (Open->Closed)
            return STATUS_SUCCESS;
        Open->Closed = TRUE;
        Open->Surface->Live--;
        return STATUS_SUCCESS;
    }
    HostFail("close of an unrecognized open");
}

static NTSTATUS APIENTRY
DestroyAllocation(CONST HANDLE Context, CONST DXGKARG_DESTROYALLOCATION *Args)
{
    HOST_CHECK(Args->NumAllocations == 1 && Args->pAllocationList[0] == &Destroyed);
    Destroyed++;
    return STATUS_SUCCESS;
}

static VOID
Retire(VOID)
{
    while (!IsListEmpty(&DxgkVidMmRetirementQueue))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&DxgkVidMmRetirementQueue);

        InitializeListHead(Entry);
        DxgkpVidMmRetireBatch(CONTAINING_RECORD(Entry, DXGKVMM_DESTROY_BATCH, RetirementEntry));
    }
    HostRunWorkItems();
    HOST_CHECK(IsListEmpty(&DxgkVidMmDestroyBatchListHead));
    HOST_CHECK(References == 0 && Reservations == 0);
    HOST_CHECK(Adapter.VidMmDestroyWorkerCount == 0);
}

static OPEN *
CurrentPrimary(PDXGKRNL_DEVICE Device)
{
    OPEN *Open = DxgkVidMmGetHandleData(DXGK_HANDLE_ALLOCATION, Adapter.CddPrimaryBindingHandle, TRUE);

    if (Open == NULL)
        HostFail("missing primary binding");
    HOST_CHECK(Open->Device == Device && Open->Surface == &Primary && !Open->Closed);
    return Open;
}

static VOID
CheckPresent(OPEN *Expected)
{
    PDXGKVMM_ALLOCATION Binding = NULL;
    HANDLE Handle = NULL;

    HOST_CHECK(DxgkVidMmReferenceOpenBinding((HANDLE)(ULONG_PTR)Expected->Handle, &Adapter, Expected->Device, &Handle, &Binding) == STATUS_SUCCESS);
    HOST_CHECK(Handle == Expected);
    HOST_CHECK_MSG(!Expected->Closed, "present found a poisoned handle after failed open %u", FailedOpens);
    if (Binding != NULL)
        DxgkVidMmDereferenceLogicalAllocation(Binding);
}

static VOID
FailCreator(OPEN *Existing)
{
    D3DKMT_CREATEALLOCATION Create = {0};
    D3DDDI_ALLOCATIONINFO Info = {0};
    PDXGKVMM_ALLOCATION Allocation;
    BOOLEAN Owned = FALSE;

    Allocation = ExAllocatePoolZero(NonPagedPool, sizeof(*Allocation), TAG_VIDMM_ALLOC);
    if (Allocation == NULL)
        HostFail("creator allocation");
    DxgkpVidMmInitializeAllocationLifetime(Allocation);
    KeInitializeMutex(&Allocation->ResidencyLock, 0);
    Allocation->Magic = DXGKVMM_ALLOCATION_MAGIC;
    Allocation->Adapter = &Adapter;
    Allocation->Device = &Client;
    Allocation->MiniportDeviceHandle = Client.hMiniportDevice;
    Allocation->MiniportHandle = &Destroyed;
    Allocation->Initializing = TRUE;
    Allocation->Handle = DxgkpVidMmAllocateHandle(&DxgkVidMmNextAllocationHandle, DxgkVidMmAllocationHandleCookie);
    InitializeListHead(&Allocation->ResourceEntry);
    DxgkpVidMmTrackBacking(&Adapter);
    ExAcquireFastMutex(&DxgkVidMmAllocationListLock);
    DxgkpVidMmPublishAllocationLocked(Allocation);
    ExReleaseFastMutex(&DxgkVidMmAllocationListLock);
    Info.hAllocation = Allocation->Handle;
    Create.pAllocationInfo = &Info;
    Create.NumAllocations = 1;
    FailedOutput = Existing;
    HOST_CHECK(DxgkpVidMmOpenCreatorAllocations(&Adapter, &Client, &Create, DxgkpAllocationInfoVersion1, &Owned) == STATUS_NO_MEMORY);
    FailedOutput = NULL;
    HOST_CHECK(Owned && Destroyed == 1);
    CheckPresent(Existing);
}

static VOID
FailOtherOpens(OPEN *Persistent, OPEN *ClientOpen)
{
    DXGKVMM_RESOURCE Resource = {0};
    PDXGKVMM_RESOURCE Opened = NULL;
    PDXGKVMM_ALLOCATION Backing = &Primary.Backing, Binding;
    HANDLE Handle;
    LONG ReferencesBefore = Backing->ReferenceCount;

    FailedOutput = Persistent;
    HOST_CHECK(DxgkVidMmCreatePresentBinding(&Cdd, Backing, FALSE, FALSE, &Handle, &Binding) == STATUS_NO_MEMORY);
    FailedOutput = NULL;
    HOST_CHECK(Handle == NULL && Binding == NULL);
    Retire();
    CheckPresent(Persistent);
    Resource.Adapter = &Adapter;
    DxgkpVidMmInitializeResourceLifetime(&Resource);
    FailedOutput = ClientOpen;
    HOST_CHECK(DxgkVidMmCreateOpenResource(&Client, &Resource, &Backing, 1, NULL, 0, NULL, 0, &Opened, &Handle) == STATUS_NO_MEMORY);
    FailedOutput = NULL;
    HOST_CHECK(Opened == NULL && Handle == NULL);
    HOST_CHECK(Resource.ReferenceCount == 1);
    HOST_CHECK(Backing->ReferenceCount == ReferencesBefore);
    CheckPresent(ClientOpen);
}

int main(void)
{
    DXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot = {0};
    PDXGKVMM_ALLOCATION Transient, InFlight;
    HANDLE Handle;
    OPEN *Old, *Current, *Other;
    ULONG Index;

    DxgkpVidMmEnsureGlobalsInitialized();
    /* Drive the retirement queue explicitly, after the next binding has been published. */
    DxgkVidMmRetirementThreadState = 2;
    Adapter.MiniportContext = &Miniport;
    Miniport.InitData.s.DxgkDdiOpenAllocation = OpenAllocation;
    Miniport.InitData.s.DxgkDdiCloseAllocation = CloseAllocation;
    Miniport.InitData.s.DxgkDdiDestroyAllocation = DestroyAllocation;
    Cdd.Adapter = Replacement.Adapter = Client.Adapter = &Adapter;
    Cdd.hMiniportDevice = &Cdd;
    Replacement.hMiniportDevice = &Replacement;
    Client.hMiniportDevice = &Client;
    Cdd.ExecutionState = Replacement.ExecutionState = Client.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Primary.Backing.Adapter = Shadow.Backing.Adapter = NewShadow.Backing.Adapter = &Adapter;
    Primary.Backing.ReferenceCount = Shadow.Backing.ReferenceCount = NewShadow.Backing.ReferenceCount = 1;
    Primary.Backing.MiniportHandle = &Primary;
    Shadow.Backing.MiniportHandle = &Shadow;
    NewShadow.Backing.MiniportHandle = &NewShadow;
    Snapshot.PrimaryAllocation = &Primary.Backing;
    Snapshot.ShadowAllocation = &Shadow.Backing;
    Snapshot.Generation = 1;
    KeInitializeMutex(&Adapter.CddPresentMutex, 0);
    KeWaitForSingleObject(&Adapter.CddPresentMutex, Executive, KernelMode, FALSE, NULL);
    Adapter.CddPresentMutex.OwnerThread = KeGetCurrentThread();

    HOST_CHECK(DxgkVidMmCreatePresentBinding(&Client, &Primary.Backing, TRUE, FALSE, &Handle, &Transient) == STATUS_SUCCESS);
    FailPrimary = TRUE;
    HOST_CHECK(DxgkpEnsureCddPresentBindings(&Adapter, &Cdd, &Snapshot) == STATUS_NO_MEMORY);
    HOST_CHECK(Adapter.CddShadowBindingHandle == 0 && Adapter.CddPrimaryBindingHandle == 0);
    Retire();
    HOST_CHECK(Shadow.Live == 0 && Primary.Live == 1);
    FailPrimary = FALSE;
    HOST_CHECK(DxgkpEnsureCddPresentBindings(&Adapter, &Cdd, &Snapshot) == STATUS_SUCCESS);
    Old = CurrentPrimary(&Cdd);
    HOST_CHECK(DxgkpEnsureCddPresentBindings(&Adapter, &Cdd, &Snapshot) == STATUS_SUCCESS);
    HOST_CHECK(CurrentPrimary(&Cdd) == Old);
    Other = Handle;
    HOST_CHECK(Other->Device == &Client && !Other->Closed);
    HOST_CHECK(Primary.Live == 2 && !Old->Closed);

    HOST_CHECK(DxgkVidMmReferenceOpenBinding((HANDLE)(ULONG_PTR)Old->Handle, &Adapter, &Cdd, &Handle, &InFlight) == STATUS_SUCCESS);
    HOST_CHECK(Handle == Old);
    Snapshot.ShadowAllocation = &NewShadow.Backing;
    Snapshot.Generation++;
    HOST_CHECK(DxgkpEnsureCddPresentBindings(&Adapter, &Cdd, &Snapshot) == STATUS_SUCCESS);
    Current = CurrentPrimary(&Cdd);
    HOST_CHECK(Current != Old && !Old->Closed && Primary.Live == 3);
    HOST_CHECK(DxgkpVidMmCloseReadyBindingGroup(&Adapter, InFlight->OpenBindingGroup) == STATUS_PENDING);
    DxgkVidMmDereferenceLogicalAllocation(InFlight);
    Retire();
    HOST_CHECK(Old->Closed && CurrentPrimary(&Cdd) == Current);
    HOST_CHECK(Primary.Live == 2 && Shadow.Live == 0 && NewShadow.Live == 1);
    HOST_CHECK(!Other->Closed);
    FailOtherOpens(Current, Other);
    HOST_CHECK(DxgkVidMmDestroyPresentBinding(&Client, Transient) == STATUS_SUCCESS);
    Retire();
    HOST_CHECK(Other->Closed && !Current->Closed && Primary.Live == 1);

    Old = Current;
    Snapshot.Generation++;
    HOST_CHECK(DxgkpEnsureCddPresentBindings(&Adapter, &Cdd, &Snapshot) == STATUS_SUCCESS);
    Current = CurrentPrimary(&Cdd);
    HOST_CHECK(Current != Old && !Old->Closed && Primary.Live == 2);
    Retire();
    HOST_CHECK(Old->Closed && !Current->Closed && Primary.Live == 1);

    HOST_CHECK(DxgkVidMmCreatePresentBinding(&Client, &Primary.Backing, TRUE, FALSE, &Handle, &Transient) == STATUS_SUCCESS);
    FailCreator(Handle);
    HOST_CHECK(FailedOpens == 3);
    HOST_CHECK(DxgkVidMmDestroyPresentBinding(&Client, Transient) == STATUS_SUCCESS);
    Retire();
    CheckPresent(Current);

    DxgkPresentCompleteReset(&Adapter);
    HOST_CHECK(DxgkpEnsureCddPresentBindings(&Adapter, &Cdd, &Snapshot) == STATUS_SUCCESS);
    HOST_CHECK(!Current->Closed && Primary.Live == 2);
    Retire();
    HOST_CHECK(Current->Closed && CurrentPrimary(&Cdd) != Current);
    HOST_CHECK(DxgkpDestroyCddPresentBindings(&Adapter, &Cdd) == STATUS_SUCCESS);
    Retire();
    HOST_CHECK(Primary.Live == 0 && NewShadow.Live == 0);
    HOST_CHECK(DxgkpEnsureCddPresentBindings(&Adapter, &Replacement, &Snapshot) == STATUS_SUCCESS);
    CurrentPrimary(&Replacement);
    HOST_CHECK(DxgkpDestroyCddPresentBindings(&Adapter, &Replacement) == STATUS_SUCCESS);
    Adapter.CddPresentMutex.OwnerThread = NULL;
    KeReleaseMutex(&Adapter.CddPresentMutex, FALSE);
    Retire();
    for (Index = 0; Index < Count; ++Index)
        HOST_CHECK(Opens[Index].Closed);
    HOST_CHECK(Primary.Backing.ReferenceCount == 1 && Shadow.Backing.ReferenceCount == 1 && NewShadow.Backing.ReferenceCount == 1);
    HOST_CHECK(IsListEmpty(&DxgkVidMmAllocationListHead));
    HOST_CHECK(Adapter.VidMmBackingCount == 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    HOST_CHECK(HostDelayCalls == 0);
    return HOST_CHECK_DONE();
}
