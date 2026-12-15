/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Display and render adapter lifecycle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <ntifs.h>
#include <dispmprt.h>
#include "wddm_hw.h"
#include "wddm_segment.h"
#include <libernt/drivers/fdtdrv.h>
#include "v3dres.h"
#include "v3d_page_table.h"
#include "v3d_mmu_caps.h"
#include <libernt/rpi4v3d_umd.h>
#include <libernt/rpi5vc4_umd.h>
#include <libernt/v3d_dma.h>
#include "v3d_native_pte.h"
#include <pseh/pseh2.h>
#include "ct1_clear.h"
#include "segment_fill.h"
#include "display/display.h"

C_ASSERT(PAGE_SIZE == 4096);

#define V3D42_DEVICE_MAGIC 'D42V'
#define V3D42_CONTEXT_MAGIC 'C42V'
#define V3D42_COPY_MAGIC 0x50433234u
#define V3D42_COPY_LIST_VA 0x20000u
#define V3D42_COPY_LIST_BYTES (32u * 1024u)
#define V3D42_COPY_SRC_VA 0x01000000u
#define V3D42_COPY_DST_VA 0x02000000u
#define V3D42_OVERFLOW_VA 0x1f800000u
#define V3D42_OVERFLOW_BYTES (8u * 1024 * 1024)
#define V3D42_OVERFLOW_CHUNK (256u * 1024)
C_ASSERT(V3D42_OVERFLOW_VA + V3D42_OVERFLOW_BYTES <= RPI5VC4_DYNAMIC_GPUVA_START);
C_ASSERT(V3D42_OVERFLOW_BYTES / V3D42_OVERFLOW_CHUNK <= 32);
#define V3D42_COPY_MAX_PAGES 4096u
#define V3D42_PRESENT_FLAG 2u
#define V3D42_NODE_COUNT (RPI5VC4_NODE_TFU + 1)

static KDEFERRED_ROUTINE V3dPhaseWake;
static KDEFERRED_ROUTINE V3dVsyncTick;

typedef struct
{
    PDEVICE_OBJECT Pdo;
    DXGKRNL_INTERFACE Interface;
    V3D42_HW Hardware;
    V3D42_SEGMENT Segment;
    V3D42_SEGMENT Private;
    V3D42_SEGMENT CopyList;
    V3D42_SEGMENT OverflowMemory;
    CT1_OVERFLOW Overflow;
    LONGLONG FlipAddress;
    uint32_t *ApertureTable;
    PI4_DISPLAY Display;
    struct { PVOID Cpu; PHYSICAL_ADDRESS Bus; ULONG Bytes; } CpuSegment;
    KMUTEX Lifecycle;
    KMUTEX NativeMutex;
    CT1_RESIDENCY NativeState;
    HANDLE NativeProcess;
    BOOLEAN NativeDirty;
    EX_RUNDOWN_REF Access;
    KSPIN_LOCK Engine;
    KEVENT PhaseEvent;
    KDPC PhaseDpc;
    KTIMER VsyncTimer;
    KDPC VsyncDpc;
    LONG VsyncOn;
    ULONG ArmedSource;
    BOOLEAN PhaseMaskFailed;
    LIST_ENTRY Pending;
    LIST_ENTRY FreePackets;
    PVOID PacketPool;
    KEVENT DrainEvent;
    PKTHREAD DrainThread;
    BOOLEAN DrainExit;
    UINT QueueDepth;
    BOOLEAN Draining;
    LONG Online, Faulted;
    LONG Completed[V3D42_NODE_COUNT];
    HANDLE NativeHold[4];
    UINT NativeHolds;
    BOOLEAN Quarantined;
    BOOLEAN Started;
} V3D42_ADAPTER;

typedef struct
{
    ULONG Magic, SrcPitch, Width, Height;
    ULONGLONG Src;
    ULONG DstPitch, DstSpace;
    ULONGLONG Dst;
} V3D42_COPY;

enum { V3d42CopyToScanout, V3d42CopyToProcess, V3d42CopyToAperture };

typedef struct
{
    HANDLE Device;
    V3D42_COPY Copy;
} V3D42_VIRTUAL_PRESENT;

C_ASSERT(sizeof(V3D42_VIRTUAL_PRESENT) <= sizeof(RPI5VC4_DMA_PACKET));

typedef struct
{
    ULONG CommandPage;
    HANDLE Device;
    UINT Fence;
    UINT Node;
    RPI5VC4_DMA_PACKET Shared;
    CL42_HEADER Bin;
    BOOLEAN Virtual;
    V3D42_COPY Copy;
} V3D42_PACKET;

typedef struct
{
    LIST_ENTRY Link;
    V3D42_PACKET Packet;
    CT1_BIN Bin;
} V3D42_PENDING;

typedef struct
{
    V3D42_ADAPTER *Adapter;
    LONG Devices;
    ULONG Id;
    uint32_t *Table;
    V3D42_SEGMENT Scratch;
    V3D42_SEGMENT Native;
    BOOLEAN Overflow;
} V3D42_PROCESS;

static LONG V3dProcessIds;

typedef struct
{
    ULONG Magic;
    V3D42_ADAPTER *Adapter;
    V3D42_PROCESS *Process;
    BOOLEAN System;
    BOOLEAN Gdi;
    LONG Children;
    DXGK_DEVICEINFO Info;
} V3D42_DEVICE;

typedef struct
{
    ULONG Magic;
    V3D42_DEVICE *Device;
    HANDLE RuntimeContext;
    ULONGLONG RootOffset;
    BOOLEAN Virtual;
    UINT Node;
} V3D42_CONTEXT;

typedef struct
{
    V3D42_ADAPTER *Adapter;
    LONG Opens;
    UINT PrivateBytes;
    UINT Bytes;
    UINT Logical;
    UINT Segment;
    UINT Width, Height, Pitch;
} V3D42_ALLOCATION;

typedef struct
{
    V3D42_DEVICE *Device;
    V3D42_ALLOCATION *Allocation;
} V3D42_OPEN;

#define PI4_DISPLAY_OF(Context) (&((V3D42_ADAPTER *)(Context))->Display)
#include "display/vidpn.h"
#include "display/ddi.h"
#include "wddm_display.h"

static NTSTATUS V3dDetachNative(V3D42_ADAPTER *Adapter, HANDLE Process);

static NTSTATUS APIENTRY
V3dCreateProcess(HANDLE Handle, DXGKARG_CREATEPROCESS *Args)
{
    V3D42_PROCESS *Process;
    if (!Handle || !Args) return STATUS_INVALID_PARAMETER;
    Process = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Process), 'p42V');
    if (!Process) return STATUS_INSUFFICIENT_RESOURCES;
    Process->Adapter = Handle;
    Process->Id = (ULONG)InterlockedIncrement(&V3dProcessIds);
    NT_ASSERT(Process->Id != 0);
    Process->Devices = 0;
    Process->Table = ExAllocatePoolWithTag(NonPagedPool, Ct1TableBytes, 't42V');
    if (!Process->Table)
    {
        ExFreePoolWithTag(Process, 'p42V');
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Process->Table, Ct1TableBytes);
    RtlZeroMemory(&Process->Scratch, sizeof(Process->Scratch));
    NTSTATUS Status = V3d42CreateSegment(&Process->Scratch, Process->Adapter->Pdo, PAGE_SIZE);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Process->Table, 't42V');
        ExFreePoolWithTag(Process, 'p42V');
        return Status;
    }
    RtlZeroMemory(&Process->Native, sizeof(Process->Native));
    Status = V3d42CreateSegment(&Process->Native, Process->Adapter->Pdo, Ct1TableBytes);
    if (!NT_SUCCESS(Status))
    {
        V3d42DestroySegment(&Process->Scratch);
        ExFreePoolWithTag(Process->Table, 't42V');
        ExFreePoolWithTag(Process, 'p42V');
        return Status;
    }
    RtlZeroMemory(Process->Native.Cpu, Ct1TableBytes);
    Process->Overflow = FALSE;
    if (Process->Adapter->Overflow.Chunks && Process->Adapter->Interface.DxgkCbReserveGpuVirtualAddressRange)
    {
        V3D42_ADAPTER *A = Process->Adapter;
        DXGKARGCB_RESERVEGPUVIRTUALADDRESSRANGE Reserve = {0};
        Reserve.hDxgkProcess = Args->hDxgkProcess;
        Reserve.SizeInBytes = V3D42_OVERFLOW_BYTES;
        Reserve.Alignment = PAGE_SIZE;
        Reserve.BaseAddress = V3D42_OVERFLOW_VA;
        if (NT_SUCCESS(A->Interface.DxgkCbReserveGpuVirtualAddressRange(A->Interface.DeviceHandle, &Reserve)) &&
            Reserve.StartVirtualAddress == V3D42_OVERFLOW_VA)
        {
            ULONG First = V3D42_OVERFLOW_VA >> PAGE_SHIFT;
            NT_ASSERT(A->OverflowMemory.Bytes == A->Overflow.Chunks * V3D42_OVERFLOW_CHUNK);
            for (ULONG Page = 0; Page < (A->OverflowMemory.Bytes >> PAGE_SHIFT); ++Page)
            {
                uint32_t Pte = (3u << 28) | (uint32_t)((A->OverflowMemory.Bus.QuadPart >> PAGE_SHIFT) + Page);
                Process->Table[First + Page] = Pte;
                ((uint32_t *)Process->Native.Cpu)[First + Page] = Pte;
            }
            Process->Overflow = TRUE;
        }
        else
            DbgPrint("rpi4v3d: process %lu has no binner overflow memory\n", Process->Id);
    }
    KeMemoryBarrier();
    Args->hKmdProcess = Process;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dDestroyProcess(HANDLE Handle, HANDLE ProcessHandle)
{
    V3D42_PROCESS *Process = ProcessHandle;
    if (!Handle || !Process || Process->Adapter != Handle) return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(&Process->Devices, 0, 0)) return STATUS_DEVICE_BUSY;
    NTSTATUS Status = V3dDetachNative(Handle, Process);
    if (!NT_SUCCESS(Status)) return Status;
    V3d42DestroySegment(&Process->Native);
    V3d42DestroySegment(&Process->Scratch);
    ExFreePoolWithTag(Process->Table, 't42V');
    ExFreePoolWithTag(Process, 'p42V');
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dCreateDevice(PVOID Adapter, DXGKARG_CREATEDEVICE *Args)
{
    V3D42_ADAPTER *A = Adapter;
    V3D42_DEVICE *Device;
    if (!A || !Args) return STATUS_INVALID_PARAMETER;
    if (!A->Started) return STATUS_DEVICE_NOT_READY;
    if ((Args->Flags.Value & ~3u) || (Args->Flags.SystemDevice && Args->Flags.GdiDevice))
        return STATUS_NOT_SUPPORTED;
    V3D42_PROCESS *Process = Args->hKmdProcess;
    if (Process && Process->Adapter != A) return STATUS_INVALID_PARAMETER;
    Device = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Device), 'd42V');
    if (!Device) return STATUS_INSUFFICIENT_RESOURCES;
    Device->Magic = V3D42_DEVICE_MAGIC;
    Device->Adapter = A;
    Device->Process = Process;
    if (Process) InterlockedIncrement(&Process->Devices);
    Device->System = !!Args->Flags.SystemDevice;
    Device->Gdi = !!Args->Flags.GdiDevice;
    Device->Children = 0;
    RtlZeroMemory(&Device->Info, sizeof(Device->Info));
    Device->Info.DmaBufferSize = PAGE_SIZE;
    Device->Info.DmaBufferSegmentSet = 1;
    Device->Info.DmaBufferPrivateDataSize = sizeof(V3D42_PACKET);
    Args->pInfo = &Device->Info;
    Args->hDevice = Device;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dDestroyDevice(HANDLE Handle)
{
    V3D42_DEVICE *Device = Handle;
    if (!Device) return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(&Device->Children, 0, 0) != 0) return STATUS_DEVICE_BUSY;
    if (Device->Process)
    {
        NT_ASSERT(Device->Process->Adapter == Device->Adapter && Device->Process->Devices > 0);
        InterlockedDecrement(&Device->Process->Devices);
    }
    Device->Magic = 0;
    ExFreePoolWithTag(Device, 'd42V');
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dCreateContext(HANDLE Handle, DXGKARG_CREATECONTEXT *Args)
{
    V3D42_DEVICE *Device = Handle;
    V3D42_CONTEXT *Context;
    DXGK_CREATECONTEXTFLAGS Virtual = {0}, Flags;
    if (!Device || !Args || Args->NodeOrdinal >= V3D42_NODE_COUNT || Args->EngineAffinity != 1)
        return STATUS_INVALID_PARAMETER;
    if (!Device->Adapter->Started) return STATUS_DEVICE_NOT_READY;
    Virtual.VirtualAddressing = 1;
    Flags = Args->Flags;
    if (Flags.GdiContext != Device->Gdi) return STATUS_NOT_SUPPORTED;
    Flags.GdiContext = 0;
    if ((Flags.Value != (Device->System ? 1u : 0u) &&
         (Device->System || !Device->Process || Flags.Value != Virtual.Value)) ||
        Args->PrivateDriverDataSize)
        return STATUS_NOT_SUPPORTED;
    if (Args->NodeOrdinal == RPI5VC4_NODE_TFU && !Args->Flags.VirtualAddressing)
        return STATUS_NOT_SUPPORTED;
    Context = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Context), 'c42V');
    if (!Context) return STATUS_INSUFFICIENT_RESOURCES;
    Context->Magic = V3D42_CONTEXT_MAGIC;
    Context->Device = Device;
    Context->RuntimeContext = Args->hContext;
    Context->RootOffset = 0;
    Context->Virtual = Args->Flags.VirtualAddressing;
    Context->Node = Args->NodeOrdinal;
    NT_ASSERT(Context->Node == RPI5VC4_NODE_3D || Context->Virtual);
    RtlZeroMemory(&Args->ContextInfo, sizeof(Args->ContextInfo));
    Args->ContextInfo.DmaBufferSize = PAGE_SIZE;
    Args->ContextInfo.DmaBufferSegmentSet = Context->Virtual ? 1u << (V3d42ApertureSegment - 1) :
                                                               Device->Info.DmaBufferSegmentSet;
    Args->ContextInfo.DmaBufferPrivateDataSize = Context->Virtual ? sizeof(RPI5VC4_DMA_PACKET) : sizeof(V3D42_PACKET);
    InterlockedIncrement(&Device->Children);
    Args->hContext = Context;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dDestroyContext(HANDLE Handle)
{
    V3D42_CONTEXT *Context = Handle;
    if (!Context) return STATUS_INVALID_PARAMETER;
    NT_ASSERT(Context->Device != NULL && Context->Device->Children > 0);
    InterlockedDecrement(&Context->Device->Children);
    Context->Magic = 0;
    ExFreePoolWithTag(Context, 'c42V');
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dCreateAllocation(HANDLE Handle, DXGKARG_CREATEALLOCATION *Args)
{
    V3D42_ADAPTER *A = Handle;
    DXGK_ALLOCATIONINFO *Info;
    V3D42_ALLOCATION *Allocation;
    UINT Bytes = PAGE_SIZE, Logical = PAGE_SIZE;
    UINT Segment = V3d42GpuSegment;
    ULONGLONG PrimaryBytes = 0;
    ULONG PrimaryWidth = 0, PrimaryHeight = 0, PrimaryPitch = 0;
    BOOLEAN Cached = FALSE;
    if (!A || !Args || !Args->pAllocationInfo) return STATUS_INVALID_PARAMETER;
    if (!A->Started) return STATUS_DEVICE_NOT_READY;
    if (Args->NumAllocations != 1) return STATUS_NOT_SUPPORTED;
    Info = Args->pAllocationInfo;
    if (Info->PrivateDriverDataSize == sizeof(V3D42_STD_ALLOCATION) && Info->pPrivateDriverData &&
        !Args->hResource && !(Args->Flags.Value & ~1u) &&
        (!Args->PrivateDriverDataSize || Args->PrivateDriverDataSize == sizeof(RPI5VC4_RESOURCE_DATA)))
    {
        V3D42_STD_ALLOCATION Data;
        NTSTATUS Status;
        RtlCopyMemory(&Data, Info->pPrivateDriverData, sizeof(Data));
        Allocation = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Allocation), 'a42V');
        if (!Allocation) return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Allocation, sizeof(*Allocation));
        Allocation->Adapter = A;
        Allocation->PrivateBytes = sizeof(Data);
        Status = V3dCreateStandard(A, Info, &Data, Allocation);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Allocation, 'a42V');
            return Status;
        }
        Info->hAllocation = Allocation;
        return STATUS_SUCCESS;
    }
    if (Args->Flags.Value & ~1u) return STATUS_NOT_SUPPORTED;
    if ((Args->Flags.Value || Args->hResource || Args->PrivateDriverDataSize) && !Info->PrivateDriverDataSize)
        return STATUS_NOT_SUPPORTED;
    if (Args->PrivateDriverDataSize)
    {
        RPI5VC4_RESOURCE_DATA Resource;
        if (Args->PrivateDriverDataSize != sizeof(Resource) || !Args->pPrivateDriverData)
            return STATUS_NOT_SUPPORTED;
        _SEH2_TRY
        {
            RtlCopyMemory(&Resource, Args->pPrivateDriverData, sizeof(Resource));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            return _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (Resource.Magic != RPI5VC4_RESOURCE_DATA_MAGIC) return STATUS_NOT_SUPPORTED;
        if (Resource.Version != RPI5VC4_RESOURCE_DATA_VERSION ||
            (Resource.Flags & ~RPI5VC4_RESOURCE_VALID_FLAGS) ||
            (Resource.Layout != RPI5VC4_RESOURCE_LAYOUT_LINEAR &&
             Resource.Layout != RPI5VC4_RESOURCE_LAYOUT_V3D_UIF) ||
            (((Resource.Flags & RPI5VC4_RESOURCE_FLAG_PRIMARY) != 0) !=
             (Resource.PrimaryVidPnSourceId != RPI5VC4_RESOURCE_INVALID_VIDPN_SOURCE)))
            return STATUS_INVALID_PARAMETER;
        /* TODO: scanout resources need contiguous placement for an overlay plane */
        if (Resource.Flags & RPI5VC4_RESOURCE_FLAG_SCANOUT) return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        if ((Resource.Flags & RPI5VC4_RESOURCE_FLAG_PRIMARY) &&
            (Resource.PrimaryVidPnSourceId || Resource.Dimension != RPI5VC4_RESOURCE_DIMENSION_TEXTURE2D ||
             Resource.Format != RPI5VC4_RESOURCE_DXGI_FORMAT_B8G8R8A8_UNORM ||
             !(Resource.BindFlags & RPI5VC4_RESOURCE_BIND_PRESENT) ||
             Resource.Layout != RPI5VC4_RESOURCE_LAYOUT_LINEAR || !Resource.Width || !Resource.Height ||
             Resource.Depth != 1 || Resource.ArraySize != 1 || Resource.MipLevels != 1 ||
             Resource.SampleCount != 1 || Resource.Width > MAXULONG / sizeof(ULONG) ||
             (Resource.Stride && Resource.Stride < Resource.Width * sizeof(ULONG))))
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        if (Resource.Flags & RPI5VC4_RESOURCE_FLAG_PRIMARY)
        {
            PrimaryWidth = Resource.Width;
            PrimaryHeight = Resource.Height;
            PrimaryPitch = Resource.Stride ? Resource.Stride : Resource.Width * sizeof(ULONG);
            PrimaryBytes = (ULONGLONG)PrimaryPitch * Resource.Height;
        }
    }
    if (Info->FlagsWddm2.Value) return STATUS_NOT_SUPPORTED;
    if (Info->PrivateDriverDataSize)
    {
        RPI5VC4_ALLOCATION_DATA Data;
        if (Info->PrivateDriverDataSize != sizeof(Data) || !Info->pPrivateDriverData)
            return STATUS_NOT_SUPPORTED;
        _SEH2_TRY
        {
            RtlCopyMemory(&Data, Info->pPrivateDriverData, sizeof(Data));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            return _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (Data.Flags & ~RPI5VC4_ALLOCATION_VALID_FLAGS) return STATUS_INVALID_PARAMETER;
        if (!Data.Size || Data.Size > MAXULONG - (PAGE_SIZE - 1) ||
            (Info->Size && Info->Size != Data.Size)) return STATUS_INVALID_PARAMETER;
        if (!V3dHasDisplay(A)) return STATUS_DEVICE_NOT_READY;
        Segment = V3d42ApertureSegment;
        Cached = (Data.Flags & RPI5VC4_ALLOCATION_CPU_CACHED) != 0;
        Bytes = (Data.Size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        Logical = Data.Size;
        if (PrimaryBytes > Logical) return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        /* The present copy reads a primary by physical address, so it must be contiguous. */
        if (PrimaryBytes)
        {
            if (Bytes > A->Segment.Bytes) return STATUS_GRAPHICS_NO_VIDEO_MEMORY;
            Segment = V3d42GpuSegment;
            Cached = FALSE;
        }
    }
    else if (Info->Size && Info->Size != PAGE_SIZE) return STATUS_NOT_SUPPORTED;
    Allocation = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Allocation), 'a42V');
    if (!Allocation) return STATUS_INSUFFICIENT_RESOURCES;
    Allocation->Adapter = A;
    Allocation->Opens = 0;
    Allocation->PrivateBytes = Info->PrivateDriverDataSize;
    Allocation->Bytes = Bytes;
    Allocation->Logical = Logical;
    Allocation->Segment = Segment;
    Allocation->Width = PrimaryWidth;
    Allocation->Height = PrimaryHeight;
    Allocation->Pitch = PrimaryPitch;
    Info->Size = Bytes;
    Info->Alignment = PAGE_SIZE;
    Info->PreferredSegment.Value = 0;
    Info->PreferredSegment.SegmentId0 = Segment;
    Info->SupportedReadSegmentSet = Info->SupportedWriteSegmentSet = 1u << (Segment - 1);
    Info->FlagsWddm2.CpuVisible = 1;
    Info->FlagsWddm2.Cached = Cached;
    Info->FlagsWddm2.AccessedPhysically = Segment != V3d42ApertureSegment;
    Info->hAllocation = Allocation;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dDestroyAllocation(HANDLE Handle, CONST DXGKARG_DESTROYALLOCATION *Args)
{
    UINT I, J;
    if (!Handle || !Args || (Args->NumAllocations && !Args->phAllocation))
        return STATUS_INVALID_PARAMETER;
    if (Args->Flags.Value & ~1u) return STATUS_NOT_SUPPORTED;
    if (!Args->NumAllocations) return Args->Flags.DestroyResource ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    for (I = 0; I < Args->NumAllocations; ++I)
    {
        V3D42_ALLOCATION *Allocation = Args->phAllocation[I];
        if (!Allocation || Allocation->Adapter != Handle) return STATUS_INVALID_PARAMETER;
        if (InterlockedCompareExchange(&Allocation->Opens, 0, 0)) return STATUS_DEVICE_BUSY;
        for (J = 0; J < I; ++J)
            if (Args->phAllocation[J] == Allocation) return STATUS_INVALID_PARAMETER;
    }
    for (I = 0; I < Args->NumAllocations; ++I)
        ExFreePoolWithTag(Args->phAllocation[I], 'a42V');
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dOpenAllocation(HANDLE Handle, CONST DXGKARG_OPENALLOCATION *Args)
{
    V3D42_DEVICE *Device = Handle;
    DXGKARGCB_GETHANDLEDATA Lookup = {0};
    V3D42_ALLOCATION *Allocation;
    V3D42_OPEN *Open;
    if (!Device || !Args || !Args->pOpenAllocation) return STATUS_INVALID_PARAMETER;
    /* Create binds the creating device; without it another device opens an existing shared allocation. */
    if (Args->NumAllocations != 1 || (Args->Flags.Value & ~3u) ||
        (Args->PrivateDriverSize && Args->PrivateDriverSize != sizeof(RPI5VC4_RESOURCE_DATA)) ||
        Args->SubresourceIndex || Args->SubresourceOffset || Args->Pitch)
        return STATUS_NOT_SUPPORTED;
    if (!Device->Adapter->Started || !Device->Adapter->Interface.DxgkCbGetHandleData)
        return STATUS_DEVICE_NOT_READY;
    Lookup.hObject = Args->pOpenAllocation->hAllocation;
    Lookup.Type = DXGK_HANDLE_ALLOCATION;
    Allocation = Device->Adapter->Interface.DxgkCbGetHandleData(&Lookup);
    if (!Allocation || Allocation->Adapter != Device->Adapter) return STATUS_INVALID_PARAMETER;
    if (Allocation->PrivateBytes != Args->pOpenAllocation->PrivateDriverDataSize)
        return STATUS_INVALID_PARAMETER;
    Open = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Open), 'o42V');
    if (!Open) return STATUS_INSUFFICIENT_RESOURCES;
    Open->Device = Device;
    Open->Allocation = Allocation;
    InterlockedIncrement(&Allocation->Opens);
    InterlockedIncrement(&Device->Children);
    Args->pOpenAllocation->hDeviceSpecificAllocation = Open;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dCloseAllocation(HANDLE Handle, CONST DXGKARG_CLOSEALLOCATION *Args)
{
    V3D42_DEVICE *Device = Handle;
    UINT I, J;
    if (!Device || !Args || !Args->NumAllocations || !Args->phAllocation)
        return STATUS_INVALID_PARAMETER;
    for (I = 0; I < Args->NumAllocations; ++I)
    {
        V3D42_OPEN *Open = Args->phAllocation[I];
        if (!Open || Open->Device != Device) return STATUS_INVALID_PARAMETER;
        for (J = 0; J < I; ++J)
            if (Args->phAllocation[J] == Open) return STATUS_INVALID_PARAMETER;
    }
    for (I = 0; I < Args->NumAllocations; ++I)
    {
        V3D42_OPEN *Open = Args->phAllocation[I];
        NT_ASSERT(Open->Allocation->Opens > 0 && Device->Children > 0);
        InterlockedDecrement(&Open->Allocation->Opens);
        InterlockedDecrement(&Device->Children);
        ExFreePoolWithTag(Open, 'o42V');
    }
    return STATUS_SUCCESS;
}

static KSTART_ROUTINE V3dDrainThread;

static NTSTATUS APIENTRY
V3dAdd(CONST PDEVICE_OBJECT Pdo, PVOID *Context)
{
    V3D42_ADAPTER *A;
    HANDLE Thread;
    NTSTATUS Status;
    if (!Pdo || !Context) return STATUS_INVALID_PARAMETER;
    *Context = NULL;
    A = ExAllocatePoolWithTag(NonPagedPool, sizeof(*A), 'r42V');
    if (!A) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(A, sizeof(*A));
    enum { PacketSlots = 4 }; /* Two hardware-dispatched fences plus callback retirement. */
    C_ASSERT(PacketSlots <= RTL_NUMBER_OF(A->NativeHold));
    A->PacketPool = ExAllocatePoolWithTag(NonPagedPool, PacketSlots * sizeof(V3D42_PENDING), 'q42V');
    if (!A->PacketPool)
    {
        ExFreePoolWithTag(A, 'r42V');
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    KeInitializeEvent(&A->DrainEvent, SynchronizationEvent, FALSE);
    /* A shared system worker can be held by graphics kernel waits that need this queue to progress. */
    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, V3dDrainThread, A);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(A->PacketPool, 'q42V');
        ExFreePoolWithTag(A, 'r42V');
        return Status;
    }
    NT_VERIFY(NT_SUCCESS(ObReferenceObjectByHandle(Thread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode,
                                                   (PVOID *)&A->DrainThread, NULL)));
    ZwClose(Thread);
    InitializeListHead(&A->FreePackets);
    for (UINT I = 0; I < PacketSlots; ++I)
        InsertTailList(&A->FreePackets, &((V3D42_PENDING *)A->PacketPool)[I].Link);
    A->Pdo = Pdo;
    ObReferenceObject(Pdo);
    A->Display.Pdo = Pdo;
    KeInitializeMutex(&A->Display.Mutex, 0);
    KeInitializeSpinLock(&A->Display.SystemLock);
    KeInitializeMutex(&A->Lifecycle, 0);
    KeInitializeMutex(&A->NativeMutex, 0);
    KeInitializeSpinLock(&A->Engine);
    KeInitializeEvent(&A->PhaseEvent, SynchronizationEvent, FALSE);
    KeInitializeDpc(&A->PhaseDpc, V3dPhaseWake, A);
    KeInitializeTimer(&A->VsyncTimer);
    KeInitializeDpc(&A->VsyncDpc, V3dVsyncTick, A);
    InitializeListHead(&A->Pending);
    ExInitializeRundownProtection(&A->Access);
    ExRundownCompleted(&A->Access);
    *Context = A;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY V3dStop(PVOID Context);

static NTSTATUS
V3dStartLocked(PVOID Context, PDXGK_START_INFO Start, PDXGKRNL_INTERFACE Interface,
         PULONG Sources, PULONG Children)
{
    V3D42_ADAPTER *A = Context;
    NTSTATUS Status;
    if (!A || !Start || !Interface || !Sources || !Children) return STATUS_INVALID_PARAMETER;
    if (A->Started || A->Quarantined) return STATUS_INVALID_DEVICE_STATE;
    if (!Interface->DxgkCbNotifyInterrupt || !Interface->DxgkCbNotifyDpc ||
        !Interface->DxgkCbQueueDpc || !Interface->DxgkCbSynchronizeExecution)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Status = V3d42OpenHardware(&A->Hardware, Interface, A->Pdo);
    if (!NT_SUCCESS(Status)) return Status;
    /* Every Gallium buffer lives here, and presenting adds a job per frame; take the largest contiguous size available. */
    Status = STATUS_INSUFFICIENT_RESOURCES;
    for (ULONG Bytes = V3D42_SEGMENT_BYTES; !NT_SUCCESS(Status) && Bytes >= V3D42_SEGMENT_MIN_BYTES; Bytes /= 2)
        Status = V3d42CreateSegment(&A->Segment, A->Pdo, Bytes);
    if (NT_SUCCESS(Status)) DbgPrint("rpi4v3d: V3D segment %lu MB\n", A->Segment.Bytes >> 20);
    if (NT_SUCCESS(Status))
        Status = V3d42CreateSegment(&A->Private, A->Pdo, Ct1TableBytes);
    if (!NT_SUCCESS(Status))
    {
        NTSTATUS Cleanup = V3d42CloseHardware(&A->Hardware);
        V3d42DestroySegment(&A->Private);
        V3d42DestroySegment(&A->Segment);
        return NT_SUCCESS(Cleanup) ? Status : Cleanup;
    }
    A->Interface = *Interface;
    if (NT_SUCCESS(V3d42CreateSegment(&A->CopyList, A->Pdo, V3D42_COPY_LIST_BYTES)))
    {
        uint32_t *Table = A->Private.Cpu;
        for (ULONG Page = 0; Page < (V3D42_COPY_LIST_BYTES >> PAGE_SHIFT); ++Page)
        {
            NT_ASSERT(!Table[(V3D42_COPY_LIST_VA >> PAGE_SHIFT) + Page]);
            Table[(V3D42_COPY_LIST_VA >> PAGE_SHIFT) + Page] =
                (1u << 28) | (uint32_t)((A->CopyList.Bus.QuadPart >> PAGE_SHIFT) + Page);
        }
        KeMemoryBarrier();
    }
    NT_ASSERT(!A->ApertureTable);
    A->ApertureTable = ExAllocatePoolWithTag(NonPagedPool, V3D42_APERTURE_PAGES * sizeof(uint32_t), 'g42V');
    if (A->ApertureTable) RtlZeroMemory(A->ApertureTable, V3D42_APERTURE_PAGES * sizeof(uint32_t));
    for (ULONG Bytes = V3D42_OVERFLOW_BYTES; !A->OverflowMemory.Cpu && Bytes >= V3D42_OVERFLOW_CHUNK; Bytes /= 2)
        (VOID)V3d42CreateSegment(&A->OverflowMemory, A->Pdo, Bytes);
    A->Overflow = (CT1_OVERFLOW){V3D42_OVERFLOW_VA, V3D42_OVERFLOW_CHUNK,
                                 A->OverflowMemory.Cpu ? A->OverflowMemory.Bytes / V3D42_OVERFLOW_CHUNK : 0, 0};
    DbgPrint("rpi4v3d: binner overflow %lu KB\n", A->Overflow.Chunks * (V3D42_OVERFLOW_CHUNK >> 10));
    A->Started = TRUE;
    A->FlipAddress = -1;
    InterlockedExchange(&A->Faulted, 0);
    for (ULONG Node = 0; Node < V3D42_NODE_COUNT; ++Node) InterlockedExchange(&A->Completed[Node], 0);
    InterlockedExchange(&A->Online, 1);
    ExReInitializeRundownProtection(&A->Access);
    Status = V3dStartDisplay(A, Interface);
    if (!NT_SUCCESS(Status))
    {
        NTSTATUS Stop = V3dStop(A);
        NT_ASSERT(!A->Started && !V3dHasDisplay(A));
        return NT_SUCCESS(Stop) ? Status : Stop;
    }
    *Sources = *Children = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dStart(PVOID Context, PDXGK_START_INFO Start, PDXGKRNL_INTERFACE Interface,
         PULONG Sources, PULONG Children)
{
    V3D42_ADAPTER *A = Context;
    NTSTATUS Status;
    if (!A) return STATUS_INVALID_PARAMETER;
    KeWaitForSingleObject(&A->Lifecycle, Executive, KernelMode, FALSE, NULL);
    Status = V3dStartLocked(A, Start, Interface, Sources, Children);
    KeReleaseMutex(&A->Lifecycle, FALSE);
    return Status;
}

static BOOLEAN
V3dEnter(V3D42_ADAPTER *A)
{
    if (!ExAcquireRundownProtection(&A->Access)) return FALSE;
    if (InterlockedCompareExchange(&A->Online, 0, 0) &&
        !InterlockedCompareExchange(&A->Faulted, 0, 0)) return TRUE;
    ExReleaseRundownProtection(&A->Access);
    return FALSE;
}

static VOID
V3dQuiesce(V3D42_ADAPTER *A)
{
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!A->Online) return;
    ExWaitForRundownProtectionRelease(&A->Access);
    ExRundownCompleted(&A->Access);
    InterlockedExchange(&A->Online, 0);
    KeRemoveQueueDpc(&A->PhaseDpc);
    KeFlushQueuedDpcs();
    (void)V3dDetachNative(A, NULL);
}

static NTSTATUS APIENTRY
V3dStop(PVOID Context)
{
    V3D42_ADAPTER *A = Context;
    NTSTATUS Status;
    if (!A) return STATUS_INVALID_PARAMETER;
    KeWaitForSingleObject(&A->Lifecycle, Executive, KernelMode, FALSE, NULL);
    V3dVsyncStop(A);
    V3dQuiesce(A);
    V3dDropDisplay(A);
    A->Started = FALSE;
    if (A->ApertureTable)
    {
        ExFreePoolWithTag(A->ApertureTable, 'g42V');
        A->ApertureTable = NULL;
    }
    /* TODO: reset V3D after an uncertain job instead of leaking every buffer it could still reach */
    if (A->Quarantined)
        Status = STATUS_DEVICE_HARDWARE_ERROR;
    else
    {
        NT_ASSERT(!A->Overflow.Used);
        RtlZeroMemory(&A->Overflow, sizeof(A->Overflow));
        V3d42DestroySegment(&A->OverflowMemory);
        V3d42DestroySegment(&A->Segment);
        V3d42DestroySegment(&A->Private);
        V3d42DestroySegment(&A->CopyList);
        Status = V3d42CloseHardware(&A->Hardware);
    }
    KeReleaseMutex(&A->Lifecycle, FALSE);
    return Status;
}

static NTSTATUS APIENTRY
V3dRemove(PVOID Context)
{
    V3D42_ADAPTER *A = Context;
    NTSTATUS Status;
    if (!A) return STATUS_INVALID_PARAMETER;
    Status = V3dStop(A);
    if (!A->Quarantined)
    {
        NT_ASSERT(!A->Draining && !A->QueueDepth);
        A->DrainExit = TRUE;
        KeSetEvent(&A->DrainEvent, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(A->DrainThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(A->DrainThread);
        ExFreePoolWithTag(A->PacketPool, 'q42V');
        ObDereferenceObject(A->Pdo);
        ExFreePoolWithTag(A, 'r42V');
    }
    return Status;
}

static NTSTATUS APIENTRY
V3dPower(PVOID Context, ULONG Uid, DEVICE_POWER_STATE State, POWER_ACTION Action)
{
    V3D42_ADAPTER *A = Context;
    NTSTATUS Status;
    if (!A || Uid != DISPLAY_ADAPTER_HW_ID) return STATUS_INVALID_PARAMETER;
    if (State < PowerDeviceD0 || State > PowerDeviceD3) return STATUS_INVALID_PARAMETER;
    KeWaitForSingleObject(&A->Lifecycle, Executive, KernelMode, FALSE, NULL);
    if (!A->Started) Status = STATUS_DEVICE_NOT_READY;
    else if (State == PowerDeviceD0)
    {
        Status = A->Faulted ? STATUS_DEVICE_HARDWARE_ERROR : A->Hardware.Open ? STATUS_SUCCESS :
                 V3d42OpenHardware(&A->Hardware, &A->Interface, A->Pdo);
        if (NT_SUCCESS(Status) && !A->Online)
        {
            InterlockedExchange(&A->Online, 1);
            ExReInitializeRundownProtection(&A->Access);
        }
    }
    else
    {
        V3dQuiesce(A);
        Status = A->Quarantined ? STATUS_DEVICE_HARDWARE_ERROR : V3d42CloseHardware(&A->Hardware);
    }
    KeReleaseMutex(&A->Lifecycle, FALSE);
    return Status;
}

static NTSTATUS APIENTRY
V3dRender(HANDLE Handle, DXGKARG_RENDER *Args)
{
    if (!Handle || !Args) return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

static BOOLEAN NTAPI
V3dLineConnected(PVOID Context)
{
    return TRUE;
}

/* The adapter is MultiEngineAware, so Patch and SubmitCommand name the context rather than the device. */
static V3D42_DEVICE *
V3dPhysicalDevice(HANDLE Handle)
{
    const V3D42_CONTEXT *Context = Handle;
    if (!Context || Context->Magic != V3D42_CONTEXT_MAGIC || Context->Virtual || Context->Node != RPI5VC4_NODE_3D)
        return NULL;
    NT_ASSERT(Context->Device && Context->Device->Magic == V3D42_DEVICE_MAGIC);
    return Context->Device;
}

static NTSTATUS
V3dPatchCopy(V3D42_ADAPTER *A, CONST DXGKARG_PATCH *Args, const V3D42_DEVICE *Device, V3D42_COPY *Copy)
{
    const DXGK_ALLOCATIONLIST *Source, *Destination;
    const V3D42_OPEN *From, *To;
    ULONGLONG SrcBase, Offset;
    *Copy = ((const V3D42_PACKET *)Args->pDmaBufferPrivateData)->Copy;
    if (Args->AllocationListSize != DXGK_PRESENT_MAX_INDEX + 1 || !V3dHasDisplay(A) || !A->ApertureTable)
        return STATUS_INVALID_PARAMETER;
    Source = &Args->pAllocationList[DXGK_PRESENT_SOURCE_INDEX];
    Destination = &Args->pAllocationList[DXGK_PRESENT_DESTINATION_INDEX];
    From = Source->hDeviceSpecificAllocation;
    To = Destination->hDeviceSpecificAllocation;
    if (Copy->Magic != V3D42_COPY_MAGIC || Copy->DstSpace != V3d42CopyToAperture || !Copy->Width || !Copy->Height ||
        !From || !To || From->Device != Device || To->Device != Device ||
        From->Allocation->Adapter != A || To->Allocation->Adapter != A ||
        From->Allocation->Segment != Source->SegmentId || To->Allocation->Segment != Destination->SegmentId ||
        Destination->SegmentId != V3d42ApertureSegment || !Destination->WriteOperation ||
        Copy->SrcPitch != From->Allocation->Pitch || Copy->DstPitch != To->Allocation->Pitch ||
        Copy->Width > min(From->Allocation->Width, To->Allocation->Width) ||
        Copy->Width > Copy->SrcPitch / 4 || Copy->Width > Copy->DstPitch / 4 ||
        Copy->Src > From->Allocation->Bytes ||
        (ULONGLONG)Copy->SrcPitch * (Copy->Height - 1) + Copy->Width * 4 > From->Allocation->Bytes - Copy->Src ||
        Copy->Dst > To->Allocation->Bytes ||
        (ULONGLONG)Copy->DstPitch * (Copy->Height - 1) + Copy->Width * 4 > To->Allocation->Bytes - Copy->Dst)
        return STATUS_INVALID_PARAMETER;
    if (Source->SegmentId == V3d42ScanoutSegment)
    {
        if (Source->PhysicalAddress.QuadPart != A->Display.Scanout.Mode.PhysicAddress.QuadPart ||
            From->Allocation->Bytes != A->Display.Scanout.Bytes) return STATUS_INVALID_PARAMETER;
        SrcBase = Source->PhysicalAddress.QuadPart;
    }
    else
    {
        if (Source->SegmentId != V3d42GpuSegment || Source->PhysicalAddress.QuadPart < 0 ||
            (ULONGLONG)Source->PhysicalAddress.QuadPart > A->Segment.Bytes ||
            From->Allocation->Bytes > A->Segment.Bytes - Source->PhysicalAddress.QuadPart)
            return STATUS_INVALID_PARAMETER;
        SrcBase = A->Segment.Bus.QuadPart + Source->PhysicalAddress.QuadPart;
    }
    Offset = Destination->PhysicalAddress.QuadPart;
    if (Destination->PhysicalAddress.QuadPart < 0 || (Offset & (PAGE_SIZE - 1)) || Offset >= V3D42_APERTURE_BYTES ||
        To->Allocation->Bytes > V3D42_APERTURE_BYTES - Offset) return STATUS_INVALID_PARAMETER;
    Copy->Src += SrcBase;
    Copy->Dst += Offset;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dPatch(HANDLE Handle, CONST DXGKARG_PATCH *Args)
{
    V3D42_ADAPTER *A = Handle;
    V3D42_PACKET Packet = {0};
    BOOLEAN Connected = FALSE;
    NTSTATUS Status;
    V3D42_DEVICE *Device = Args ? V3dPhysicalDevice(Args->hContext) : NULL;
    if (!A || !Args || !Device || !Args->pDmaBuffer || !Args->pDmaBufferPrivateData ||
        Args->DmaBufferSegmentId != 1 || Args->DmaBufferSubmissionStartOffset ||
        Args->DmaBufferSubmissionEndOffset < sizeof(UINT) ||
        Args->DmaBufferSubmissionEndOffset > Args->DmaBufferSize ||
        Args->DmaBufferPrivateDataSubmissionStartOffset ||
        Args->DmaBufferPrivateDataSubmissionEndOffset != sizeof(Packet) ||
        Args->DmaBufferPrivateDataSize < sizeof(Packet) || !Args->SubmissionFenceId ||
        !Args->pAllocationList || !Args->AllocationListSize || Args->PatchLocationListSize ||
        Args->PatchLocationListSubmissionStart || Args->PatchLocationListSubmissionLength)
        return STATUS_INVALID_PARAMETER;
    if (Args->Flags.Value != V3D42_PRESENT_FLAG || Args->EngineOrdinal) return STATUS_NOT_SUPPORTED;
    if ((Args->DmaBufferPhysicalAddress.QuadPart & (PAGE_SIZE - 1)) ||
        (ULONGLONG)Args->DmaBufferPhysicalAddress.QuadPart > A->Segment.Bytes - PAGE_SIZE)
        return STATUS_INVALID_PARAMETER;
    if (!V3dEnter(A)) return STATUS_DEVICE_NOT_READY;
    Packet.CommandPage = Args->DmaBufferPhysicalAddress.LowPart;
    Status = STATUS_INVALID_PARAMETER;
    if (MmGetPhysicalAddress(Args->pDmaBuffer).QuadPart !=
        A->Segment.Bus.QuadPart + Packet.CommandPage) goto Exit;
    if (Args->DmaBufferSubmissionEndOffset != sizeof(UINT) ||
        *(const UINT *)Args->pDmaBuffer != V3D42_COPY_MAGIC) goto Exit;
    Status = V3dPatchCopy(A, Args, Device, &Packet.Copy);
    if (!NT_SUCCESS(Status)) goto Exit;
    Status = A->Interface.DxgkCbSynchronizeExecution(A->Interface.DeviceHandle, V3dLineConnected,
                                                     NULL, 0, &Connected);
    if (!NT_SUCCESS(Status) || !Connected)
    {
        ExReleaseRundownProtection(&A->Access);
        return NT_SUCCESS(Status) ? STATUS_DEVICE_NOT_READY : Status;
    }
    Packet.Device = Device;
    Packet.Fence = Args->SubmissionFenceId;
    RtlCopyMemory(Args->pDmaBufferPrivateData, &Packet, sizeof(Packet));
Exit:
    ExReleaseRundownProtection(&A->Access);
    return Status;
}

static NTSTATUS
V3dUpdateProcessTable(V3D42_ADAPTER *Adapter, CONST DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE *Update)
{
    V3D42_PROCESS *Process = Update->hProcess;
    ULONG Encoded[1u << V3D42_GPUVA_INDEX_BITS];
    ULONGLONG First = Update->FirstPteVirtualAddress >> PAGE_SHIFT;
    PHYSICAL_ADDRESS Scratch;
    KIRQL OldIrql;
    BOOLEAN Resident;

    if (!Process || Process->Adapter != Adapter || !Process->Table || !Process->Native.Cpu ||
        Update->UpdateMode != DXGK_PAGETABLEUPDATE_CPU_VIRTUAL ||
        Update->PageTableLevel >= V3D42_GPUVA_LEVELS || !Update->PageTableAddress.CpuVirtual ||
        !Update->pPageTableEntries || !Update->NumPageTableEntries ||
        Update->StartIndex >= RTL_NUMBER_OF(Encoded) ||
        Update->NumPageTableEntries > RTL_NUMBER_OF(Encoded) - Update->StartIndex ||
        Update->Flags.Use64KBPages || (Update->FirstPteVirtualAddress & (PAGE_SIZE - 1)))
        return STATUS_INVALID_PARAMETER;
    if (Update->PageTableLevel) return STATUS_SUCCESS;
    if (First >= V3D42_PT_ENTRIES || Update->NumPageTableEntries > V3D42_PT_ENTRIES - First)
        return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
    NT_ASSERT(!Process->Overflow || First + Update->NumPageTableEntries <= (V3D42_OVERFLOW_VA >> PAGE_SHIFT) ||
              First >= ((V3D42_OVERFLOW_VA + V3D42_OVERFLOW_BYTES) >> PAGE_SHIFT));

    Scratch = Process->Scratch.Bus;
    for (UINT Index = 0; Index < Update->NumPageTableEntries; ++Index)
    {
        CONST DXGK_PTE *Pte = &Update->pPageTableEntries[Update->Flags.Repeat ? 0 : Index];
        DXGK_PTE Local = *Pte;
        ULONGLONG Base = Adapter->Segment.Bus.QuadPart, Bytes = Adapter->Segment.Bytes;
        if (Local.Valid && Local.Segment == V3d42ScanoutSegment)
        {
            if (!V3dHasDisplay(Adapter)) return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
            Base = Adapter->Display.Scanout.Mode.PhysicAddress.QuadPart;
            Bytes = Adapter->Display.Scanout.Bytes;
            Local.Segment = V3d42GpuSegment;
        }
        NTSTATUS Status = V3dEncodeNativePte(&Local, V3d42GpuSegment, Base, Bytes, &Scratch, &Encoded[Index]);
        if (!NT_SUCCESS(Status)) return Status;
    }
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&Adapter->NativeMutex, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&Adapter->Engine, &OldIrql);
    Resident = Adapter->NativeState.Active &&
               Adapter->NativeState.Pfn == (ULONG)(Process->Native.Bus.QuadPart >> PAGE_SHIFT);
    if (Adapter->Faulted || Adapter->Quarantined || (Adapter->Draining && Resident))
    {
        KeReleaseSpinLock(&Adapter->Engine, OldIrql);
        KeReleaseMutex(&Adapter->NativeMutex, FALSE);
        return STATUS_DEVICE_BUSY;
    }
    RtlCopyMemory(Process->Table + First, Encoded, Update->NumPageTableEntries * sizeof(ULONG));
    RtlCopyMemory((PULONG)Process->Native.Cpu + First, Encoded,
                  Update->NumPageTableEntries * sizeof(ULONG));
    if (Resident) Adapter->NativeDirty = TRUE;
    KeMemoryBarrier();
    KeReleaseSpinLock(&Adapter->Engine, OldIrql);
    KeReleaseMutex(&Adapter->NativeMutex, FALSE);
    return STATUS_SUCCESS;
}

/* Records the pages behind the aperture so a physical copy can address them; dxgkrnl keeps a range mapped while work that uses it is pending. */
static NTSTATUS
V3dMapAperture(V3D42_ADAPTER *A, CONST DXGKARG_BUILDPAGINGBUFFER *Args)
{
    BOOLEAN Map = Args->Operation == DXGK_OPERATION_MAP_APERTURE_SEGMENT;
    SIZE_T First = Map ? Args->MapApertureSegment.OffsetInPages : Args->UnmapApertureSegment.OffsetInPages;
    SIZE_T Count = Map ? Args->MapApertureSegment.NumberOfPages : Args->UnmapApertureSegment.NumberOfPages;
    UINT Segment = Map ? Args->MapApertureSegment.SegmentId : Args->UnmapApertureSegment.SegmentId;
    const PFN_NUMBER *Pfns = NULL;
    uint32_t Dummy = 0;
    KIRQL Irql;
    if (Segment != V3d42ApertureSegment || !Count || First >= V3D42_APERTURE_PAGES ||
        Count > V3D42_APERTURE_PAGES - First) return STATUS_INVALID_PARAMETER;
    if (Map)
    {
        PMDL Mdl = Args->MapApertureSegment.pMdl;
        ULONG MdlOffset = Args->MapApertureSegment.MdlOffset;
        SIZE_T Span;
        if (!Mdl) return STATUS_INVALID_PARAMETER;
        Span = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl));
        if (MdlOffset > Span || Count > Span - MdlOffset) return STATUS_INVALID_PARAMETER;
        Pfns = MmGetMdlPfnArray(Mdl) + MdlOffset;
        for (SIZE_T Page = 0; Page < Count; ++Page)
            if (Pfns[Page] > V3D_PTE_PAGE_NUMBER_MASK) return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
    }
    else if (Args->UnmapApertureSegment.DummyPage.QuadPart)
    {
        ULONGLONG Page = (ULONGLONG)Args->UnmapApertureSegment.DummyPage.QuadPart;
        if ((Page & (PAGE_SIZE - 1)) || (Page >> PAGE_SHIFT) > V3D_PTE_PAGE_NUMBER_MASK)
            return STATUS_INVALID_PARAMETER;
        Dummy = V3D_PTE_VALID | (uint32_t)(Page >> PAGE_SHIFT);
    }
    if (!A->ApertureTable) return STATUS_SUCCESS;
    KeAcquireSpinLock(&A->Engine, &Irql);
    for (SIZE_T Page = 0; Page < Count; ++Page)
        A->ApertureTable[First + Page] = Map ? V3D_PTE_VALID | V3D_PTE_WRITEABLE | (uint32_t)Pfns[Page] : Dummy;
    KeReleaseSpinLock(&A->Engine, Irql);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dBuildPaging(HANDLE Handle, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    V3D42_ADAPTER *A = Handle;
    NTSTATUS Status;
    if (!A || !Args) return STATUS_INVALID_PARAMETER;
    if (!V3dEnter(A)) return STATUS_DEVICE_NOT_READY;
    if (Args->Operation == DXGK_OPERATION_UPDATE_PAGE_TABLE)
        Status = V3dUpdateProcessTable(A, &Args->UpdatePageTable);
    else if (Args->Operation == DXGK_OPERATION_FLUSH_TLB)
    {
        V3D42_PROCESS *Process = Args->FlushTlb.hProcess;
        ULONGLONG Start = Args->FlushTlb.StartVirtualAddress, End = Args->FlushTlb.EndVirtualAddress;
        Status = Process && Process->Adapter == A && (!(Start || End) || Start < End) &&
                 End <= (1ULL << V3D42_GPUVA_BITS) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }
    else if (Args->Operation == DXGK_OPERATION_NOTIFY_RESIDENCY) Status = STATUS_SUCCESS;
    else if (Args->Operation == DXGK_OPERATION_MAP_APERTURE_SEGMENT ||
             Args->Operation == DXGK_OPERATION_UNMAP_APERTURE_SEGMENT) Status = V3dMapAperture(A, Args);
    else if (Args->Operation == DXGK_OPERATION_DISCARD_CONTENT) Status = STATUS_SUCCESS;
    else Status = Args->Operation == DXGK_OPERATION_FILL && Args->Fill.Destination.SegmentId != V3d42GpuSegment ?
             V3dFillSegment(A, Args) : V3d42BuildPaging(&A->Segment, Args);
    if (NT_SUCCESS(Status)) KeMemoryBarrier();
    ExReleaseRundownProtection(&A->Access);
    return Status;
}

typedef struct
{
    V3D42_ADAPTER *Adapter;
    ULONGLONG Deadline;
    ULONG PhaseSource;
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Notify;
    const V3D42_PACKET *Packet;
    uint32_t *BinOwner;
} V3D42_EXECUTION;

static uint32_t
V3dRead(void *Context, int Core, unsigned Reg)
{
    V3D42_HW *Hw = &((V3D42_EXECUTION *)Context)->Adapter->Hardware;
    return READ_REGISTER_ULONG((PULONG)((PUCHAR)(Core ? Hw->Core : Hw->Hub) + Reg));
}

static void
V3dWrite(void *Context, int Core, unsigned Reg, uint32_t Value)
{
    V3D42_HW *Hw = &((V3D42_EXECUTION *)Context)->Adapter->Hardware;
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)(Core ? Hw->Core : Hw->Hub) + Reg), Value);
}

static void V3dBarrier(void);

static int
V3dOverflow(V3D42_EXECUTION *X)
{
    CT1_IO Io = {X, V3dRead, V3dWrite, NULL, V3dBarrier};
    if (!X->BinOwner) return 0;
    NT_ASSERT(KeGetCurrentThread() == X->Adapter->DrainThread);
    return V3d42ServiceOverflow(&Io, &X->Adapter->Overflow, X->BinOwner);
}

#include "phase_wait.h"

static void V3dBarrier(void) { KeMemoryBarrier(); }

static NTSTATUS
V3dDetachNative(V3D42_ADAPTER *Adapter, HANDLE Process)
{
    NTSTATUS Status = STATUS_SUCCESS;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&Adapter->NativeMutex, Executive, KernelMode, FALSE, NULL);
    if ((!Process || Adapter->NativeProcess == Process) && Adapter->NativeState.Active)
    {
        V3D42_EXECUTION Execution = {0};
        CT1_IO Io = {&Execution, V3dRead, V3dWrite, V3dWait, V3dBarrier};
        Execution.Adapter = Adapter;
        Execution.Deadline = KeQueryInterruptTime() + 5000000;
        if (Adapter->Quarantined || !Adapter->Hardware.Open ||
            V3d42ReleaseNative(&Io, &Adapter->NativeState) != Ct1Complete)
        {
            Adapter->Quarantined = TRUE;
            InterlockedExchange(&Adapter->Faulted, 1);
            Status = STATUS_DEVICE_HARDWARE_ERROR;
        }
        else Adapter->NativeProcess = NULL;
    }
    KeReleaseMutex(&Adapter->NativeMutex, FALSE);
    return Status;
}

static BOOLEAN NTAPI
V3dNotify(PVOID Context)
{
    V3D42_EXECUTION *X = Context;
    DXGKRNL_INTERFACE *Interface = &X->Adapter->Interface;
    if (X->Notify.InterruptType == DXGK_INTERRUPT_DMA_COMPLETED)
    {
        NT_ASSERT(X->Notify.DmaCompleted.NodeOrdinal < V3D42_NODE_COUNT);
        InterlockedExchange(&X->Adapter->Completed[X->Notify.DmaCompleted.NodeOrdinal],
                            X->Notify.DmaCompleted.SubmissionFenceId);
    }
    Interface->DxgkCbNotifyInterrupt(Interface->DeviceHandle, &X->Notify);
    Interface->DxgkCbQueueDpc(Interface->DeviceHandle);
    return TRUE;
}

static int
V3dBinNext(void *Context)
{
    V3D42_EXECUTION *Execution = Context;
    V3D42_ADAPTER *Adapter = Execution->Adapter;
    V3D42_DEVICE *Device = Execution->Packet->Device;
    V3D42_PENDING *Next;
    KIRQL Irql;
    int Submitted = 0;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL && Adapter->NativeState.Active);
    KeAcquireSpinLock(&Adapter->Engine, &Irql);
    if (IsListEmpty(&Adapter->Pending) || Adapter->Faulted) goto Done;
    Next = CONTAINING_RECORD(Adapter->Pending.Flink, V3D42_PENDING, Link);
    V3D42_DEVICE *NextDevice = Next->Packet.Device;
    if (Next->Packet.Shared.Magic != RPI5VC4_DMA_PACKET_MAGIC ||
        Next->Packet.Shared.Op != RPI5VC4_DMA_OP_V3D_JOB ||
        NextDevice->Process != Device->Process ||
        !(Next->Packet.Shared.V3dJob.Flags & RPI5VC4_DMA_V3D_BCL_INDEPENDENT) ||
        (Execution->Packet->Shared.V3dJob.Flags & RPI5VC4_DMA_V3D_FLUSH_CACHE)) goto Done;
    NT_ASSERT(NextDevice->Children > 0 && Device->Process->Devices > 0 && Adapter->Draining);
    NT_ASSERT(Adapter->NativeState.Pfn == (ULONG)(Device->Process->Native.Bus.QuadPart >> PAGE_SHIFT));
    if (Next->Bin.Submitted) Submitted = 1;
    else
    {
        CT1_IO Io = {Execution, V3dRead, V3dWrite, V3dWait, V3dBarrier};
        Submitted = V3d42BeginBin(&Io, &Next->Packet.Bin, &Next->Bin);
    }
    /* The current job finished binning, so any later OUTOMEM belongs to the next one. */
    if (Submitted) Execution->BinOwner = Device->Process->Overflow ? &Next->Bin.Overflow : NULL;
Done:
    KeReleaseSpinLock(&Adapter->Engine, Irql);
    return Submitted;
}

static VOID V3dDrain(V3D42_ADAPTER *A);

static NTSTATUS APIENTRY
V3dSubmit(HANDLE Handle, CONST DXGKARG_SUBMITCOMMAND *Args)
{
    V3D42_ADAPTER *A = Handle;
    V3D42_PACKET Packet;
    V3D42_PENDING *Work;
    KIRQL OldIrql;

    NT_ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (!A || !Args || !V3dPhysicalDevice(Args->hContext) || !Args->SubmissionFenceId || Args->NodeOrdinal ||
        Args->EngineOrdinal || (Args->Flags.Value & ~V3D42_PRESENT_FLAG) || Args->DmaBufferSegmentId != 1 ||
        Args->DmaBufferSubmissionStartOffset ||
        Args->DmaBufferSubmissionEndOffset > Args->DmaBufferSize ||
        !Args->pDmaBufferPrivateData || Args->DmaBufferPrivateDataSubmissionStartOffset ||
        Args->DmaBufferPrivateDataSubmissionEndOffset != sizeof(Packet) ||
        Args->DmaBufferPrivateDataSize < sizeof(Packet)) return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(&Packet, Args->pDmaBufferPrivateData, sizeof(Packet));
    if (Packet.Device != V3dPhysicalDevice(Args->hContext) || Packet.Fence != Args->SubmissionFenceId || Packet.Node ||
        Args->DmaBufferPhysicalAddress.QuadPart != Packet.CommandPage ||
        (Packet.Copy.Magic == V3D42_COPY_MAGIC) != (Args->Flags.Present != 0))
        return STATUS_INVALID_PARAMETER;
    if (Packet.Copy.Magic != V3D42_COPY_MAGIC || Args->DmaBufferSubmissionEndOffset != sizeof(UINT) ||
        Packet.Copy.DstSpace != V3d42CopyToAperture || Packet.Shared.Magic || Packet.Virtual)
        return STATUS_INVALID_PARAMETER;
    if (!ExAcquireRundownProtection(&A->Access)) return STATUS_DEVICE_NOT_READY;
    KeAcquireSpinLock(&A->Engine, &OldIrql);
    V3D42_DEVICE *Device = Packet.Device;
    NT_ASSERT(!IsListEmpty(&A->FreePackets));
    if (IsListEmpty(&A->FreePackets))
    {
        KeReleaseSpinLock(&A->Engine, OldIrql);
        ExReleaseRundownProtection(&A->Access);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    PLIST_ENTRY Slot = RemoveHeadList(&A->FreePackets);
    Work = CONTAINING_RECORD(Slot, V3D42_PENDING, Link);
    Work->Packet = Packet;
    InterlockedIncrement(&Device->Children);
    RtlZeroMemory(&Work->Bin, sizeof(Work->Bin));
    InsertTailList(&A->Pending, &Work->Link);
    ++A->QueueDepth;
    BOOLEAN Start = !A->Draining;
    A->Draining = TRUE;
    KeReleaseSpinLock(&A->Engine, OldIrql);
    if (Start) KeSetEvent(&A->DrainEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static NTSTATUS
V3dQueueVirtual(V3D42_ADAPTER *A, V3D42_DEVICE *Device, UINT Fence, UINT Node,
                const RPI5VC4_DMA_PACKET *Shared, const V3D42_COPY *Copy)
{
    V3D42_PENDING *Work;
    KIRQL OldIrql;
    NT_ASSERT(!Shared != !Copy);
    NT_ASSERT(Node < V3D42_NODE_COUNT);
    NT_ASSERT(!Shared || Shared->Op == (Node == RPI5VC4_NODE_TFU ? RPI5VC4_DMA_OP_TFU_JOB : RPI5VC4_DMA_OP_V3D_JOB));
    if (!ExAcquireRundownProtection(&A->Access)) return STATUS_DEVICE_NOT_READY;
    KeAcquireSpinLock(&A->Engine, &OldIrql);
    NT_ASSERT(!IsListEmpty(&A->FreePackets));
    if (IsListEmpty(&A->FreePackets))
    {
        KeReleaseSpinLock(&A->Engine, OldIrql);
        ExReleaseRundownProtection(&A->Access);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Work = CONTAINING_RECORD(RemoveHeadList(&A->FreePackets), V3D42_PENDING, Link);
    RtlZeroMemory(&Work->Packet, sizeof(Work->Packet));
    Work->Packet.Device = Device;
    Work->Packet.Fence = Fence;
    Work->Packet.Node = Node;
    if (Copy) Work->Packet.Copy = *Copy;
    else if (Shared->Op == RPI5VC4_DMA_OP_TFU_JOB)
    {
        Work->Packet.Shared = *Shared;
        Work->Packet.Virtual = TRUE;
    }
    else
    {
        Work->Packet.Shared = *Shared;
        Work->Packet.Virtual = TRUE;
        Work->Packet.Bin = (CL42_HEADER){
            Shared->V3dJob.BclStart, Shared->V3dJob.BclEnd, Shared->V3dJob.RclStart, Shared->V3dJob.RclEnd,
            Shared->V3dJob.Qma, Shared->V3dJob.Qms, Shared->V3dJob.Qts};
    }
    InterlockedIncrement(&Device->Children);
    RtlZeroMemory(&Work->Bin, sizeof(Work->Bin));
    InsertTailList(&A->Pending, &Work->Link);
    ++A->QueueDepth;
    BOOLEAN Start = !A->Draining;
    A->Draining = TRUE;
    KeReleaseSpinLock(&A->Engine, OldIrql);
    if (Start) KeSetEvent(&A->DrainEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dSubmitVirtual(HANDLE Handle, CONST DXGKARG_SUBMITCOMMANDVIRTUAL *Args)
{
    V3D42_ADAPTER *A = Handle;
    V3D42_CONTEXT *Context;
    V3D42_DEVICE *Device;
    RPI5VC4_DMA_PACKET Shared;
    if (!A || !Args || !Args->hContext || !Args->SubmissionFenceId || Args->NodeOrdinal >= V3D42_NODE_COUNT ||
        Args->EngineOrdinal || !Args->pDmaBufferPrivateData) return STATUS_INVALID_PARAMETER;
    Context = Args->hContext;
    Device = Context->Device;
    if (Context->Magic != V3D42_CONTEXT_MAGIC || !Context->Virtual || !Device || Device->Adapter != A ||
        Device->System || !Device->Process || !Device->Process->Native.Cpu ||
        Context->Node != Args->NodeOrdinal) return STATUS_INVALID_PARAMETER;
    if (Args->Flags.Present)
    {
        const V3D42_VIRTUAL_PRESENT *Copy = Args->pDmaBufferPrivateData;
        if (Args->Flags.Paging || Args->Flags.NullRendering || Args->DmaBufferUmdPrivateDataSize ||
            Args->DmaBufferPrivateDataSize < sizeof(*Copy) || Copy->Copy.Magic != V3D42_COPY_MAGIC ||
            Copy->Device != Device) return STATUS_INVALID_PARAMETER;
        return V3dQueueVirtual(A, Device, Args->SubmissionFenceId, Context->Node, NULL, &Copy->Copy);
    }
    if (Args->DmaBufferUmdPrivateDataSize != sizeof(Shared) ||
        Args->DmaBufferPrivateDataSize < sizeof(Shared)) return STATUS_INVALID_PARAMETER;
    if (Args->Flags.Value) return STATUS_NOT_SUPPORTED;
    RtlCopyMemory(&Shared, Args->pDmaBufferPrivateData, sizeof(Shared));
    if (Shared.Magic != RPI5VC4_DMA_PACKET_MAGIC || Shared.Length != sizeof(Shared) || Shared.Reserved)
        return STATUS_INVALID_PARAMETER;
    if (Context->Node == RPI5VC4_NODE_TFU)
    {
        /* V3D 4.2 has no output-config register: a non-zero IOC word is a 7.1 job. */
        if (Shared.Op != RPI5VC4_DMA_OP_TFU_JOB || !Shared.TfuJob.Regs[1] || !Shared.TfuJob.Regs[6] ||
            Shared.TfuJob.Regs[5] || !(Shared.TfuJob.Regs[7] & 0xffff) || !(Shared.TfuJob.Regs[7] >> 16))
            return STATUS_INVALID_PARAMETER;
        return V3dQueueVirtual(A, Device, Args->SubmissionFenceId, Context->Node, &Shared, NULL);
    }
    if (Shared.Op != RPI5VC4_DMA_OP_V3D_JOB || Shared.V3dJob.BclAllocIndexPlusOne ||
        Shared.V3dJob.RclAllocIndexPlusOne ||
        (Shared.V3dJob.Flags & ~(RPI5VC4_DMA_V3D_FLUSH_CACHE | RPI5VC4_DMA_V3D_BCL_INDEPENDENT)) ||
        /* Lists may branch into another BO, so an end below its start is valid; only empty lists are not. */
        Shared.V3dJob.BclEnd == Shared.V3dJob.BclStart || Shared.V3dJob.RclEnd == Shared.V3dJob.RclStart ||
        !Shared.V3dJob.Qms) return STATUS_INVALID_PARAMETER;
    return V3dQueueVirtual(A, Device, Args->SubmissionFenceId, Context->Node, &Shared, NULL);
}

static BOOLEAN
V3dBlitRect(CONST DXGKARG_PRESENT *Args, const V3D42_ALLOCATION *Source, const V3D42_ALLOCATION *Output,
            V3D42_COPY *Copy)
{
    RECT Rect = Args->DstRect;
    if (Args->SubRectCnt != 1 || !Args->pDstSubRects || !Source->Pitch || !Source->Width || !Source->Height ||
        !Output->Pitch || !Output->Width || !Output->Height || (Output->Pitch & 63) || (Source->Pitch & 63) ||
        RtlCompareMemory(&Args->SrcRect, &Rect, sizeof(Rect)) != sizeof(Rect) ||
        RtlCompareMemory(Args->pDstSubRects, &Rect, sizeof(Rect)) != sizeof(Rect) ||
        Rect.left < 0 || Rect.top < 0 || Rect.top >= Rect.bottom || Rect.left >= Rect.right ||
        (ULONG)Rect.right > min(Source->Width, Output->Width) ||
        (ULONG)Rect.bottom > min(Source->Height, Output->Height))
        return FALSE;
    Copy->SrcPitch = Source->Pitch;
    Copy->Width = (ULONG)(Rect.right - Rect.left);
    Copy->Height = (ULONG)(Rect.bottom - Rect.top);
    Copy->Src = (ULONGLONG)Rect.top * Source->Pitch + (ULONG)Rect.left * 4;
    Copy->DstPitch = Output->Pitch;
    Copy->Dst = (ULONGLONG)Rect.top * Output->Pitch + (ULONG)Rect.left * 4;
    return TRUE;
}

/* Records offsets into the source and the aperture destination; V3dPatch adds their final placements. */
static NTSTATUS
V3dPresentPhysical(V3D42_CONTEXT *Context, DXGKARG_PRESENT *Args)
{
    V3D42_ADAPTER *A = Context->Device->Adapter;
    const V3D42_OPEN *Source, *Target;
    V3D42_PACKET *Packet;
    V3D42_COPY Copy = {V3D42_COPY_MAGIC};
    /* TODO: flips, color fills, and scaled, shifted or multi-rectangle blits */
    if (!Args->Flags.Blt || Args->Flags.Flip || Args->Flags.ColorFill || !Args->pAllocationList)
        return STATUS_NOT_SUPPORTED;
    if (!Args->pDmaBuffer || Args->DmaSize < sizeof(UINT) || !Args->pDmaBufferPrivateData ||
        Args->DmaBufferPrivateDataSize < sizeof(*Packet)) return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    Source = Args->pAllocationList[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation;
    Target = Args->pAllocationList[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation;
    if (!Source || !Target || Source->Device != Context->Device || Target->Device != Context->Device ||
        !Source->Allocation || !Target->Allocation || Source->Allocation->Adapter != A ||
        Target->Allocation->Adapter != A || Target->Allocation->Segment != V3d42ApertureSegment ||
        (Source->Allocation->Segment != V3d42ScanoutSegment && Source->Allocation->Segment != V3d42GpuSegment) ||
        !V3dBlitRect(Args, Source->Allocation, Target->Allocation, &Copy))
        return STATUS_NOT_SUPPORTED;
    if (!A->CopyList.Cpu || !A->ApertureTable || !V3dHasDisplay(A)) return STATUS_DEVICE_NOT_READY;
    Copy.DstSpace = V3d42CopyToAperture;
    Packet = Args->pDmaBufferPrivateData;
    RtlZeroMemory(Packet, sizeof(*Packet));
    Packet->Copy = Copy;
    *(UINT *)Args->pDmaBuffer = V3D42_COPY_MAGIC;
    Args->pDmaBuffer = (PUCHAR)Args->pDmaBuffer + sizeof(UINT);
    Args->pDmaBufferPrivateData = (PUCHAR)Args->pDmaBufferPrivateData + sizeof(*Packet);
    Args->MultipassOffset = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dPresent(HANDLE Handle, DXGKARG_PRESENT *Args)
{
    V3D42_CONTEXT *Context = Handle;
    const DXGK_PRESENTALLOCATIONINFO *Source;
    const V3D42_OPEN *Open;
    const V3D42_ALLOCATION *Allocation;
    V3D42_ADAPTER *A;
    V3D42_VIRTUAL_PRESENT *Packet;
    V3D42_COPY Copy = {V3D42_COPY_MAGIC};
    if (!Context || !Args) return STATUS_INVALID_PARAMETER;
    if (Context->Magic != V3D42_CONTEXT_MAGIC) return STATUS_NOT_SUPPORTED;
    if (!Context->Virtual) return V3dPresentPhysical(Context, Args);
    /* TODO: color fills, and scaled, shifted or multi-rectangle blits */
    if (Args->Flags.Flip == Args->Flags.Blt || Args->Flags.ColorFill || !Args->pAllocationInfo)
        return STATUS_NOT_SUPPORTED;
    if (!Args->pDmaBuffer || Args->DmaSize < sizeof(UINT) || !Args->pDmaBufferPrivateData ||
        Args->DmaBufferPrivateDataSize < sizeof(*Packet)) return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    A = Context->Device->Adapter;
    Source = &Args->pAllocationInfo[DXGK_PRESENT_SOURCE_INDEX];
    Open = Source->hDeviceSpecificAllocation;
    if (!Open || Open->Device != Context->Device || !(Allocation = Open->Allocation) ||
        Allocation->Adapter != A || Allocation->Segment != V3d42GpuSegment ||
        Source->SegmentId != V3d42GpuSegment || !Allocation->Pitch || !Allocation->Width ||
        !Allocation->Height || Source->PhysicalAddress.QuadPart < 0 ||
        (ULONGLONG)Source->PhysicalAddress.QuadPart > A->Segment.Bytes ||
        (ULONGLONG)Allocation->Pitch * Allocation->Height > A->Segment.Bytes - Source->PhysicalAddress.QuadPart)
        return STATUS_NOT_SUPPORTED;
    Copy.Src = A->Segment.Bus.QuadPart + Source->PhysicalAddress.QuadPart;
    Copy.SrcPitch = Allocation->Pitch;
    if (Args->Flags.Blt)
    {
        const DXGK_PRESENTALLOCATIONINFO *Destination = &Args->pAllocationInfo[DXGK_PRESENT_DESTINATION_INDEX];
        const V3D42_OPEN *Target = Destination->hDeviceSpecificAllocation;
        ULONGLONG Base = Copy.Src;
        if (!Target || Target->Device != Context->Device || !Target->Allocation ||
            Target->Allocation->Adapter != A || Target->Allocation->Segment != V3d42ApertureSegment ||
            Destination->SegmentId != V3d42ApertureSegment ||
            !Destination->AllocationVirtualAddress || (Destination->AllocationVirtualAddress & (PAGE_SIZE - 1)) ||
            !V3dBlitRect(Args, Allocation, Target->Allocation, &Copy))
            return STATUS_NOT_SUPPORTED;
        Copy.Src += Base;
        Copy.Dst += Destination->AllocationVirtualAddress;
        Copy.DstSpace = V3d42CopyToProcess;
    }
    else
    {
        if (!V3dHasDisplay(A)) return STATUS_DEVICE_NOT_READY;
        Copy.Width = min(Allocation->Width, A->Display.Scanout.Mode.Width);
        Copy.Height = min(Allocation->Height, A->Display.Scanout.Mode.Height);
    }
    if (!A->CopyList.Cpu) return STATUS_DEVICE_NOT_READY;
    Packet = Args->pDmaBufferPrivateData;
    RtlZeroMemory(Packet, sizeof(*Packet));
    Packet->Device = Context->Device;
    Packet->Copy = Copy;
    *(UINT *)Args->pDmaBuffer = V3D42_COPY_MAGIC;
    Args->pDmaBuffer = (PUCHAR)Args->pDmaBuffer + sizeof(UINT);
    Args->pDmaBufferPrivateData = (PUCHAR)Args->pDmaBufferPrivateData + sizeof(*Packet);
    Args->MultipassOffset = 0;
    return STATUS_SUCCESS;
}

static VOID
V3dCopyMap(uint32_t *Table, ULONG Va, ULONGLONG Bus, ULONG Pages, uint32_t Access)
{
    for (ULONG Page = 0; Page < Pages; ++Page)
        Table[(Va >> PAGE_SHIFT) + Page] = Access ? (Access << 28) | (uint32_t)((Bus >> PAGE_SHIFT) + Page) : 0;
}

static ULONGLONG
V3dCopySpan(ULONG Pitch, ULONG Width, ULONG Height)
{
    return Height ? (ULONGLONG)Pitch * (Height - 1) + (ULONGLONG)Width * 4 : 0;
}

static PUCHAR
V3dCopyRaster(PUCHAR Cl, UCHAR Opcode, ULONG Stride, ULONG Address)
{
    *Cl++ = Opcode;
    *Cl++ = 0;
    *Cl++ = 0xb0;
    *Cl++ = 1;
    *Cl++ = (UCHAR)((Stride & 15) << 4);
    *Cl++ = (UCHAR)(Stride >> 4);
    *Cl++ = (UCHAR)(Stride >> 12);
    *Cl++ = 0;
    *Cl++ = 0;
    for (UINT I = 0; I < 4; ++I) *Cl++ = (UCHAR)(Address >> (8 * I));
    return Cl;
}

/* Copies a raster source into the fixed firmware raster, or into a blit destination mapped in the submitting process or the aperture. */
static CT1_RESULT
V3dRunCopy(V3D42_ADAPTER *A, const CT1_IO *Io, const V3D42_PACKET *Packet)
{
    static const UCHAR Prologue[] =
    {
        121, 0x81, 4, 0, 0, 0, 0, 0, 0,
        121, 2, 0, 0, 0, 0, 0, 0, 0,
    };
    static const UCHAR Dummy[] =
    {
        124, 0, 0, 0, 26, 29, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 25, 1, 27,
    };
    const DXGK_DISPLAY_INFORMATION *Mode = &A->Display.Scanout.Mode;
    ULONG Space = Packet->Copy.DstSpace;
    BOOLEAN Blit = Space != V3d42CopyToScanout;
    ULONGLONG Dst = Blit ? Packet->Copy.Dst : (ULONGLONG)Mode->PhysicAddress.QuadPart, Src = Packet->Copy.Src;
    ULONG DstPitch = Blit ? Packet->Copy.DstPitch : Mode->Pitch;
    ULONG Width = Packet->Copy.Width, Height = Packet->Copy.Height;
    ULONG TilesX = (Width + 63) / 64, TilesY = (Height + 63) / 64;
    ULONG SrcPages = (ULONG)((((Src & (PAGE_SIZE - 1)) + V3dCopySpan(Packet->Copy.SrcPitch, Width, Height)) + PAGE_SIZE - 1) >> PAGE_SHIFT);
    ULONG DstPages = (ULONG)((((Dst & (PAGE_SIZE - 1)) + V3dCopySpan(DstPitch, Width, Height)) + PAGE_SIZE - 1) >> PAGE_SHIFT);
    uint32_t *Table = A->Private.Cpu;
    PUCHAR List = A->CopyList.Cpu, Cl = List;
    CT1_RESULT Result;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL && Table && List);
    NT_ASSERT(Space <= V3d42CopyToAperture);
    if (!Width || !Height || (!Blit && (Width > Mode->Width || Height > Mode->Height)) ||
        TilesX > 255 || TilesY > 255 ||
        SrcPages > V3D42_COPY_MAX_PAGES || DstPages > V3D42_COPY_MAX_PAGES ||
        sizeof(Prologue) + 2 * sizeof(Dummy) + 30 + (ULONGLONG)TilesX * TilesY * 32 > A->CopyList.Bytes)
        return Ct1Rejected;
    if (Blit)
    {
        ULONGLONG First = Dst >> PAGE_SHIFT;
        ULONG Entries = Space == V3d42CopyToAperture ? V3D42_APERTURE_PAGES : V3D42_PT_ENTRIES;
        if (!DstPitch || DstPitch < Width * 4 || First >= Entries || DstPages > Entries - First)
            return Ct1Rejected;
        if (Space == V3d42CopyToProcess)
        {
            const V3D42_PROCESS *Process = ((const V3D42_DEVICE *)Packet->Device)->Process;
            NT_ASSERT(A->Draining && Process && Process->Table);
            for (ULONG Page = 0; Page < DstPages; ++Page)
                if ((Process->Table[First + Page] & (V3D_PTE_VALID | V3D_PTE_WRITEABLE)) != (V3D_PTE_VALID | V3D_PTE_WRITEABLE))
                    return Ct1Rejected;
        }
        else
        {
            BOOLEAN Mapped = TRUE;
            KIRQL Irql;
            NT_ASSERT(A->ApertureTable);
            KeAcquireSpinLock(&A->Engine, &Irql);
            for (ULONG Page = 0; Page < DstPages && Mapped; ++Page)
            {
                uint32_t Pte = A->ApertureTable[First + Page];
                Mapped = (Pte & (V3D_PTE_VALID | V3D_PTE_WRITEABLE)) == (V3D_PTE_VALID | V3D_PTE_WRITEABLE);
                Table[(V3D42_COPY_DST_VA >> PAGE_SHIFT) + Page] = Pte;
            }
            KeReleaseSpinLock(&A->Engine, Irql);
            if (!Mapped)
            {
                V3dCopyMap(Table, V3D42_COPY_DST_VA, 0, DstPages, 0);
                return Ct1Rejected;
            }
        }
    }
    *Cl++ = 121;
    *Cl++ = 0;
    *Cl++ = (UCHAR)Width;
    *Cl++ = (UCHAR)(Width >> 8);
    *Cl++ = (UCHAR)Height;
    *Cl++ = (UCHAR)(Height >> 8);
    *Cl++ = 0x40;
    *Cl++ = 0;
    *Cl++ = 0;
    RtlCopyMemory(Cl, Prologue, sizeof(Prologue));
    Cl += sizeof(Prologue);
    *Cl++ = 122;
    *Cl++ = 0;
    *Cl++ = 0;
    *Cl++ = (UCHAR)TilesX;
    *Cl++ = (UCHAR)TilesY;
    *Cl++ = (UCHAR)TilesX;
    *Cl++ = (UCHAR)(((TilesX >> 8) & 15) | ((TilesY & 15) << 4));
    *Cl++ = (UCHAR)(TilesY >> 4);
    *Cl++ = 0;
    RtlCopyMemory(Cl, Dummy, sizeof(Dummy));
    Cl += sizeof(Dummy);
    RtlCopyMemory(Cl, Dummy, sizeof(Dummy));
    Cl += sizeof(Dummy);
    *Cl++ = 19;
    for (ULONG Row = 0; Row < TilesY; ++Row)
        for (ULONG Column = 0; Column < TilesX; ++Column)
        {
            *Cl++ = 124;
            *Cl++ = (UCHAR)Column;
            *Cl++ = (UCHAR)(((Column >> 8) & 15) | ((Row & 15) << 4));
            *Cl++ = (UCHAR)(Row >> 4);
            Cl = V3dCopyRaster(Cl, 30, Packet->Copy.SrcPitch, V3D42_COPY_SRC_VA + (ULONG)(Src & (PAGE_SIZE - 1)));
            *Cl++ = 26;
            Cl = V3dCopyRaster(Cl, 29, DstPitch, V3D42_COPY_DST_VA + (ULONG)(Dst & (PAGE_SIZE - 1)));
            *Cl++ = 27;
        }
    *Cl++ = 13;
    NT_ASSERT((ULONG)(Cl - List) <= A->CopyList.Bytes);
    V3dCopyMap(Table, V3D42_COPY_SRC_VA, Src & ~(ULONGLONG)(PAGE_SIZE - 1), SrcPages, 1);
    if (Space == V3d42CopyToProcess)
        RtlCopyMemory(Table + (V3D42_COPY_DST_VA >> PAGE_SHIFT),
                      ((const V3D42_DEVICE *)Packet->Device)->Process->Table + (Dst >> PAGE_SHIFT),
                      DstPages * sizeof(*Table));
    else if (Space == V3d42CopyToScanout)
        V3dCopyMap(Table, V3D42_COPY_DST_VA, Dst & ~(ULONGLONG)(PAGE_SIZE - 1), DstPages, 3);
    Io->Barrier();
    Result = V3d42RunQueues(Io, (uint32_t)(A->Private.Bus.QuadPart >> PAGE_SHIFT), NULL,
                            V3D42_COPY_LIST_VA, V3D42_COPY_LIST_VA + (ULONG)(Cl - List));
    if (Result != Ct1Uncertain)
    {
        V3dCopyMap(Table, V3D42_COPY_SRC_VA, 0, SrcPages, 0);
        V3dCopyMap(Table, V3D42_COPY_DST_VA, 0, DstPages, 0);
        Io->Barrier();
    }
    return Result;
}

static VOID
V3dExecute(V3D42_ADAPTER *A, V3D42_PACKET Packet, CT1_BIN *Binned)
{
    V3D42_EXECUTION X = {0};
    CT1_IO Io = {&X, V3dRead, V3dWrite, V3dWait, V3dBarrier, V3dBinNext};
    CT1_RESULT Result = Ct1Rejected;
    V3D42_DEVICE *Device = Packet.Device;
    BOOLEAN WasBinned = Binned->Submitted != 0;
    BOOLEAN Notified = FALSE;
    NTSTATUS Status;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    X.Adapter = A;
    X.Packet = &Packet;
    KeWaitForSingleObject(&A->NativeMutex, Executive, KernelMode, FALSE, NULL);
    X.Deadline = KeQueryInterruptTime() + 5000000;
    if (A->Online && !A->Faulted)
    {
        NT_ASSERT(!A->Quarantined && A->Hardware.Open && A->Private.Cpu && A->Segment.Cpu);
        if (Packet.Shared.Magic != RPI5VC4_DMA_PACKET_MAGIC && A->NativeState.Active)
        {
            CT1_RESULT Detached = V3d42ReleaseNative(&Io, &A->NativeState);
            if (Detached != Ct1Complete)
            {
                Result = Detached;
                goto NativeDone;
            }
            A->NativeProcess = NULL;
        }
        if (Packet.Copy.Magic == V3D42_COPY_MAGIC)
            Result = V3dHasDisplay(A) && A->CopyList.Cpu ? V3dRunCopy(A, &Io, &Packet) : Ct1Rejected;
        else if (Packet.Virtual && Packet.Shared.Op == RPI5VC4_DMA_OP_TFU_JOB)
        {
            V3D42_PROCESS *Process = Device->Process;
            NT_ASSERT(Packet.Node == RPI5VC4_NODE_TFU && Packet.Virtual && !WasBinned);
            NT_ASSERT(Process && Process->Native.Cpu && Process->Devices > 0);
            Result = V3d42RunTfu(&Io, (uint32_t)(Process->Native.Bus.QuadPart >> PAGE_SHIFT),
                                 Packet.Shared.TfuJob.Regs, &A->NativeState, A->NativeDirty);
            if (!A->NativeState.Active) A->NativeProcess = NULL;
            else if (A->NativeState.Pfn == (ULONG)(Process->Native.Bus.QuadPart >> PAGE_SHIFT))
                A->NativeProcess = Process;
            if (Result == Ct1Complete) A->NativeDirty = FALSE;
        }
        else if (Packet.Virtual && Packet.Shared.Op == RPI5VC4_DMA_OP_V3D_JOB)
        {
            V3D42_PROCESS *Process = Device->Process;
            NT_ASSERT(Process && Process->Native.Cpu && Process->Devices > 0);
            X.BinOwner = Process->Overflow ? &Binned->Overflow : NULL;
            Result = V3d42RunNativePipeline(&Io, &Packet.Bin, Process->Native.Cpu,
                        Process->Native.Bus.QuadPart, &A->NativeState, A->NativeDirty, Binned,
                        (Packet.Shared.V3dJob.Flags & RPI5VC4_DMA_V3D_FLUSH_CACHE) != 0);
            X.BinOwner = NULL;
            if (!A->NativeState.Active) A->NativeProcess = NULL;
            else if (A->NativeState.Pfn == (ULONG)(Process->Native.Bus.QuadPart >> PAGE_SHIFT))
                A->NativeProcess = Process;
            if (Result == Ct1Complete) A->NativeDirty = FALSE;
        }
    }
NativeDone:
    if (WasBinned && Result != Ct1Complete) Result = Ct1Uncertain;
    if (Result == Ct1Uncertain) A->Quarantined = TRUE;
    else V3d42ReleaseOverflow(&A->Overflow, &Binned->Overflow);
    NT_ASSERT(Device->Adapter == A && Device->Children > 0);
    if (Result == Ct1Uncertain)
    {
        NT_ASSERT(A->NativeHolds < RTL_NUMBER_OF(A->NativeHold));
        A->NativeHold[A->NativeHolds++] = Device;
    }
    else InterlockedDecrement(&Device->Children);
    KeReleaseMutex(&A->NativeMutex, FALSE);
    if (Result == Ct1Complete)
    {
        X.Notify.InterruptType = DXGK_INTERRUPT_DMA_COMPLETED;
        X.Notify.DmaCompleted.SubmissionFenceId = Packet.Fence;
        X.Notify.DmaCompleted.NodeOrdinal = Packet.Node;
    }
    else
    {
        if (Result != Ct1Uncertain || !InterlockedExchange(&A->Faulted, 1))
            DbgPrint("rpi4v3d: node %u fence %u failed (result %d); private DMA quarantine=%u\n",
                     Packet.Node, Packet.Fence, Result, Result == Ct1Uncertain);
        if (Result == Ct1Uncertain)
            DbgPrint("rpi4v3d: core int %08lx mmu %08lx bfc %lu rfc %lu pcs %08lx ct0 %08lx/%08lx ct1 %08lx/%08lx bpos %08lx\n",
                     V3dRead(&X, 1, Ct1IrqStatus), V3dRead(&X, 0, Ct1Mmu), V3dRead(&X, 1, Ct1Bfc),
                     V3dRead(&X, 1, Ct1Rfc), V3dRead(&X, 1, Ct1Pcs), V3dRead(&X, 1, Ct1Cs0Current),
                     V3dRead(&X, 1, Ct1Cs0End), V3dRead(&X, 1, Ct1Cs1Current), V3dRead(&X, 1, Ct1Cs1End),
                     V3dRead(&X, 1, Ct1Bpos));
        X.Notify.InterruptType = DXGK_INTERRUPT_DMA_PAGE_FAULTED;
        X.Notify.DmaPageFaulted.FaultedFenceId = Packet.Fence;
        X.Notify.DmaPageFaulted.NodeOrdinal = Packet.Node;
        X.Notify.DmaPageFaulted.FaultErrorCode.IsDeviceSpecificCode = 1;
        X.Notify.DmaPageFaulted.FaultErrorCode.DeviceSpecificCode = (UINT)Result;
        if (Result == Ct1Uncertain)
        {
            X.Notify.DmaPageFaulted.PageFaultFlags = DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED;
            ULONG Mmu = V3dRead(&X, 0, Ct1Mmu);
            if (Mmu != MAXULONG && (Mmu & Ct1Faults))
            {
                RtlZeroMemory(&X.Notify, sizeof(X.Notify));
                X.Notify.InterruptType = DXGK_INTERRUPT_DMA_PAGE_FAULTED;
                X.Notify.DmaPageFaulted.FaultedFenceId = Packet.Fence;
                X.Notify.DmaPageFaulted.NodeOrdinal = Packet.Node;
                X.Notify.DmaPageFaulted.PageFaultFlags = DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED |
                    ((Mmu & (1u << 12)) ? DXGK_PAGE_FAULT_WRITE : 0);
                X.Notify.DmaPageFaulted.FaultedVirtualAddress = V3dRead(&X, 0, 0x1234);
            }
        }
    }
    Status = A->Interface.DxgkCbSynchronizeExecution(A->Interface.DeviceHandle, V3dNotify,
                                                      &X, 0, &Notified);
    if (!NT_SUCCESS(Status) || !Notified) InterlockedExchange(&A->Faulted, 1);
}

static VOID
V3dDrain(V3D42_ADAPTER *A)
{
    KIRQL Irql;
    NT_ASSERT(KeGetCurrentThread() == A->DrainThread);
    for (;;)
    {
        KeAcquireSpinLock(&A->Engine, &Irql);
        NT_ASSERT(A->Draining && A->QueueDepth && !IsListEmpty(&A->Pending));
        PLIST_ENTRY Link = RemoveHeadList(&A->Pending);
        V3D42_PENDING *P = CONTAINING_RECORD(Link, V3D42_PENDING, Link);
        KeReleaseSpinLock(&A->Engine, Irql);
        V3dExecute(A, P->Packet, &P->Bin);
        KeAcquireSpinLock(&A->Engine, &Irql);
        InsertTailList(&A->FreePackets, &P->Link);
        BOOLEAN Last = !--A->QueueDepth;
        NT_ASSERT(Last == IsListEmpty(&A->Pending));
        if (Last) A->Draining = FALSE;
        KeReleaseSpinLock(&A->Engine, Irql);
        ExReleaseRundownProtection(&A->Access);
        if (Last) return;
    }
}

static VOID NTAPI
V3dDrainThread(PVOID Context)
{
    V3D42_ADAPTER *A = Context;
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);
    for (;;)
    {
        KeWaitForSingleObject(&A->DrainEvent, Executive, KernelMode, FALSE, NULL);
        if (A->DrainExit) break;
        V3dDrain(A);
    }
    NT_ASSERT(!A->Draining);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS APIENTRY
V3dQueryFence(HANDLE Handle, DXGKARG_QUERYCURRENTFENCE *Args)
{
    V3D42_ADAPTER *A = Handle;
    if (!A || !Args || Args->NodeOrdinal >= V3D42_NODE_COUNT || Args->EngineOrdinal) return STATUS_INVALID_PARAMETER;
    Args->CurrentFence = (UINT)InterlockedCompareExchange(&A->Completed[Args->NodeOrdinal], 0, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dNodeMetadata(HANDLE Handle, UINT NodeOrdinalAndAdapterIndex, DXGKARG_GETNODEMETADATA *Args)
{
    static const WCHAR Render[] = L"V3D 4.2 3D", Copy[] = L"V3D 4.2 TFU copy";
    UINT Node = NodeOrdinalAndAdapterIndex & 0xffff;
    if (!Handle || !Args || (NodeOrdinalAndAdapterIndex >> 16) || Node >= V3D42_NODE_COUNT)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Args, sizeof(*Args));
    Args->EngineType = Node == RPI5VC4_NODE_TFU ? DXGK_ENGINE_TYPE_COPY : DXGK_ENGINE_TYPE_3D;
    C_ASSERT(sizeof(Copy) <= sizeof(Args->FriendlyName));
    RtlCopyMemory(Args->FriendlyName, Node == RPI5VC4_NODE_TFU ? Copy : Render,
                  Node == RPI5VC4_NODE_TFU ? sizeof(Copy) : sizeof(Render));
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dEscape(PVOID Context, CONST DXGKARG_ESCAPE *Args)
{
    V3D42_ADAPTER *A = Context;
    RPI5VC4_ESCAPE_INFO Reply = {0};
    ULONG Prefix[2], Id;
    if (!A || !Args || !Args->pPrivateDriverData) return STATUS_INVALID_PARAMETER;
    if (Args->PrivateDriverDataSize < sizeof(Prefix)) return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Prefix, Args->pPrivateDriverData, sizeof(Prefix));
    if (Prefix[0] != RPI5VC4_ESCAPE_MAGIC || Prefix[1] != RPI5VC4_ESCAPE_OP_QUERY_INFO)
        return STATUS_NOT_SUPPORTED;
    if (Args->PrivateDriverDataSize < FIELD_OFFSET(RPI5VC4_ESCAPE_INFO, AbiVersion))
        return STATUS_BUFFER_TOO_SMALL;
    if (!V3dEnter(A)) return STATUS_DEVICE_NOT_READY;
    Id = A->Hardware.HubIdent[1];
    Reply.Magic = Prefix[0];
    Reply.Op = Prefix[1];
    Reply.V3dVersion = (Id & 15) * 10 + ((Id >> 4) & 15);
    RtlCopyMemory(Reply.V3dHubIdent, A->Hardware.HubIdent, sizeof(Reply.V3dHubIdent));
    RtlCopyMemory(Reply.V3dCoreIdent, A->Hardware.CoreIdent, sizeof(Reply.V3dCoreIdent));
    Reply.AbiVersion = RPI5VC4_ESCAPE_INFO_ABI_VERSION;
    Reply.NodeCount = V3D42_NODE_COUNT;
    Reply.AllocationAlignment = PAGE_SIZE;
    if (Id == 0x000e1124 && A->Segment.Bytes)
    {
        Reply.V3dReady = 1;
        Reply.SlabSize = A->Segment.Bytes;
        Reply.Caps = RPI5VC4_CAP_CL_SUBMIT | RPI5VC4_CAP_TFU_SUBMIT | RPI5VC4_CAP_GPUVA_MAP |
                     RPI5VC4_CAP_MONITORED_FENCE | RPI5VC4_CAP_SUBMIT_SIGNAL | RPI5VC4_CAP_CPU_WAIT_SIGNAL |
                     RPI5VC4_CAP_BIN_RENDER_OVERLAP | V3D42_CAP_VIRTUAL_SUBMIT;
    }
    ExReleaseRundownProtection(&A->Access);
    RtlCopyMemory(Args->pPrivateDriverData, &Reply,
                  Args->PrivateDriverDataSize >= sizeof(Reply) ? sizeof(Reply) :
                  FIELD_OFFSET(RPI5VC4_ESCAPE_INFO, AbiVersion));
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dQuery(PVOID Context, CONST DXGKARG_QUERYADAPTERINFO *Query)
{
    DXGK_DRIVERCAPS Caps = {
        .HighestAcceptableAddress.QuadPart = MAXULONG,
        .WDDMVersion = DXGKDDI_WDDMv2,
        .SchedulingCaps.MultiEngineAware = TRUE,
        .MemoryManagementCaps.VirtualAddressingSupported = TRUE,
        .MemoryManagementCaps.GpuMmuSupported = TRUE,
        .GpuEngineTopology.NbAsymetricProcessingNodes = V3D42_NODE_COUNT,
    };
    if (!Context || !Query) return STATUS_INVALID_PARAMETER;
    if (Query->Type == DXGKQAITYPE_PAGETABLELEVELDESC)
        return V3dQueryPageTableLevel(Query);
    if (Query->Type == DXGKQAITYPE_GPUMMUCAPS)
        return V3dQueryMmuCaps(Query);
    if (Query->Type == DXGKQAITYPE_DISPLAY_DRIVERCAPS_EXTENSION)
    {
        if (!Query->pOutputData || Query->OutputDataSize < sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION))
            return STATUS_BUFFER_TOO_SMALL;
        RtlZeroMemory(Query->pOutputData, sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION));
        return STATUS_SUCCESS;
    }
    if (V3dHasDisplay(Context))
    {
        Caps.ApertureSegmentCommitLimit = V3D42_APERTURE_BYTES;
        Caps.SupportNonVGA = TRUE;
        Caps.PresentationCaps.NoScreenToScreenBlt = TRUE;
    }
    if (Query->Type == DXGKQAITYPE_UMDRIVERPRIVATE)
    {
        V3D42_CLIENT_ID Id;
        if (!Query->pInputData || !Query->pOutputData ||
            Query->InputDataSize != sizeof(Id) || Query->OutputDataSize != sizeof(Id))
            return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(&Id, Query->pInputData, sizeof(Id));
        if (Id.Signature != V3D42_CLIENT_QUERY || Id.Version != V3D42_CLIENT_ABI)
            return STATUS_NOT_SUPPORTED;
        Id.Signature = V3D42_CLIENT_REPLY;
        RtlCopyMemory(Query->pOutputData, &Id, sizeof(Id));
        return STATUS_SUCCESS;
    }
    if (Query->Type == DXGKQAITYPE_QUERYSEGMENT4)
    {
        V3D42_ADAPTER *A = Context;
        NTSTATUS Status;
        if (!V3dEnter(A)) return STATUS_DEVICE_NOT_READY;
        Status = V3dQuerySegments(A, Query);
        ExReleaseRundownProtection(&A->Access);
        return Status;
    }
    if (Query->Type != DXGKQAITYPE_DRIVERCAPS) return STATUS_NOT_SUPPORTED;
    if (!Query->pOutputData || Query->OutputDataSize <
        RTL_SIZEOF_THROUGH_FIELD(DXGK_DRIVERCAPS, SupportSurpriseRemoval))
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Query->pOutputData, Query->OutputDataSize);
    RtlCopyMemory(Query->pOutputData, &Caps, min(sizeof(Caps), Query->OutputDataSize));
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
V3dHandoff(PVOID Context, UINT Target, PDXGK_DISPLAY_INFORMATION Info)
{
    V3D42_ADAPTER *A = Context;
    NTSTATUS Status;
    if (!A || !Info) return STATUS_INVALID_PARAMETER;
    V3dVsyncStop(A);
    Pi4Lock(&A->Display);
    Pi4PublishSystem(&A->Display, NULL);
    Status = Pi4Release(&A->Display.Scanout, Target, Info);
    if (NT_SUCCESS(Status))
    {
        A->Display.Committed = FALSE;
        A->Display.QueryVidPn = NULL;
    }
    else if (A->Display.Scanout.Pixels) Pi4PublishSystem(&A->Display, A->Display.Scanout.Pixels);
    KeReleaseMutex(&A->Display.Mutex, FALSE);
    if (!NT_SUCCESS(Status)) return Status;
    return V3dStop(A);
}
static NTSTATUS APIENTRY V3dIo(PVOID Context, ULONG Source, PVIDEO_REQUEST_PACKET Request)
{ return STATUS_NOT_SUPPORTED; }
static VOID APIENTRY V3dDpc(PVOID Context)
{
    V3D42_ADAPTER *A = Context;
    if (A->Interface.DxgkCbNotifyDpc)
        A->Interface.DxgkCbNotifyDpc(A->Interface.DeviceHandle);
}
static VOID APIENTRY V3dReset(PVOID Context) {}
static BOOLEAN NTAPI
V3dDisarmForReset(PVOID Context)
{
    V3D42_ADAPTER *Adapter = Context;
    Adapter->ArmedSource = 0;
    Adapter->PhaseMaskFailed = FALSE;
    return TRUE;
}

static NTSTATUS APIENTRY
V3dResetFromTimeout(PVOID Context)
{
    V3D42_ADAPTER *Adapter = Context;
    BOOLEAN Disarmed = FALSE;
    NTSTATUS Status = STATUS_INVALID_DEVICE_STATE;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Adapter) return STATUS_INVALID_PARAMETER;
    KeWaitForSingleObject(&Adapter->Lifecycle, Executive, KernelMode, FALSE, NULL);
    if (Adapter->Started && Adapter->Hardware.Open && Adapter->Online)
    {
        InterlockedExchange(&Adapter->Faulted, 1);
        V3dQuiesce(Adapter);
        NT_ASSERT(!Adapter->QueueDepth && !Adapter->Draining);
        Adapter->Quarantined = TRUE;
        Status = Adapter->Interface.DxgkCbSynchronizeExecution(Adapter->Interface.DeviceHandle,
                                                               V3dDisarmForReset, Adapter, 0, &Disarmed);
        if (NT_SUCCESS(Status) && !Disarmed) Status = STATUS_DEVICE_HARDWARE_ERROR;
        KeWaitForSingleObject(&Adapter->NativeMutex, Executive, KernelMode, FALSE, NULL);
        if (NT_SUCCESS(Status)) Status = V3d42ResetHardware(&Adapter->Hardware);
        if (NT_SUCCESS(Status))
        {
            RtlZeroMemory(&Adapter->NativeState, sizeof(Adapter->NativeState));
            Adapter->NativeProcess = NULL;
            KeMemoryBarrier();
            Adapter->Quarantined = FALSE;
            while (Adapter->NativeHolds)
            {
                V3D42_DEVICE *Device = Adapter->NativeHold[--Adapter->NativeHolds];
                NT_ASSERT(Device->Children > 0);
                Adapter->NativeHold[Adapter->NativeHolds] = NULL;
                InterlockedDecrement(&Device->Children);
            }
        }
        KeReleaseMutex(&Adapter->NativeMutex, FALSE);
    }
    KeReleaseMutex(&Adapter->Lifecycle, FALSE);
    return Status;
}

static NTSTATUS APIENTRY
V3dRestartFromTimeout(PVOID Context)
{
    V3D42_ADAPTER *Adapter = Context;
    NTSTATUS Status = STATUS_INVALID_DEVICE_STATE;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Adapter) return STATUS_INVALID_PARAMETER;
    KeWaitForSingleObject(&Adapter->Lifecycle, Executive, KernelMode, FALSE, NULL);
    if (Adapter->Started && Adapter->Hardware.Open && !Adapter->Online &&
        Adapter->Faulted && !Adapter->Quarantined)
    {
        InterlockedExchange(&Adapter->Faulted, 0);
        InterlockedExchange(&Adapter->Online, 1);
        ExReInitializeRundownProtection(&Adapter->Access);
        Status = STATUS_SUCCESS;
    }
    KeReleaseMutex(&Adapter->Lifecycle, FALSE);
    return Status;
}
static VOID APIENTRY V3dUnload(VOID) {}

static VOID APIENTRY
V3dSetRoot(HANDLE Handle, CONST DXGKARG_SETROOTPAGETABLE *Args)
{
    if (!Handle || !Args || !Args->hContext || Args->Address.SegmentId || !Args->Address.SegmentOffset ||
        !Args->NumEntries || Args->NumEntries > (1u << V3D42_GPUVA_INDEX_BITS)) return;
    V3D42_CONTEXT *Context = Args->hContext;
    if (Context->Device->Adapter == Handle && Context->Device->Process)
        InterlockedExchange64((LONG64 *)&Context->RootOffset, Args->Address.SegmentOffset);
}

DRIVER_INITIALIZE DriverEntry;

static PDRIVER_DISPATCH V3dDxgkPnp;

static NTSTATUS NTAPI
V3dPnpCompletion(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS
V3dRewriteRequirements(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PIO_RESOURCE_REQUIREMENTS_LIST Old, New;
    FDT_DRIVER_TREE Tree;
    V3D_RESOURCES Resources = {0};
    ULONG64 Hub;
    NTSTATUS Status;

    Old = (PIO_RESOURCE_REQUIREMENTS_LIST)Irp->IoStatus.Information;
    if (!Old) Old = Stack->Parameters.FilterResourceRequirements.IoResourceRequirementList;
    if (!Old || !V3dResFindHub(Old, &Hub)) return STATUS_NOT_FOUND;
    Status = FdtDriverOpenByAddress(V3D_RES_COMPATIBLE, Hub, &Tree);
    if (NT_SUCCESS(Status))
    {
        Status = V3dResRead(&Tree, &Resources);
        FdtDriverClose(&Tree);
    }
    if (NT_SUCCESS(Status)) Status = V3dResBuild(Old, &Resources, &New);
    DbgPrint("rpi4v3d: device-tree resources for %I64x: hub %I64x+%lx, core %I64x+%lx, interrupt %lu %s: %lx\n", Hub,
             Resources.HubBase, Resources.HubLength, Resources.CoreBase, Resources.CoreLength, Resources.Gsi,
             Resources.EdgeTriggered ? "edge" : "level", Status);
    if (!NT_SUCCESS(Status)) return Status;
    ExFreePool(Old);
    Irp->IoStatus.Information = (ULONG_PTR)New;
    return STATUS_SUCCESS;
}

static NTSTATUS
V3dFilterRequirements(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PDEVICE_OBJECT Lower = IoGetLowerDeviceObject(DeviceObject);
    KEVENT Event;
    NTSTATUS Status;

    if (!Lower) return V3dDxgkPnp(DeviceObject, Irp);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, V3dPnpCompletion, &Event, TRUE, TRUE, TRUE);
    Status = IoCallDriver(Lower, Irp);
    ObDereferenceObject(Lower);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Irp->IoStatus.Status;
    }
    if ((NT_SUCCESS(Status) || Status == STATUS_NOT_SUPPORTED) && NT_SUCCESS(V3dRewriteRequirements(Irp)))
        Status = STATUS_SUCCESS;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI
V3dPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL && V3dDxgkPnp);
    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_FILTER_RESOURCE_REQUIREMENTS)
        return V3dFilterRequirements(DeviceObject, Irp);
    return V3dDxgkPnp(DeviceObject, Irp);
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Registry)
{
    DRIVER_INITIALIZATION_DATA Init = {0};
    NTSTATUS Status;
    Init.Version = DXGKDDI_INTERFACE_VERSION_WDDM2_0;
    Init.DxgkDdiAddDevice = V3dAdd;
    Init.DxgkDdiStartDevice = V3dStart;
    Init.DxgkDdiStopDevice = V3dStop;
    Init.DxgkDdiRemoveDevice = V3dRemove;
    Init.DxgkDdiDispatchIoRequest = V3dIo;
    Init.DxgkDdiInterruptRoutine = V3dInterrupt;
    Init.DxgkDdiDpcRoutine = V3dDpc;
    Init.DxgkDdiControlInterrupt = V3dControlInterrupt;
    Init.DxgkDdiQueryChildRelations = V3dDisplayChildren;
    Init.DxgkDdiQueryChildStatus = V3dDisplayChild;
    Init.DxgkDdiQueryDeviceDescriptor = V3dDisplayDescriptor;
    Init.DxgkDdiQueryInterface = V3dQueryInterface;
    Init.DxgkDdiGetStandardAllocationDriverData = V3dStandardAllocation;
    Init.DxgkDdiSetVidPnSourceAddress = V3dSourceAddress;
    Init.DxgkDdiSetVidPnSourceVisibility = Pi4Visibility;
    Init.DxgkDdiIsSupportedVidPn = Pi4Supported;
    Init.DxgkDdiEnumVidPnCofuncModality = Pi4Enum;
    Init.DxgkDdiCommitVidPn = Pi4Commit;
    Init.DxgkDdiUpdateActiveVidPnPresentPath = Pi4Update;
    Init.DxgkDdiRecommendFunctionalVidPn = Pi4Recommend;
    Init.DxgkDdiRecommendMonitorModes = Pi4Monitor;
    Init.DxgkDdiQueryVidPnHWCapability = Pi4VidPnCaps;
    Init.DxgkDdiSetPointerPosition = V3dPointerPosition;
    Init.DxgkDdiSetPointerShape = V3dPointerShape;
    Init.DxgkDdiSystemDisplayEnable = Pi4SystemEnable;
    Init.DxgkDdiSystemDisplayWrite = Pi4SystemWrite;
    Init.DxgkDdiStopDeviceAndReleasePostDisplayOwnership = V3dHandoff;
    Init.DxgkDdiSetPowerState = V3dPower;
    Init.DxgkDdiResetDevice = V3dReset;
    Init.DxgkDdiResetFromTimeout = V3dResetFromTimeout;
    Init.DxgkDdiRestartFromTimeout = V3dRestartFromTimeout;
    Init.DxgkDdiUnload = V3dUnload;
    Init.DxgkDdiQueryAdapterInfo = V3dQuery;
    Init.DxgkDdiEscape = V3dEscape;
    Init.DxgkDdiBuildPagingBuffer = V3dBuildPaging;
    Init.DxgkDdiRender = V3dRender;
    Init.DxgkDdiPatch = V3dPatch;
    Init.DxgkDdiSubmitCommand = V3dSubmit;
    Init.DxgkDdiSubmitCommandVirtual = V3dSubmitVirtual;
    Init.DxgkDdiPresent = V3dPresent;
    Init.DxgkDdiQueryCurrentFence = V3dQueryFence;
    Init.DxgkDdiGetNodeMetadata = V3dNodeMetadata;
    Init.DxgkDdiCreateProcess = V3dCreateProcess;
    Init.DxgkDdiDestroyProcess = V3dDestroyProcess;
    Init.DxgkDdiGetRootPageTableSize = V3dRootPageTableSize;
    Init.DxgkDdiSetRootPageTable = V3dSetRoot;
    Init.DxgkDdiCreateDevice = V3dCreateDevice;
    Init.DxgkDdiDestroyDevice = V3dDestroyDevice;
    Init.DxgkDdiCreateContext = V3dCreateContext;
    Init.DxgkDdiDestroyContext = V3dDestroyContext;
    Init.DxgkDdiCreateAllocation = V3dCreateAllocation;
    Init.DxgkDdiDestroyAllocation = V3dDestroyAllocation;
    Init.DxgkDdiOpenAllocation = V3dOpenAllocation;
    Init.DxgkDdiCloseAllocation = V3dCloseAllocation;
    Status = DxgkInitialize(Driver, Registry, &Init);
    if (NT_SUCCESS(Status))
    {
        NT_ASSERT(Driver->MajorFunction[IRP_MJ_PNP]);
        V3dDxgkPnp = Driver->MajorFunction[IRP_MJ_PNP];
        Driver->MajorFunction[IRP_MJ_PNP] = V3dPnp;
    }
    return Status;
}
