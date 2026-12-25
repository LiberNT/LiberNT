/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2011 NetApp, Inc.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY NETAPP, INC ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL NETAPP, INC OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * PROJECT:     LiberNT Kernel
 * PURPOSE:     DMA remapping hardware of Intel processors (VT-d)
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Derived from sys/amd64/vmm/intel/vtd.c of FreeBSD.
 */

#include <ntoskrnl.h>
#include "dmaremap.h"
#include <drivers/acpi/acpi.h>

#define NDEBUG
#include <debug.h>

#define VTD_MAXIMUM_UNITS 16
#define VTD_REGISTER_SPACE (2 * PAGE_SIZE)

typedef struct _VTD_REGISTERS
{
    volatile ULONG Version;
    volatile ULONG Reserved0;
    volatile ULONG64 Capability;
    volatile ULONG64 ExtendedCapability;
    volatile ULONG GlobalCommand;
    volatile ULONG GlobalStatus;
    volatile ULONG64 RootTable;
    volatile ULONG64 ContextCommand;
    volatile ULONG Reserved1;
    volatile ULONG FaultStatus;
    volatile ULONG FaultEventControl;
} VTD_REGISTERS, *PVTD_REGISTERS;

C_ASSERT(FIELD_OFFSET(VTD_REGISTERS, GlobalCommand) == 0x18);
C_ASSERT(FIELD_OFFSET(VTD_REGISTERS, RootTable) == 0x20);
C_ASSERT(FIELD_OFFSET(VTD_REGISTERS, ContextCommand) == 0x28);
C_ASSERT(FIELD_OFFSET(VTD_REGISTERS, FaultStatus) == 0x34);

#define VTD_CAP_DOMAINS(Cap) (1UL << (4 + 2 * ((ULONG)(Cap) & 7)))
#define VTD_CAP_WRITE_BUFFER_FLUSH(Cap) (((Cap) >> 4) & 1)
#define VTD_CAP_CACHING_MODE(Cap) (((Cap) >> 7) & 1)
#define VTD_CAP_WIDTHS(Cap) ((ULONG)((Cap) >> 8) & 0x1F)
#define VTD_CAP_FAULT_OFFSET(Cap) (((ULONG)((Cap) >> 24) & 0x3FF) * 16)
#define VTD_CAP_LARGE_PAGES(Cap) ((ULONG)((Cap) >> 34) & 0xF)
#define VTD_CAP_FAULT_COUNT(Cap) (((ULONG)((Cap) >> 40) & 0xFF) + 1)

#define VTD_ECAP_COHERENT(Ecap) ((Ecap) & 1)
#define VTD_ECAP_PASS_THROUGH(Ecap) (((Ecap) >> 6) & 1)
#define VTD_ECAP_SNOOP_CONTROL(Ecap) (((Ecap) >> 7) & 1)
#define VTD_ECAP_IOTLB_OFFSET(Ecap) (((ULONG)((Ecap) >> 8) & 0x3FF) * 16)

#define VTD_COMMAND_WRITE_BUFFER_FLUSH (1UL << 27)
#define VTD_COMMAND_SET_ROOT_TABLE (1UL << 30)
#define VTD_COMMAND_TRANSLATION (1UL << 31)
/* The bits of the status that are commands which stay in force */
#define VTD_STATUS_PERSISTENT 0x96FFFFFF

#define VTD_CONTEXT_INVALIDATE (1ULL << 63)
#define VTD_CONTEXT_GLOBAL (1ULL << 61)

#define VTD_IOTLB_INVALIDATE (1ULL << 63)
#define VTD_IOTLB_GLOBAL (1ULL << 60)
#define VTD_IOTLB_DRAIN_READS (1ULL << 49)
#define VTD_IOTLB_DRAIN_WRITES (1ULL << 48)

#define VTD_PRESENT 1ULL
#define VTD_CONTEXT_TYPE_PASS_THROUGH (2ULL << 2)
#define VTD_READ 1ULL
#define VTD_WRITE 2ULL
#define VTD_LARGE (1ULL << 7)
#define VTD_SNOOP (1ULL << 11)

#define VTD_ENTRIES 512
#define VTD_HOST_DOMAIN 1

#define DMAR_TYPE_HARDWARE_UNIT 0
#define DMAR_TYPE_RESERVED_MEMORY 1
#define DMAR_SCOPE_ENDPOINT 1
#define DMAR_SCOPE_BRIDGE 2
#define DMAR_INCLUDE_ALL 1

#pragma pack(push, 1)
typedef struct _DMAR_TABLE
{
    DESCRIPTION_HEADER Header;
    UCHAR Width;
    UCHAR Flags;
    UCHAR Reserved[10];
} DMAR_TABLE, *PDMAR_TABLE;

typedef struct _DMAR_STRUCTURE
{
    USHORT Type;
    USHORT Length;
    union
    {
        struct
        {
            UCHAR Flags;
            UCHAR Size;
            USHORT Segment;
            ULONG64 Address;
        } HardwareUnit;
        struct
        {
            USHORT Reserved;
            USHORT Segment;
            ULONG64 BaseAddress;
            ULONG64 EndAddress;
        } ReservedMemory;
    };
} DMAR_STRUCTURE, *PDMAR_STRUCTURE;

typedef struct _DMAR_SCOPE
{
    UCHAR Type;
    UCHAR Length;
    USHORT Reserved;
    UCHAR EnumerationId;
    UCHAR Bus;
    struct
    {
        UCHAR Device;
        UCHAR Function;
    } Path[ANYSIZE_ARRAY];
} DMAR_SCOPE, *PDMAR_SCOPE;
#pragma pack(pop)

C_ASSERT(sizeof(DMAR_TABLE) == 48);

typedef struct _VTD_UNIT
{
    PVTD_REGISTERS Registers;
    PDMAR_STRUCTURE Structure;
} VTD_UNIT, *PVTD_UNIT;

static VTD_UNIT IopVtdUnits[VTD_MAXIMUM_UNITS];
static ULONG IopVtdUnitCount;
static PDMAR_TABLE IopVtdTable;
static PULONG64 IopVtdRoot;
static PULONG64 IopVtdContexts[256];
static ULONG64 IopVtdSnoop;
/* Where every device that is not attached goes: through untranslated, or to a domain that maps memory to itself */
static ULONG64 IopVtdHostContext[2];
static PIOMMU_DMA_DOMAIN IopVtdHostDomain;
static IOP_DMA_HARDWARE IopVtdHardware;

/* Every command bit that is in force has to be written again with a new one */
static
VOID
IopVtdCommand(
    _In_ PVTD_REGISTERS Registers,
    _In_ ULONG Set,
    _In_ ULONG Clear)
{
    ULONG Status = Registers->GlobalStatus & VTD_STATUS_PERSISTENT;

    Registers->GlobalCommand = (Status | Set) & ~Clear;
}

static
VOID
IopVtdFlushWrites(
    _In_ PVTD_REGISTERS Registers)
{
    if (!VTD_ECAP_COHERENT(Registers->ExtendedCapability))
        KeInvalidateAllCaches();
    else
        KeMemoryBarrier();
    if (VTD_CAP_WRITE_BUFFER_FLUSH(Registers->Capability))
    {
        IopVtdCommand(Registers, VTD_COMMAND_WRITE_BUFFER_FLUSH, 0);
        while (Registers->GlobalStatus & VTD_COMMAND_WRITE_BUFFER_FLUSH)
            YieldProcessor();
    }
}

/* TODO: invalidations are global; domain and page selective ones would cost other devices less */
static
VOID
IopVtdInvalidate(
    _In_ BOOLEAN Contexts)
{
    volatile ULONG64 *Iotlb;
    PVTD_REGISTERS Registers;
    ULONG Unit;

    for (Unit = 0; Unit < IopVtdUnitCount; Unit++)
    {
        Registers = IopVtdUnits[Unit].Registers;
        IopVtdFlushWrites(Registers);
        if (Contexts)
        {
            Registers->ContextCommand = VTD_CONTEXT_INVALIDATE | VTD_CONTEXT_GLOBAL;
            while (Registers->ContextCommand & VTD_CONTEXT_INVALIDATE)
                YieldProcessor();
        }
        Iotlb = (volatile ULONG64 *)((PUCHAR)Registers + VTD_ECAP_IOTLB_OFFSET(Registers->ExtendedCapability) + 8);
        *Iotlb = VTD_IOTLB_INVALIDATE | VTD_IOTLB_GLOBAL | VTD_IOTLB_DRAIN_READS | VTD_IOTLB_DRAIN_WRITES;
        while (*Iotlb & VTD_IOTLB_INVALIDATE)
            YieldProcessor();
    }
}

static
PDMAR_STRUCTURE
IopVtdNextStructure(
    _In_opt_ PDMAR_STRUCTURE Structure)
{
    PUCHAR Next = Structure == NULL ? (PUCHAR)(IopVtdTable + 1) : (PUCHAR)Structure + Structure->Length;
    PUCHAR End = (PUCHAR)IopVtdTable + IopVtdTable->Header.Length;

    if (Next + FIELD_OFFSET(DMAR_STRUCTURE, HardwareUnit) > End)
        return NULL;
    Structure = (PDMAR_STRUCTURE)Next;
    if (Structure->Length < FIELD_OFFSET(DMAR_STRUCTURE, HardwareUnit) || Next + Structure->Length > End)
        return NULL;
    return Structure;
}

/* Says whether one of the device scopes of the structure names this device, or a bridge above it */
static
BOOLEAN
IopVtdInScope(
    _In_ PDMAR_STRUCTURE Structure,
    _In_ ULONG HeaderLength,
    _In_ USHORT RequesterId)
{
    ULONG Offset, Hops, Hop;
    UCHAR Bus, LastBus;
    PDMAR_SCOPE Scope;

    for (Offset = HeaderLength;
         Offset + FIELD_OFFSET(DMAR_SCOPE, Path) <= Structure->Length;
         Offset += Scope->Length)
    {
        Scope = (PDMAR_SCOPE)((PUCHAR)Structure + Offset);
        if (Scope->Length <= FIELD_OFFSET(DMAR_SCOPE, Path) || Offset + Scope->Length > Structure->Length)
            break;
        if (Scope->Type != DMAR_SCOPE_ENDPOINT && Scope->Type != DMAR_SCOPE_BRIDGE)
            continue;
        Hops = (Scope->Length - FIELD_OFFSET(DMAR_SCOPE, Path)) / sizeof(Scope->Path[0]);

        /* Every function on the way but the last is a bridge */
        Bus = Scope->Bus;
        for (Hop = 0; Hop + 1 < Hops; Hop++)
        {
            if (!IopDmaBridgeBuses(Bus, Scope->Path[Hop].Device, Scope->Path[Hop].Function, &Bus, &LastBus))
                break;
        }
        if (Hop + 1 != Hops)
            continue;
        if (RequesterId == ((Bus << 8) | (Scope->Path[Hop].Device << 3) | Scope->Path[Hop].Function))
            return TRUE;
        if (Scope->Type == DMAR_SCOPE_BRIDGE &&
            IopDmaBridgeBuses(Bus, Scope->Path[Hop].Device, Scope->Path[Hop].Function, &Bus, &LastBus) &&
            (RequesterId >> 8) >= Bus && (RequesterId >> 8) <= LastBus)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
BOOLEAN
IopVtdCovers(
    _In_ USHORT RequesterId)
{
    ULONG Unit;

    for (Unit = 0; Unit < IopVtdUnitCount; Unit++)
    {
        PDMAR_STRUCTURE Structure = IopVtdUnits[Unit].Structure;

        if (Structure->HardwareUnit.Segment != 0)
            continue;
        if ((Structure->HardwareUnit.Flags & DMAR_INCLUDE_ALL) ||
            IopVtdInScope(Structure, RTL_SIZEOF_THROUGH_FIELD(DMAR_STRUCTURE, HardwareUnit), RequesterId))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* The firmware keeps using such memory for the device, so it has to stay reachable at its own address */
static
BOOLEAN
IopVtdHasReservedMemory(
    _In_ USHORT RequesterId)
{
    PDMAR_STRUCTURE Structure = NULL;

    while ((Structure = IopVtdNextStructure(Structure)) != NULL)
    {
        if (Structure->Type == DMAR_TYPE_RESERVED_MEMORY && Structure->ReservedMemory.Segment == 0 &&
            IopVtdInScope(Structure, RTL_SIZEOF_THROUGH_FIELD(DMAR_STRUCTURE, ReservedMemory), RequesterId))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
VOID
IopVtdSetContext(
    _In_ USHORT RequesterId,
    _In_opt_ PIOMMU_DMA_DOMAIN Domain)
{
    PULONG64 Entry = &IopVtdContexts[RequesterId >> 8][(RequesterId & 0xFF) * 2];
    ULONG64 Low, High;

    if (Domain != NULL)
    {
        Low = MmGetPhysicalAddress(Domain->Table).QuadPart | VTD_PRESENT;
        High = (IopVtdHardware.Levels - 2) | ((ULONG64)Domain->Id << 8);
    }
    else
    {
        Low = IopVtdHostContext[0];
        High = IopVtdHostContext[1];
    }

    /* Not present while the halves disagree */
    WriteRelease64((volatile LONG64 *)&Entry[0], 0);
    IopVtdInvalidate(TRUE);
    WriteRelease64((volatile LONG64 *)&Entry[1], (LONG64)High);
    WriteRelease64((volatile LONG64 *)&Entry[0], (LONG64)Low);
    IopVtdInvalidate(TRUE);
}

static
VOID
IopVtdStartUnits(VOID)
{
    PVTD_REGISTERS Registers;
    ULONG Unit;

    ASSERT(IopVtdRoot != NULL);

    for (Unit = 0; Unit < IopVtdUnitCount; Unit++)
    {
        Registers = IopVtdUnits[Unit].Registers;
        IopVtdFlushWrites(Registers);
        Registers->RootTable = MmGetPhysicalAddress(IopVtdRoot).QuadPart;
        IopVtdCommand(Registers, VTD_COMMAND_SET_ROOT_TABLE, 0);
        while ((Registers->GlobalStatus & VTD_COMMAND_SET_ROOT_TABLE) == 0)
            YieldProcessor();
    }
    IopVtdInvalidate(TRUE);
    for (Unit = 0; Unit < IopVtdUnitCount; Unit++)
    {
        Registers = IopVtdUnits[Unit].Registers;
        IopVtdCommand(Registers, VTD_COMMAND_TRANSLATION, 0);
        while ((Registers->GlobalStatus & VTD_COMMAND_TRANSLATION) == 0)
            YieldProcessor();
    }
}

static
VOID
IopVtdWake(VOID)
{
    PVTD_REGISTERS Registers;
    BOOLEAN Lost = FALSE;
    ULONG Unit;

    for (Unit = 0; Unit < IopVtdUnitCount; Unit++)
    {
        Registers = IopVtdUnits[Unit].Registers;
        if ((Registers->GlobalStatus & VTD_COMMAND_TRANSLATION) != 0 &&
            Registers->RootTable == (ULONG64)MmGetPhysicalAddress(IopVtdRoot).QuadPart)
        {
            continue;
        }
        Lost = TRUE;
        /* The firmware may have used it */
        IopVtdCommand(Registers, 0, VTD_COMMAND_TRANSLATION);
        while ((Registers->GlobalStatus & VTD_COMMAND_TRANSLATION) != 0)
            YieldProcessor();
    }
    if (!Lost)
        return;
    IopVtdStartUnits();
    DPRINT1("VT-d: translation on again, %lu unit(s)\n", IopVtdUnitCount);
}

/* Prepares the contexts of all devices and turns translation on */
static
NTSTATUS
IopVtdEnable(VOID)
{
    BOOLEAN PassThrough = TRUE;
    ULONG Unit, Bus, Index, Widths = 0x1F;
    PVTD_REGISTERS Registers;

    for (Unit = 0; Unit < IopVtdUnitCount; Unit++)
    {
        Registers = IopVtdUnits[Unit].Registers;
        if (Registers->GlobalStatus & VTD_COMMAND_TRANSLATION)
        {
            DPRINT1("VT-d: the firmware left translation on, which is not taken over\n");
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
        if (!VTD_ECAP_PASS_THROUGH(Registers->ExtendedCapability))
            PassThrough = FALSE;
        Widths &= VTD_CAP_WIDTHS(Registers->Capability);
    }

    if (PassThrough)
    {
        ULONG Width;

        BitScanReverse(&Width, Widths & 0xF);
        IopVtdHostContext[0] = VTD_CONTEXT_TYPE_PASS_THROUGH | VTD_PRESENT;
        IopVtdHostContext[1] = Width | (VTD_HOST_DOMAIN << 8);
    }
    else if (IopVtdHostDomain == NULL)
    {
        IopVtdHostDomain = IopDmaCreateIdentityDomain();
        if (IopVtdHostDomain == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        IopVtdHostContext[0] = MmGetPhysicalAddress(IopVtdHostDomain->Table).QuadPart | VTD_PRESENT;
        IopVtdHostContext[1] = (IopVtdHardware.Levels - 2) | ((ULONG64)IopVtdHostDomain->Id << 8);
    }

    if (IopVtdRoot == NULL)
        IopVtdRoot = IopDmaAllocateTable();
    if (IopVtdRoot == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Bus = 0; Bus < RTL_NUMBER_OF(IopVtdContexts); Bus++)
    {
        if (IopVtdContexts[Bus] == NULL)
            IopVtdContexts[Bus] = IopDmaAllocateTable();
        if (IopVtdContexts[Bus] == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        for (Index = 0; Index < IOP_DMA_ENTRIES; Index += 2)
        {
            IopVtdContexts[Bus][Index + 1] = IopVtdHostContext[1];
            IopVtdContexts[Bus][Index] = IopVtdHostContext[0];
        }
        IopVtdRoot[Bus * 2] = MmGetPhysicalAddress(IopVtdContexts[Bus]).QuadPart | VTD_PRESENT;
    }

    IopVtdStartUnits();
    DPRINT1("VT-d: translation on, %lu unit(s), other devices %s\n",
            IopVtdUnitCount, PassThrough ? "pass through" : "mapped one to one");
    return STATUS_SUCCESS;
}

static
const IOP_DMA_HARDWARE *
IopVtdGiveUp(VOID)
{
    while (IopVtdUnitCount != 0)
        MmUnmapIoSpace(IopVtdUnits[--IopVtdUnitCount].Registers, VTD_REGISTER_SPACE);
    ExFreePoolWithTag(IopVtdTable, TAG_DMA_REMAP);
    IopVtdTable = NULL;
    return NULL;
}

static
ULONG64
IopVtdTableEntry(
    _In_ ULONG64 Address,
    _In_ ULONG Level)
{
    UNREFERENCED_PARAMETER(Level);
    return Address | VTD_READ | VTD_WRITE;
}

static
ULONG64
IopVtdPageEntry(
    _In_ ULONG64 Address,
    _In_ ULONG Level,
    _In_ ULONG Access)
{
    if (Access & IOMMU_ACCESS_READ)
        Address |= VTD_READ;
    if (Access & IOMMU_ACCESS_WRITE)
        Address |= VTD_WRITE;
    return Address | IopVtdSnoop | (Level != 0 ? VTD_LARGE : 0);
}

static
BOOLEAN
IopVtdIsPage(
    _In_ ULONG64 Entry,
    _In_ ULONG Level)
{
    return Level == 0 || (Entry & VTD_LARGE) != 0;
}

static
ULONG
IopVtdPageAccess(
    _In_ ULONG64 Entry)
{
    return ((Entry & VTD_READ) != 0 ? IOMMU_ACCESS_READ : 0) | ((Entry & VTD_WRITE) != 0 ? IOMMU_ACCESS_WRITE : 0);
}

static
NTSTATUS
IopVtdCheckDevice(
    _In_ USHORT RequesterId)
{
    if (!IopVtdCovers(RequesterId))
        return STATUS_NOT_SUPPORTED;
    if (IopVtdHasReservedMemory(RequesterId))
    {
        DPRINT1("VT-d: device %04x has memory that the firmware uses, so it cannot be assigned\n", RequesterId);
        return STATUS_NOT_SUPPORTED;
    }
    return STATUS_SUCCESS;
}

static
VOID
IopVtdInvalidateDomain(
    _In_ PIOMMU_DMA_DOMAIN Domain)
{
    /* With caching mode the hardware also remembers what was not there, so this follows every change */
    UNREFERENCED_PARAMETER(Domain);
    IopVtdInvalidate(FALSE);
}

const IOP_DMA_HARDWARE *
IopFindIntelRemapping(VOID)
{
    ULONG Widths = 0x1F, LargePages = 0xF, Domains = 0x10000;
    PDMAR_STRUCTURE Structure = NULL;
    PHYSICAL_ADDRESS Address;
    PVTD_REGISTERS Registers;

    PAGED_CODE();

    IopVtdTable = IopDmaReadFirmwareTable('RAMD', sizeof(DMAR_TABLE));
    if (IopVtdTable == NULL)
        return NULL;

    IopVtdSnoop = VTD_SNOOP;
    while ((Structure = IopVtdNextStructure(Structure)) != NULL && IopVtdUnitCount < VTD_MAXIMUM_UNITS)
    {
        if (Structure->Type != DMAR_TYPE_HARDWARE_UNIT)
            continue;
        Address.QuadPart = Structure->HardwareUnit.Address;
        Registers = MmMapIoSpace(Address, VTD_REGISTER_SPACE, MmNonCached);
        if (Registers == NULL)
            return IopVtdGiveUp();
        ASSERT(VTD_ECAP_IOTLB_OFFSET(Registers->ExtendedCapability) + 16 <= VTD_REGISTER_SPACE);
        IopVtdUnits[IopVtdUnitCount].Registers = Registers;
        IopVtdUnits[IopVtdUnitCount].Structure = Structure;
        IopVtdUnitCount++;
        Domains = min(Domains, VTD_CAP_DOMAINS(Registers->Capability));
        Widths &= VTD_CAP_WIDTHS(Registers->Capability);
        LargePages &= VTD_CAP_LARGE_PAGES(Registers->Capability);
        if (!VTD_ECAP_SNOOP_CONTROL(Registers->ExtendedCapability))
            IopVtdSnoop = 0;
    }
    /* Bit 2 of the widths stands for 48 bits and four levels, bit 1 for 39 bits and three levels */
    if (IopVtdUnitCount == 0 || (Widths & 6) == 0)
        return IopVtdGiveUp();

    IopVtdHardware.Levels = (Widths & 4) ? 4 : 3;
    IopVtdHardware.LargePages = LargePages;
    /* Identifier 0 is reserved with caching mode */
    IopVtdHardware.FirstDomain = VTD_HOST_DOMAIN + 1;
    IopVtdHardware.MaximumDomains = Domains;
    IopVtdHardware.TableEntry = IopVtdTableEntry;
    IopVtdHardware.PageEntry = IopVtdPageEntry;
    IopVtdHardware.IsPage = IopVtdIsPage;
    IopVtdHardware.PageAccess = IopVtdPageAccess;
    IopVtdHardware.Enable = IopVtdEnable;
    IopVtdHardware.Wake = IopVtdWake;
    IopVtdHardware.CheckDevice = IopVtdCheckDevice;
    IopVtdHardware.SetDevice = IopVtdSetContext;
    IopVtdHardware.Invalidate = IopVtdInvalidateDomain;
    DPRINT1("VT-d: %lu remapping unit(s), %lu domains, %lu levels\n", IopVtdUnitCount, Domains, IopVtdHardware.Levels);
    return &IopVtdHardware;
}
