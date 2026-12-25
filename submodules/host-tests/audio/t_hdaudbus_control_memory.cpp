/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HD Audio bus keeps its position buffer, CORB/RIRB page and BDLs in non-cached memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/hdaudbus/fdo.cpp"
#include "drivers/wdm/audio/hdaudbus/hdac_controller.cpp"
#include <hostrt.h>
#include <hostwdf.h>
#include <stdlib.h>

#define MAX_PAGES 32

typedef struct _CONTROL_PAGE
{
    PVOID Base;
    SIZE_T Size;
    BOOLEAN NonCached;
    ULONG FreeCount;
} CONTROL_PAGE;

static FDO_CONTEXT Fdo;
static UINT8 Registers[0x4000];
static CM_PARTIAL_RESOURCE_DESCRIPTOR Resources[2];
static CONTROL_PAGE Pages[MAX_PAGES];
static ULONG PageCount;
static ULONG CachedFrees;
static ULONG Attempts;
static BOOLEAN FailRings;
static ULONGLONG Ceiling;

static CONTROL_PAGE *Allocate(SIZE_T Size, BOOLEAN NonCached, PHYSICAL_ADDRESS Highest)
{
    CONTROL_PAGE *Page;

    Attempts++;
    HOST_CHECK_MSG((ULONGLONG)Highest.QuadPart == Ceiling, "allocation %u DMA limit %#llx, expected %#llx",
                   Attempts, (unsigned long long)Highest.QuadPart, (unsigned long long)Ceiling);
    if (FailRings && Attempts == 2)
        return NULL;
    HOST_CHECK_MSG(PageCount < MAX_PAGES, "more than %u contiguous allocations", MAX_PAGES);
    if (PageCount >= MAX_PAGES)
        return NULL;
    Page = &Pages[PageCount++];
    Page->Base = aligned_alloc(PAGE_SIZE, (Size + PAGE_SIZE - 1) & ~(SIZE_T)(PAGE_SIZE - 1));
    Page->Size = Size;
    Page->NonCached = NonCached;
    return Page;
}

static CONTROL_PAGE *Find(PVOID Base)
{
    for (ULONG i = 0; i < PageCount; i++)
    {
        if (Pages[i].Base == Base)
            return &Pages[i];
    }
    HOST_CHECK_MSG(FALSE, "free of %p that was not allocated", Base);
    return NULL;
}

extern "C" PVOID NTAPI MmAllocateContiguousMemory(SIZE_T NumberOfBytes, PHYSICAL_ADDRESS HighestAcceptableAddress)
{
    CONTROL_PAGE *Page = Allocate(NumberOfBytes, FALSE, HighestAcceptableAddress);
    return Page ? Page->Base : NULL;
}

extern "C" PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T NumberOfBytes, PHYSICAL_ADDRESS LowestAcceptableAddress,
                                                               PHYSICAL_ADDRESS HighestAcceptableAddress,
                                                               PHYSICAL_ADDRESS BoundaryAddressMultiple,
                                                               MEMORY_CACHING_TYPE CacheType)
{
    CONTROL_PAGE *Page = Allocate(NumberOfBytes, CacheType == MmNonCached, HighestAcceptableAddress);
    return Page ? Page->Base : NULL;
}

extern "C" PVOID NTAPI MmAllocateContiguousNodeMemory(SIZE_T NumberOfBytes, PHYSICAL_ADDRESS LowestAcceptableAddress,
                                                       PHYSICAL_ADDRESS HighestAcceptableAddress,
                                                       PHYSICAL_ADDRESS BoundaryAddressMultiple, ULONG Protect,
                                                       NODE_REQUIREMENT PreferredNode)
{
    CONTROL_PAGE *Page = Allocate(NumberOfBytes, (Protect & PAGE_NOCACHE) != 0, HighestAcceptableAddress);
    return Page ? Page->Base : NULL;
}

extern "C" VOID NTAPI MmFreeContiguousMemory(PVOID BaseAddress)
{
    CONTROL_PAGE *Page = Find(BaseAddress);

    CachedFrees++;
    if (Page)
        Page->FreeCount++;
}

extern "C" VOID NTAPI MmFreeContiguousMemorySpecifyCache(PVOID BaseAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    CONTROL_PAGE *Page = Find(BaseAddress);

    if (!Page)
        return;
    HOST_CHECK_MSG(NumberOfBytes == Page->Size, "%p freed with size %zu, allocated %zu", BaseAddress,
                   (size_t)NumberOfBytes, (size_t)Page->Size);
    HOST_CHECK_MSG(CacheType == MmNonCached, "%p freed with cache type %d", BaseAddress, (int)CacheType);
    Page->FreeCount++;
}

extern "C" PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    return Registers;
}

extern "C" VOID NTAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes)
{
}

NTSTATUS NHLTCheckSupported(WDFDEVICE FxDevice)
{
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS NHLTQueryTableAddress(WDFDEVICE FxDevice, UINT64 *nhltAddr, UINT64 *nhltSz)
{
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS GetSOFTplg(WDFDEVICE FxDevice, SOF_TPLG *sofTplg)
{
    return STATUS_NOT_SUPPORTED;
}

static ULONG NTAPI GetBusData(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    static const UINT8 Config[0x10] = { 0x02, 0x10, 0xDE, 0x15, 0x06, 0x00, 0x10, 0x00, 0x00, 0x00, 0x03, 0x04 };

    if (Offset + Length > sizeof(Config))
        return 0;
    RtlCopyMemory(Buffer, &Config[Offset], Length);
    return Length;
}

static PVOID NTAPI GetTypedContext(PWDF_DRIVER_GLOBALS DriverGlobals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO TypeInfo)
{
    return &Fdo;
}

static ULONG NTAPI ResourceCount(PWDF_DRIVER_GLOBALS DriverGlobals, WDFCMRESLIST List)
{
    return RTL_NUMBER_OF(Resources);
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR NTAPI ResourceDescriptor(PWDF_DRIVER_GLOBALS DriverGlobals, WDFCMRESLIST List, ULONG Index)
{
    return Index < RTL_NUMBER_OF(Resources) ? &Resources[Index] : NULL;
}

static NTSTATUS NTAPI QueryForInterface(PWDF_DRIVER_GLOBALS DriverGlobals, WDFDEVICE Device, LPCGUID InterfaceType,
                                        PINTERFACE Interface, USHORT Size, USHORT Version, PVOID InterfaceSpecificData)
{
    PBUS_INTERFACE_STANDARD Bus = (PBUS_INTERFACE_STANDARD)Interface;

    RtlZeroMemory(Bus, Size);
    Bus->Size = Size;
    Bus->Version = Version;
    Bus->GetBusData = GetBusData;
    return STATUS_SUCCESS;
}

static VOID NTAPI InterruptInfo(PWDF_DRIVER_GLOBALS DriverGlobals, WDFINTERRUPT Interrupt, PWDF_INTERRUPT_INFO Info)
{
    Info->Vector = 0x51;
    Info->Irql = 5;
    Info->MessageSignaled = TRUE;
}

static VOID CheckController(USHORT Gcap, ULONGLONG Limit, BOOLEAN RejectRings)
{
    NTSTATUS Status;

    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(Pages, sizeof(Pages));
    PageCount = CachedFrees = Attempts = 0;
    Ceiling = Limit;
    FailRings = RejectRings;
    RtlCopyMemory(&Registers[HDA_REG_GCAP], &Gcap, sizeof(Gcap));
    Registers[HDA_REG_CORBSIZE] = 0x42;
    Registers[HDA_REG_RIRBSIZE] = 0x42;
    Fdo.Interrupt = (WDFINTERRUPT)&Fdo;

    Status = Fdo_EvtDevicePrepareHardware((WDFDEVICE)&Fdo, (WDFCMRESLIST)Resources, (WDFCMRESLIST)Resources);
    if (RejectRings)
    {
        HOST_CHECK_MSG(Status == STATUS_NO_MEMORY, "failed ring allocation returned 0x%08X", (unsigned)Status);
        HOST_CHECK_MSG(Attempts == 2 && PageCount == 1, "%u attempts, %u allocations", Attempts, PageCount);
        HOST_CHECK_MSG(Fdo.posbuf && Fdo.posbuf == Pages[0].Base, "position buffer missing");
        HOST_CHECK_MSG(Pages[0].Size == PAGE_SIZE, "position buffer size %zu", (size_t)Pages[0].Size);
        HOST_CHECK_MSG(Fdo.rb == NULL, "ring page installed after failed allocation");
    }
    else
    {
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "prepare hardware 0x%08X", (unsigned)Status);
        HOST_CHECK_MSG(Fdo.numStreams == 8, "%u streams for GCAP 0x%04X", Fdo.numStreams, Gcap);
        HOST_CHECK_MSG(PageCount == 2 + Fdo.numStreams, "%u allocations for the position buffer, rings and %u BDLs",
                       PageCount, Fdo.numStreams);
    }
    for (ULONG i = 0; i < PageCount; i++)
    {
        HOST_CHECK_MSG(Pages[i].FreeCount == 0, "allocation %u freed before release", i);
        HOST_CHECK_MSG(Pages[i].Base != NULL, "allocation %u failed", i);
        HOST_CHECK_MSG(Pages[i].NonCached, "allocation %u (%zu bytes) is cached", i, (size_t)Pages[i].Size);
    }

    Status = Fdo_EvtDeviceReleaseHardware((WDFDEVICE)&Fdo, (WDFCMRESLIST)Resources);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "release hardware 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(CachedFrees == 0, "%u control pages freed as cached memory", CachedFrees);
    HOST_CHECK_MSG(!Fdo.posbuf && !Fdo.rb && !Fdo.streams, "control memory still referenced after release");
    for (ULONG i = 0; i < PageCount; i++)
    {
        HOST_CHECK_MSG(Pages[i].FreeCount == 1, "allocation %u freed %u times", i, Pages[i].FreeCount);
        free(Pages[i].Base);
    }
}

int main()
{
    HostWdfSet(WdfObjectGetTypedContextWorker, GetTypedContext);
    HostWdfSet(WdfCmResourceListGetCount, ResourceCount);
    HostWdfSet(WdfCmResourceListGetDescriptor, ResourceDescriptor);
    HostWdfSet(WdfFdoQueryForInterface, QueryForInterface);
    HostWdfSet(WdfInterruptGetInfo, InterruptInfo);

    Resources[0].Type = CmResourceTypeMemory;
    Resources[0].u.Memory.Start.QuadPart = 0xFCB88000;
    Resources[0].u.Memory.Length = sizeof(Registers);
    Resources[1].Type = CmResourceTypeInterrupt;
    Resources[1].Flags = CM_RESOURCE_INTERRUPT_MESSAGE;
    Resources[1].u.Interrupt.Vector = 0x51;

    CheckController(0x4401, MAXULONG64, FALSE);
    CheckController(0x4400, MAXULONG32, FALSE);
    CheckController(0x4400, MAXULONG32, TRUE);
    return HOST_CHECK_DONE();
}
