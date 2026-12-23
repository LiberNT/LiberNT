/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Own the firmware scanout on the V3D adapter, as one display+render WDDM adapter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#include <libernt/rddm/rxgkpresent.h>

/* Segment 1 is the V3D segment, 2 the firmware raster (only the shared primary), 3 CPU-only cached memory. */
enum { V3d42GpuSegment = 1, V3d42ScanoutSegment = 2, V3d42CpuSegment = 3, V3d42ApertureSegment = 4 };

#define V3D42_APERTURE_BYTES (UINT64_C(1) << 32)
#define V3D42_APERTURE_PAGES ((ULONG)(V3D42_APERTURE_BYTES >> PAGE_SHIFT))

static const GUID V3dShadowPresentGuid = RXGK_SHADOW_PRESENT_INTERFACE_GUID_INIT;

static BOOLEAN
V3dHasDisplay(const V3D42_ADAPTER *A)
{
    return A->Display.Scanout.Pixels != NULL && A->CpuSegment.Cpu != NULL;
}

static VOID
V3dDropDisplay(V3D42_ADAPTER *A)
{
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Pi4Lock(&A->Display);
    Pi4PublishSystem(&A->Display, NULL);
    A->Display.QueryVidPn = NULL;
    A->Display.Committed = FALSE;
    Pi4Drop(&A->Display.Scanout);
    KeReleaseMutex(&A->Display.Mutex, FALSE);
    if (A->CpuSegment.Cpu)
        MmFreeContiguousMemorySpecifyCache(A->CpuSegment.Cpu, A->CpuSegment.Bytes, MmCached);
    RtlZeroMemory(&A->CpuSegment, sizeof(A->CpuSegment));
}

/* Like the Pi 5 driver, the firmware scanout is fixed: without it the adapter does not start, so dxgkrnl keeps BasicDisplay. */
static NTSTATUS
V3dStartDisplay(V3D42_ADAPTER *A, PDXGKRNL_INTERFACE Interface)
{
    PHYSICAL_ADDRESS Low = {0}, High, Skip = {0};
    NTSTATUS Status;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL && !V3dHasDisplay(A));
    if (Interface->Size < RTL_SIZEOF_THROUGH_FIELD(DXGKRNL_INTERFACE, DxgkCbAcquirePostDisplayOwnership) ||
        !Interface->DxgkCbAcquirePostDisplayOwnership || !Interface->DxgkCbQueryVidPnInterface)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Pi4Lock(&A->Display);
    Status = A->Display.Removed ? STATUS_INVALID_DEVICE_STATE :
             Pi4Acquire(&A->Display.Scanout, A->Pdo, Interface, FALSE);
    if (NT_SUCCESS(Status))
    {
        const DXGK_DISPLAY_INFORMATION *M = &A->Display.Scanout.Mode;
        /* The shared primary is the scanout itself, so its layout must be the one VidPN reports. */
        if (M->Pitch != M->Width * 4 || (M->PhysicAddress.QuadPart & (PAGE_SIZE - 1)) ||
            (A->Display.Scanout.Bytes & (PAGE_SIZE - 1)) ||
            (ULONGLONG)M->PhysicAddress.QuadPart + A->Display.Scanout.Bytes > (1ULL << 40))
        {
            DbgPrint("rpi4v3d: firmware raster %ux%u pitch %u at %I64x cannot be the primary\n",
                     M->Width, M->Height, M->Pitch, M->PhysicAddress.QuadPart);
            Pi4Drop(&A->Display.Scanout);
            Status = STATUS_NOT_SUPPORTED;
        }
    }
    if (NT_SUCCESS(Status))
    {
        A->Display.QueryVidPn = Interface->DxgkCbQueryVidPnInterface;
        Pi4PublishSystem(&A->Display, A->Display.Scanout.Pixels);
    }
    KeReleaseMutex(&A->Display.Mutex, FALSE);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("rpi4v3d: no firmware scanout to own (0x%08lx)\n", Status);
        return Status == STATUS_DEVICE_NOT_READY ? STATUS_DEVICE_CONFIGURATION_ERROR : Status;
    }

    /* Shadow and staging surfaces: two rasters, cached because only the CPU touches them. */
    High.QuadPart = MAXULONG;
    A->CpuSegment.Bytes = (ULONG)(2 * A->Display.Scanout.Bytes);
    A->CpuSegment.Cpu = MmAllocateContiguousMemorySpecifyCache(A->CpuSegment.Bytes, Low, High, Skip, MmCached);
    if (!A->CpuSegment.Cpu)
    {
        V3dDropDisplay(A);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    A->CpuSegment.Bus = MmGetPhysicalAddress(A->CpuSegment.Cpu);
    RtlZeroMemory(A->CpuSegment.Cpu, A->CpuSegment.Bytes);
    DbgPrint("rpi4v3d: owns %ux%u scanout at %I64x\n", A->Display.Scanout.Mode.Width,
             A->Display.Scanout.Mode.Height, A->Display.Scanout.Mode.PhysicAddress.QuadPart);
    NT_ASSERT(V3dHasDisplay(A));
    return STATUS_SUCCESS;
}

static NTSTATUS
V3dQuerySegments(V3D42_ADAPTER *A, CONST DXGKARG_QUERYADAPTERINFO *Query)
{
    PDXGK_QUERYSEGMENTOUT4 Out = Query->pOutputData;
    PDXGK_SEGMENTDESCRIPTOR4 Desc;
    UINT Count = V3dHasDisplay(A) ? 4 : 1;
    NTSTATUS Status;
    if (!Out || Query->OutputDataSize < sizeof(*Out)) return STATUS_BUFFER_TOO_SMALL;
    if (!Out->NbSegment)
    {
        Out->NbSegment = Count;
        return STATUS_SUCCESS;
    }
    if (Out->NbSegment < Count || !Out->pSegmentDescriptor || Out->SegmentDescriptorStride < sizeof(*Desc))
        return STATUS_BUFFER_TOO_SMALL;
    Status = V3d42QuerySegment(&A->Segment, Query);
    if (!NT_SUCCESS(Status) || Count == 1) return Status;
    Desc = (PDXGK_SEGMENTDESCRIPTOR4)((PUCHAR)Out->pSegmentDescriptor + Out->SegmentDescriptorStride);
    RtlZeroMemory(Desc, sizeof(*Desc));
    Desc->Flags.CpuVisible = 1;
    Desc->Flags.LocalBudgetGroup = 1;
    /* Like the Pi 5 driver, a nonzero base keeps dxgkrnl from pinning a null page in a segment the primary fills exactly. */
    Desc->BaseAddress = A->Display.Scanout.Mode.PhysicAddress;
    Desc->CpuTranslatedAddress = A->Display.Scanout.Mode.PhysicAddress;
    Desc->Size = Desc->CommitLimit = A->Display.Scanout.Bytes;
    Desc = (PDXGK_SEGMENTDESCRIPTOR4)((PUCHAR)Desc + Out->SegmentDescriptorStride);
    RtlZeroMemory(Desc, sizeof(*Desc));
    Desc->Flags.CpuVisible = 1;
    Desc->Flags.CacheCoherent = 1;
    Desc->Flags.LocalBudgetGroup = 1;
    Desc->BaseAddress = A->CpuSegment.Bus;
    Desc->CpuTranslatedAddress = A->CpuSegment.Bus;
    Desc->Size = Desc->CommitLimit = A->CpuSegment.Bytes;
    Desc = (PDXGK_SEGMENTDESCRIPTOR4)((PUCHAR)Desc + Out->SegmentDescriptorStride);
    RtlZeroMemory(Desc, sizeof(*Desc));
    Desc->Flags.Aperture = 1;
    Desc->Flags.CpuVisible = 1;
    Desc->Flags.ApplicationTarget = 1;
    Desc->Flags.NonLocalBudgetGroup = 1;
    Desc->Size = Desc->CommitLimit = V3D42_APERTURE_BYTES;
    Out->NbSegment = Count;
    return STATUS_SUCCESS;
}

static NTSTATUS
V3dFillSegment(V3D42_ADAPTER *A, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    UINT Segment = Args->Fill.Destination.SegmentId;
    ULONGLONG Address = Args->Fill.Destination.SegmentAddress.QuadPart;
    ULONGLONG Base;
    if (!V3dHasDisplay(A) || (Segment != V3d42ScanoutSegment && Segment != V3d42CpuSegment))
        return STATUS_NOT_SUPPORTED;
    Base = Segment == V3d42ScanoutSegment ? A->Display.Scanout.Mode.PhysicAddress.QuadPart : A->CpuSegment.Bus.QuadPart;
    if (Address < Base) return STATUS_INVALID_PARAMETER;
    if (Segment == V3d42ScanoutSegment)
        return V3d42FillRange(A->Display.Scanout.Pixels, A->Display.Scanout.Bytes, Address - Base,
                              Args->Fill.FillSize, Args->Fill.FillPattern) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    return V3d42FillRange(A->CpuSegment.Cpu, A->CpuSegment.Bytes, Address - Base,
                          Args->Fill.FillSize, Args->Fill.FillPattern) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

static NTSTATUS APIENTRY
V3dStandardAllocation(HANDLE Handle, DXGKARG_GETSTANDARDALLOCATIONDRIVERDATA *Args)
{
    V3D42_ADAPTER *A = Handle;
    V3D42_STD_ALLOCATION Data = {V3D42_STD_ALLOCATION_MAGIC};
    D3DDDIFORMAT Format;
    UINT Supplied;
    if (!A || !Args) return STATUS_INVALID_PARAMETER;
    if (!V3dHasDisplay(A)) return STATUS_NOT_SUPPORTED;
    Data.Type = Args->StandardAllocationType;
    Data.SourceId = D3DDDI_ID_UNINITIALIZED;
    switch (Args->StandardAllocationType)
    {
        case DXGK_STDALLOCATION_SHAREDPRIMARYSURFACE:
            if (!Args->pCreateSharedPrimarySurfaceData) return STATUS_INVALID_PARAMETER;
            Data.Width = Args->pCreateSharedPrimarySurfaceData->Width;
            Data.Height = Args->pCreateSharedPrimarySurfaceData->Height;
            Format = Args->pCreateSharedPrimarySurfaceData->Format;
            Data.SourceId = Args->pCreateSharedPrimarySurfaceData->VidPnSourceId;
            Data.Pitch = A->Display.Scanout.Mode.Pitch;
            if (Data.SourceId || Data.Width != A->Display.Scanout.Mode.Width ||
                Data.Height != A->Display.Scanout.Mode.Height) return STATUS_INVALID_PARAMETER;
            break;
        case DXGK_STDALLOCATION_SHADOWSURFACE:
            if (!Args->pCreateShadowSurfaceData) return STATUS_INVALID_PARAMETER;
            Data.Width = Args->pCreateShadowSurfaceData->Width;
            Data.Height = Args->pCreateShadowSurfaceData->Height;
            Format = Args->pCreateShadowSurfaceData->Format;
            Data.Pitch = Data.Width * 4;
            Args->pCreateShadowSurfaceData->Pitch = Data.Pitch;
            break;
        case DXGK_STDALLOCATION_STAGINGSURFACE:
            if (!Args->pCreateStagingSurfaceData) return STATUS_INVALID_PARAMETER;
            Data.Width = Args->pCreateStagingSurfaceData->Width;
            Data.Height = Args->pCreateStagingSurfaceData->Height;
            Format = D3DDDIFMT_X8R8G8B8;
            Data.Pitch = Data.Width * 4;
            Args->pCreateStagingSurfaceData->Pitch = Data.Pitch;
            break;
        case DXGK_STDALLOCATION_GDISURFACE:
        {
            ULONGLONG Pitch;
            if (!Args->pCreateGdiSurfaceData) return STATUS_INVALID_PARAMETER;
            Data.Width = Args->pCreateGdiSurfaceData->Width;
            Data.Height = Args->pCreateGdiSurfaceData->Height;
            Format = Args->pCreateGdiSurfaceData->Format;
            /* The V3D renders into it, and its raster render targets need 64-byte rows. */
            Pitch = max((ULONGLONG)Args->pCreateGdiSurfaceData->Pitch, (ULONGLONG)Data.Width * 4);
            Pitch = (Pitch + 63) & ~63ULL;
            if (Pitch > MAXULONG) return STATUS_INVALID_PARAMETER;
            Data.Pitch = (UINT)Pitch;
            Args->pCreateGdiSurfaceData->Pitch = Data.Pitch;
            break;
        }
        default:
            return STATUS_NOT_SUPPORTED;
    }
    if (!Data.Width || !Data.Height || Data.Width > MAXULONG / 4 || Data.Height > MAXULONG / Data.Pitch ||
        (Format != D3DDDIFMT_X8R8G8B8 && Format != D3DDDIFMT_A8R8G8B8)) return STATUS_INVALID_PARAMETER;
    RPI5VC4_RESOURCE_DATA Resource = {0};
    Resource.Magic = RPI5VC4_RESOURCE_DATA_MAGIC;
    Resource.Version = RPI5VC4_RESOURCE_DATA_VERSION;
    Resource.Dimension = RPI5VC4_RESOURCE_DIMENSION_TEXTURE2D;
    Resource.Format = RPI5VC4_RESOURCE_DXGI_FORMAT_B8G8R8A8_UNORM;
    Resource.Usage = RPI5VC4_RESOURCE_USAGE_DEFAULT;
    Resource.BindFlags = RPI5VC4_RESOURCE_BIND_SHADER_RESOURCE | RPI5VC4_RESOURCE_BIND_RENDER_TARGET;
    Resource.MiscFlags = RPI5VC4_RESOURCE_MISC_SHARED;
    Resource.Width = Data.Width;
    Resource.Height = Data.Height;
    Resource.Depth = Resource.ArraySize = Resource.MipLevels = Resource.SampleCount = 1;
    Resource.AllocationSize = Data.Pitch * Data.Height;
    Resource.Stride = Data.Pitch;
    Resource.Layout = RPI5VC4_RESOURCE_LAYOUT_LINEAR;
    Resource.PrimaryVidPnSourceId = RPI5VC4_RESOURCE_INVALID_VIDPN_SOURCE;
    if (Data.Type == DXGK_STDALLOCATION_SHAREDPRIMARYSURFACE)
    {
        Resource.BindFlags |= RPI5VC4_RESOURCE_BIND_PRESENT;
        Resource.Flags = RPI5VC4_RESOURCE_FLAG_PRIMARY;
        Resource.PrimaryVidPnSourceId = Data.SourceId;
    }
    Supplied = Args->AllocationPrivateDriverDataSize;
    UINT SuppliedResource = Args->ResourcePrivateDriverDataSize;
    Args->AllocationPrivateDriverDataSize = sizeof(Data);
    Args->ResourcePrivateDriverDataSize = sizeof(Resource);
    if ((Args->pAllocationPrivateDriverData && Supplied < sizeof(Data)) ||
        (Args->pResourcePrivateDriverData && SuppliedResource < sizeof(Resource)))
        return STATUS_BUFFER_TOO_SMALL;
    if (Args->pAllocationPrivateDriverData)
        RtlCopyMemory(Args->pAllocationPrivateDriverData, &Data, sizeof(Data));
    if (Args->pResourcePrivateDriverData)
        RtlCopyMemory(Args->pResourcePrivateDriverData, &Resource, sizeof(Resource));
    return STATUS_SUCCESS;
}

/* The standard surfaces dxgkrnl creates for the desktop; their size and segment follow from Type. */
static NTSTATUS
V3dCreateStandard(V3D42_ADAPTER *A, DXGK_ALLOCATIONINFO *Info, const V3D42_STD_ALLOCATION *Data,
                  V3D42_ALLOCATION *Allocation)
{
    ULONGLONG Bytes = (ULONGLONG)Data->Pitch * Data->Height;
    UINT Segment = Data->Type == DXGK_STDALLOCATION_SHAREDPRIMARYSURFACE ? V3d42ScanoutSegment :
                   Data->Type == DXGK_STDALLOCATION_GDISURFACE ? V3d42ApertureSegment : V3d42CpuSegment;
    ULONGLONG Capacity = Segment == V3d42ScanoutSegment ? A->Display.Scanout.Bytes :
                         Segment == V3d42ApertureSegment ? V3D42_APERTURE_BYTES : A->CpuSegment.Bytes / 2;
    if (Data->Magic != V3D42_STD_ALLOCATION_MAGIC || !V3dHasDisplay(A) ||
        Data->Width > MAXULONG / 4 || Data->Pitch < Data->Width * 4 || !Bytes || Bytes > Capacity ||
        Bytes > MAXULONG - (PAGE_SIZE - 1) || (Info->Size && Info->Size < Bytes)) return STATUS_INVALID_PARAMETER;
    if (Segment == V3d42ScanoutSegment &&
        (Bytes != A->Display.Scanout.Bytes || Data->Pitch != A->Display.Scanout.Mode.Pitch))
        return STATUS_INVALID_PARAMETER;
    Bytes = (Bytes + PAGE_SIZE - 1) & ~(ULONGLONG)(PAGE_SIZE - 1);
    Allocation->Bytes = (UINT)Bytes;
    Allocation->Logical = (UINT)Bytes;
    Allocation->Segment = Segment;
    Allocation->Width = Data->Width;
    Allocation->Height = Data->Height;
    Allocation->Pitch = Data->Pitch;
    Info->Size = Bytes;
    Info->Alignment = PAGE_SIZE;
    Info->PreferredSegment.Value = 0;
    Info->PreferredSegment.SegmentId0 = Segment;
    Info->SupportedReadSegmentSet = Info->SupportedWriteSegmentSet = 1u << (Segment - 1);
    Info->EvictionSegmentSet = 0;
    Info->FlagsWddm2.CpuVisible = 1;
    Info->FlagsWddm2.Cached = Segment == V3d42ApertureSegment;
    Info->FlagsWddm2.AccessedPhysically = Segment != V3d42ApertureSegment;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dSourceAddress(CONST HANDLE Handle, CONST DXGKARG_SETVIDPNSOURCEADDRESS *Args)
{
    V3D42_ADAPTER *A = Handle;
    const V3D42_ALLOCATION *Allocation;
    if (!A || !Args) return STATUS_INVALID_PARAMETER;
    if (Args->VidPnSourceId) return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
    if (!V3dHasDisplay(A)) return STATUS_DEVICE_NOT_READY;
    Allocation = Args->hAllocation;
    /* A flipped primary was already copied into the raster by its present job. */
    if (Args->PrimarySegment == V3d42GpuSegment && Allocation && Allocation->Adapter == A &&
        Allocation->Segment == V3d42GpuSegment && Allocation->Pitch)
    {
        InterlockedExchange64(&A->FlipAddress, Args->PrimaryAddress.QuadPart);
        return STATUS_SUCCESS;
    }
    /* The firmware raster cannot move: scanout already reads the only legal primary address. */
    if (Args->PrimarySegment != V3d42ScanoutSegment ||
        Args->PrimaryAddress.QuadPart != A->Display.Scanout.Mode.PhysicAddress.QuadPart ||
        (Allocation && (Allocation->Adapter != A || Allocation->Segment != V3d42ScanoutSegment)))
        return STATUS_INVALID_PARAMETER;
    InterlockedExchange64(&A->FlipAddress, -1);
    return STATUS_SUCCESS;
}

static VOID APIENTRY V3dShadowReference(PVOID Context) { UNREFERENCED_PARAMETER(Context); }
static VOID APIENTRY V3dShadowDereference(PVOID Context) { UNREFERENCED_PARAMETER(Context); }

static NTSTATUS APIENTRY
V3dQueryInterface(PVOID Context, PQUERY_INTERFACE Query)
{
    V3D42_ADAPTER *A = Context;
    RXGK_SHADOW_PRESENT_INTERFACE Interface = {0};
    if (!A || !Query || !Query->InterfaceType || !Query->Interface) return STATUS_INVALID_PARAMETER;
    if (!RtlEqualMemory(Query->InterfaceType, &V3dShadowPresentGuid, sizeof(GUID)) ||
        Query->DeviceUid != DISPLAY_ADAPTER_HW_ID ||
        Query->Version != RXGK_SHADOW_PRESENT_INTERFACE_VERSION_1) return STATUS_NOT_SUPPORTED;
    if (Query->Size < sizeof(Interface)) return STATUS_BUFFER_TOO_SMALL;
    if (!V3dHasDisplay(A)) return STATUS_DEVICE_NOT_READY;
    Interface.Size = sizeof(Interface);
    Interface.Version = RXGK_SHADOW_PRESENT_INTERFACE_VERSION_1;
    Interface.Context = A;
    Interface.InterfaceReference = V3dShadowReference;
    Interface.InterfaceDereference = V3dShadowDereference;
    Interface.Present = Pi4Present;
    *(PRXGK_SHADOW_PRESENT_INTERFACE)Query->Interface = Interface;
    return STATUS_SUCCESS;
}

static BOOLEAN NTAPI
V3dVsyncNotify(PVOID Context)
{
    V3D42_ADAPTER *A = Context;
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Notify = {0};
    Notify.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC;
    Notify.CrtcVsync.VidPnTargetId = 0;
    Notify.CrtcVsync.PhysicalAddress = A->Display.Scanout.Mode.PhysicAddress;
    LONGLONG Flipped = InterlockedCompareExchange64(&A->FlipAddress, 0, 0);
    if (Flipped >= 0) Notify.CrtcVsync.PhysicalAddress.QuadPart = Flipped;
    Notify.CrtcVsync.PhysicalAdapterMask = 1;
    Notify.Flags.ValidPhysicalAdapterMask = 1;
    A->Interface.DxgkCbNotifyInterrupt(A->Interface.DeviceHandle, &Notify);
    A->Interface.DxgkCbQueueDpc(A->Interface.DeviceHandle);
    return TRUE;
}

/* The firmware owns the PixelValve, so a 60 Hz timer paces vblank like the Pi 5 driver without a live latch. */
static VOID NTAPI
V3dVsyncTick(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2)
{
    V3D42_ADAPTER *A = Context;
    BOOLEAN Ignored;
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    NT_ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL && A);
    if (!InterlockedCompareExchange(&A->VsyncOn, 0, 0)) return;
    NT_ASSERT(A->Started && V3dHasDisplay(A));
    (VOID)A->Interface.DxgkCbSynchronizeExecution(A->Interface.DeviceHandle, V3dVsyncNotify, A, 0, &Ignored);
}

static VOID
V3dVsyncStop(V3D42_ADAPTER *A)
{
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    InterlockedExchange(&A->VsyncOn, 0);
    KeCancelTimer(&A->VsyncTimer);
    KeRemoveQueueDpc(&A->VsyncDpc);
    KeFlushQueuedDpcs();
    NT_ASSERT(!A->VsyncOn);
}

static NTSTATUS APIENTRY
V3dControlInterrupt(PVOID Context, CONST DXGK_INTERRUPT_TYPE Type, BOOLEAN Enable)
{
    V3D42_ADAPTER *A = Context;
    LARGE_INTEGER Due;
    if (!A) return STATUS_INVALID_PARAMETER;
    if (Type != DXGK_INTERRUPT_CRTC_VSYNC) return STATUS_NOT_SUPPORTED;
    if (!Enable)
    {
        if (InterlockedExchange(&A->VsyncOn, 0)) KeCancelTimer(&A->VsyncTimer);
        return STATUS_SUCCESS;
    }
    if (!A->Started || !V3dHasDisplay(A)) return STATUS_DEVICE_NOT_READY;
    if (InterlockedExchange(&A->VsyncOn, 1)) return STATUS_SUCCESS;
    Due.QuadPart = -166667;
    KeSetTimerEx(&A->VsyncTimer, Due, 16, &A->VsyncDpc);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dDisplayChildren(PVOID Context, PDXGK_CHILD_DESCRIPTOR Children, ULONG Size)
{
    V3D42_ADAPTER *A = Context;
    if (!A || (Size && !Children)) return STATUS_INVALID_PARAMETER;
    if (!V3dHasDisplay(A))
    {
        if (Size) RtlZeroMemory(Children, Size);
        return STATUS_SUCCESS;
    }
    return Pi4Relations(Context, Children, Size);
}

static NTSTATUS APIENTRY
V3dDisplayChild(PVOID Context, PDXGK_CHILD_STATUS Child, BOOLEAN NonDestructive)
{
    V3D42_ADAPTER *A = Context;
    if (!A || !V3dHasDisplay(A)) return STATUS_NOT_SUPPORTED;
    return Pi4Child(Context, Child, NonDestructive);
}

static NTSTATUS APIENTRY
V3dDisplayDescriptor(PVOID Context, ULONG Uid, PDXGK_DEVICE_DESCRIPTOR Descriptor)
{
    if (!Context || Uid || !Descriptor) return STATUS_INVALID_PARAMETER;
    return STATUS_GRAPHICS_CHILD_DESCRIPTOR_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY
V3dPointerPosition(CONST HANDLE Context, CONST DXGKARG_SETPOINTERPOSITION *Args)
{
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY
V3dPointerShape(CONST HANDLE Context, CONST DXGKARG_SETPOINTERSHAPE *Args)
{
    return STATUS_NOT_SUPPORTED;
}
