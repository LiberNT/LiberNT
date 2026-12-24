/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2016, Anish Gupta (anish@freebsd.org)
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice unmodified, this list of conditions, and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * PROJECT:     LiberNT Kernel
 * PURPOSE:     DMA remapping hardware of AMD processors (AMD-Vi)
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Derived from sys/amd64/vmm/amd/amdvi_hw.c of FreeBSD.
 */

#include <ntoskrnl.h>
#include "dmaremap.h"

#define NDEBUG
#include <debug.h>

#define AMDVI_MAXIMUM_UNITS 16
#define AMDVI_REGISTER_SPACE (4 * PAGE_SIZE)
#define AMDVI_DEVICES 0x10000
#define AMDVI_COMMANDS (PAGE_SIZE / sizeof(AMDVI_COMMAND))
#define AMDVI_EVENTS (PAGE_SIZE / sizeof(AMDVI_EVENT))
#define AMDVI_REPORTED_EVENTS 8

typedef struct _AMDVI_REGISTERS
{
    volatile ULONG64 DeviceTable;
    volatile ULONG64 CommandBuffer;
    volatile ULONG64 EventLog;
    volatile ULONG64 Control;
    UCHAR Reserved1[0x30 - 0x20];
    volatile ULONG64 Features;
    UCHAR Reserved2[0x2000 - 0x38];
    volatile ULONG64 CommandHead;
    volatile ULONG64 CommandTail;
    volatile ULONG64 EventHead;
    volatile ULONG64 EventTail;
    volatile ULONG64 Status;
} AMDVI_REGISTERS, *PAMDVI_REGISTERS;

C_ASSERT(FIELD_OFFSET(AMDVI_REGISTERS, Control) == 0x18);
C_ASSERT(FIELD_OFFSET(AMDVI_REGISTERS, Features) == 0x30);
C_ASSERT(FIELD_OFFSET(AMDVI_REGISTERS, CommandHead) == 0x2000);
C_ASSERT(FIELD_OFFSET(AMDVI_REGISTERS, Status) == 0x2020);

#define AMDVI_CONTROL_ENABLE (1ULL << 0)
#define AMDVI_CONTROL_TUNNEL (1ULL << 1)
#define AMDVI_CONTROL_EVENTS (1ULL << 2)
#define AMDVI_CONTROL_PASS_POSTED (1ULL << 8)
#define AMDVI_CONTROL_RESPONSE_PASS_POSTED (1ULL << 9)
#define AMDVI_CONTROL_COHERENT (1ULL << 10)
#define AMDVI_CONTROL_ISOCHRONOUS (1ULL << 11)
#define AMDVI_CONTROL_COMMANDS (1ULL << 12)

/* The overflow is cleared by writing it */
#define AMDVI_STATUS_EVENT_OVERFLOW (1ULL << 0)
#define AMDVI_STATUS_EVENTS_RUN (1ULL << 3)

#define AMDVI_FEATURE_INVALIDATE_ALL (1ULL << 6)

/* 256 commands or events of 16 bytes */
#define AMDVI_COMMAND_BUFFER_LENGTH (8ULL << 56)
#define AMDVI_EVENT_LOG_LENGTH (8ULL << 56)
#define AMDVI_DEVICE_TABLE_PAGES 512

typedef struct _AMDVI_COMMAND
{
    ULONG64 Low;
    ULONG64 High;
} AMDVI_COMMAND, *PAMDVI_COMMAND;

typedef struct _AMDVI_EVENT
{
    ULONG64 Low;
    ULONG64 Address;
} AMDVI_EVENT, *PAMDVI_EVENT;

C_ASSERT(sizeof(AMDVI_EVENT) == 16);
C_ASSERT(AMDVI_DEVICES % (AMDVI_COMMANDS / 4) == 0);

#define AMDVI_EVENT_CODE(Low) ((ULONG)((Low) >> 60))
#define AMDVI_EVENT_PAGE_FAULT 2
#define AMDVI_EVENT_WRITE (1ULL << 53)

#define AMDVI_COMMAND_WAIT (1ULL << 60)
#define AMDVI_COMMAND_INVALIDATE_DEVICE (2ULL << 60)
#define AMDVI_COMMAND_INVALIDATE_PAGES (3ULL << 60)
#define AMDVI_COMMAND_INVALIDATE_UNIT (8ULL << 60)
#define AMDVI_WAIT_STORE 1ULL
#define AMDVI_WAIT_DONE 0xA5A5ULL
/* Every address, and the table entries above the pages as well */
#define AMDVI_INVALIDATE_ALL (0x7FFFFFFFFFFFF000ULL | 3)

/* An entry of zeros lets the device through untranslated, its interrupts included, but refuses to translate for it */
typedef struct _AMDVI_DEVICE_ENTRY
{
    ULONG64 Data[4];
} AMDVI_DEVICE_ENTRY, *PAMDVI_DEVICE_ENTRY;

C_ASSERT(sizeof(AMDVI_DEVICE_ENTRY) == 32);

#define AMDVI_DEVICE_VALID (1ULL << 0)
#define AMDVI_DEVICE_TRANSLATION (1ULL << 1)
#define AMDVI_DEVICE_LEVELS(Levels) ((ULONG64)(Levels) << 9)
#define AMDVI_DEVICE_READ (1ULL << 61)
#define AMDVI_DEVICE_WRITE (1ULL << 62)
/* Report only the first fault of a page */
#define AMDVI_DEVICE_ONE_FAULT (1ULL << 33)
/* The device may ask for translations and use the addresses it got */
#define AMDVI_DEVICE_IOTLB (1ULL << 32)
/* A valid entry closes the port and the system management address ranges unless it says otherwise */
#define AMDVI_DEVICE_PASS_PORTS (1ULL << 35)
#define AMDVI_DEVICE_PASS_SYSTEM_MANAGEMENT (1ULL << 40)

#define AMDVI_PAGE_PRESENT (1ULL << 0)
#define AMDVI_PAGE_NEXT_LEVEL(Level) ((ULONG64)(Level) << 9)
#define AMDVI_PAGE_COHERENT (1ULL << 60)
#define AMDVI_PAGE_READ (1ULL << 61)
#define AMDVI_PAGE_WRITE (1ULL << 62)

#define IVRS_HARDWARE 0x10
#define IVRS_HARDWARE_FEATURES 0x11
#define IVRS_HARDWARE_MIXED 0x40
#define IVRS_MEMORY_ALL 0x20
#define IVRS_MEMORY_DEVICE 0x21
#define IVRS_MEMORY_RANGE 0x22

#define IVRS_FLAG_TUNNEL 0x01
#define IVRS_FLAG_PASS_POSTED 0x02
#define IVRS_FLAG_RESPONSE_PASS_POSTED 0x04
#define IVRS_FLAG_ISOCHRONOUS 0x08
#define IVRS_FLAG_IOTLB 0x10
#define IVRS_FLAG_COHERENT 0x20

#define IVRS_DEVICE_ALL 1
#define IVRS_DEVICE_SELECT 2
#define IVRS_DEVICE_START 3
#define IVRS_DEVICE_END 4
#define IVRS_DEVICE_ALIAS_SELECT 0x42
#define IVRS_DEVICE_ALIAS_START 0x43
#define IVRS_DEVICE_EXTENDED_SELECT 0x46
#define IVRS_DEVICE_EXTENDED_START 0x47
#define IVRS_DEVICE_ACPI 0xF0

#define IVRS_EXTENDED_NO_TRANSLATION_REQUESTS 0x80000000

/* The units have the feature register */
#define IVRS_INFORMATION_FEATURES 0x00000001

#pragma pack(push, 1)
typedef struct _IVRS_TABLE
{
    DESCRIPTION_HEADER Header;
    ULONG Information;
    ULONG64 Reserved;
} IVRS_TABLE, *PIVRS_TABLE;

typedef struct _IVRS_BLOCK
{
    UCHAR Type;
    UCHAR Flags;
    USHORT Length;
    USHORT DeviceId;
    union
    {
        struct
        {
            USHORT CapabilityOffset;
            ULONG64 Address;
            USHORT Segment;
            USHORT Information;
            ULONG Features;
        } Hardware;
        struct
        {
            USHORT LastDeviceId;
        } Memory;
    };
} IVRS_BLOCK, *PIVRS_BLOCK;
#pragma pack(pop)

C_ASSERT(sizeof(IVRS_TABLE) == 48);
C_ASSERT(FIELD_OFFSET(IVRS_BLOCK, Hardware.Address) == 8);
C_ASSERT(sizeof(IVRS_BLOCK) == 24);

typedef struct _AMDVI_UNIT
{
    ULONG64 Address;
    PAMDVI_REGISTERS Registers;
    PAMDVI_COMMAND Commands;
    PAMDVI_EVENT Events;
    volatile ULONG64 *Completion;
    UCHAR Flags;
} AMDVI_UNIT, *PAMDVI_UNIT;

static AMDVI_UNIT IopAmdviUnits[AMDVI_MAXIMUM_UNITS];
static ULONG IopAmdviUnitCount;
static PIVRS_TABLE IopAmdviTable;
static PAMDVI_DEVICE_ENTRY IopAmdviDevices;
static IOP_DMA_HARDWARE IopAmdviHardware;

static
PIVRS_BLOCK
IopAmdviNextBlock(
    _In_opt_ PIVRS_BLOCK Block)
{
    PUCHAR Next = Block == NULL ? (PUCHAR)(IopAmdviTable + 1) : (PUCHAR)Block + Block->Length;
    PUCHAR End = (PUCHAR)IopAmdviTable + IopAmdviTable->Header.Length;

    if (Next + sizeof(*Block) > End)
        return NULL;
    Block = (PIVRS_BLOCK)Next;
    if (Block->Length < sizeof(*Block) || Next + Block->Length > End)
        return NULL;
    return Block;
}

static
BOOLEAN
IopAmdviIsHardware(
    _In_ PIVRS_BLOCK Block)
{
    return (Block->Type == IVRS_HARDWARE || Block->Type == IVRS_HARDWARE_FEATURES || Block->Type == IVRS_HARDWARE_MIXED) &&
           Block->Hardware.Segment == 0;
}

/* Says whether a unit handles the device, whether the device appears to it under another name, and whether it must not ask for translations */
static
BOOLEAN
IopAmdviCovers(
    _In_ PIVRS_BLOCK Block,
    _In_ USHORT RequesterId,
    _Inout_ PBOOLEAN Alias,
    _Inout_ PBOOLEAN NoRequests)
{
    ULONG Offset = Block->Type == IVRS_HARDWARE ? 24 : 40, Length;
    USHORT DeviceId, Start = 0, Source = 0, StartSource = 0;
    BOOLEAN Range = FALSE, Covered = FALSE, Forbidden = FALSE, StartForbidden = FALSE;
    PUCHAR Entry;

    for (; Offset + 4 <= Block->Length; Offset += Length)
    {
        Entry = (PUCHAR)Block + Offset;
        DeviceId = *(UNALIGNED USHORT *)&Entry[1];
        Length = 4UL << (Entry[0] >> 6);
        if (Entry[0] == IVRS_DEVICE_ACPI)
            Length = Offset + 22 <= Block->Length ? 22 + Entry[21] : 22;
        if (Offset + Length > Block->Length)
            break;
        if (Entry[0] == IVRS_DEVICE_ALIAS_SELECT || Entry[0] == IVRS_DEVICE_ALIAS_START)
            Source = *(UNALIGNED USHORT *)&Entry[5];
        if (Entry[0] == IVRS_DEVICE_EXTENDED_SELECT || Entry[0] == IVRS_DEVICE_EXTENDED_START)
            Forbidden = (*(UNALIGNED ULONG *)&Entry[4] & IVRS_EXTENDED_NO_TRANSLATION_REQUESTS) != 0;

        switch (Entry[0])
        {
            case IVRS_DEVICE_ALL:
                Covered = TRUE;
                break;

            case IVRS_DEVICE_SELECT:
                Covered = Covered || DeviceId == RequesterId;
                break;

            case IVRS_DEVICE_EXTENDED_SELECT:
                if (DeviceId == RequesterId)
                {
                    Covered = TRUE;
                    *NoRequests = *NoRequests || Forbidden;
                }
                break;

            case IVRS_DEVICE_ALIAS_SELECT:
                if (DeviceId == RequesterId)
                {
                    Covered = TRUE;
                    *Alias = *Alias || Source != RequesterId;
                }
                break;

            case IVRS_DEVICE_START:
            case IVRS_DEVICE_EXTENDED_START:
            case IVRS_DEVICE_ALIAS_START:
                Range = Entry[0] == IVRS_DEVICE_ALIAS_START;
                StartForbidden = Entry[0] == IVRS_DEVICE_EXTENDED_START && Forbidden;
                Start = DeviceId;
                StartSource = Source;
                break;

            case IVRS_DEVICE_END:
                if (RequesterId >= Start && RequesterId <= DeviceId)
                {
                    Covered = TRUE;
                    *Alias = *Alias || (Range && StartSource != RequesterId);
                    *NoRequests = *NoRequests || StartForbidden;
                }
                break;

            default:
                break;
        }
    }
    return Covered;
}

static
NTSTATUS
IopAmdviCheckDevice(
    _In_ USHORT RequesterId)
{
    BOOLEAN Covered = FALSE, Alias = FALSE, NoRequests = FALSE, Reserved = FALSE;
    PIVRS_BLOCK Block = NULL;

    while ((Block = IopAmdviNextBlock(Block)) != NULL)
    {
        if (IopAmdviIsHardware(Block))
            Covered = IopAmdviCovers(Block, RequesterId, &Alias, &NoRequests) || Covered;
        else if (Block->Type == IVRS_MEMORY_ALL)
            Reserved = TRUE;
        else if (Block->Type == IVRS_MEMORY_DEVICE)
            Reserved = Reserved || Block->DeviceId == RequesterId;
        else if (Block->Type == IVRS_MEMORY_RANGE)
            Reserved = Reserved || (RequesterId >= Block->DeviceId && RequesterId <= Block->Memory.LastDeviceId);
    }
    if (Covered && !Alias && !Reserved)
        return STATUS_SUCCESS;
    DPRINT1("AMD-Vi: device %04x cannot be assigned: %s\n",
            RequesterId,
            !Covered ? "no unit handles it" : Alias ? "it uses the name of another device" : "the firmware uses its memory");
    return STATUS_NOT_SUPPORTED;
}

static
VOID
IopAmdviSubmit(
    _In_ PAMDVI_UNIT Unit,
    _In_ ULONG64 Low,
    _In_ ULONG64 High)
{
    ULONG Tail = (ULONG)Unit->Registers->CommandTail / sizeof(AMDVI_COMMAND);

    /* Each batch waits for its end, so there is always room */
    ASSERT(Tail < AMDVI_COMMANDS);
    Unit->Commands[Tail].Low = Low;
    Unit->Commands[Tail].High = High;
    KeMemoryBarrier();
    Unit->Registers->CommandTail = ((Tail + 1) % AMDVI_COMMANDS) * sizeof(AMDVI_COMMAND);
}

static
VOID
IopAmdviFinish(
    _In_ PAMDVI_UNIT Unit)
{
    WriteRelease64((volatile LONG64 *)Unit->Completion, 0);
    IopAmdviSubmit(Unit,
                   MmGetPhysicalAddress((PVOID)Unit->Completion).QuadPart | AMDVI_WAIT_STORE | AMDVI_COMMAND_WAIT,
                   AMDVI_WAIT_DONE);
    while (ReadAcquire64((volatile LONG64 *)Unit->Completion) != AMDVI_WAIT_DONE)
        YieldProcessor();
}

/* Being switched off does not make a unit forget the entries and translations that the firmware had it use */
static
VOID
IopAmdviForgetAll(
    _In_ PAMDVI_UNIT Unit)
{
    ULONG Id;

    if ((IopAmdviTable->Information & IVRS_INFORMATION_FEATURES) != 0 &&
        (Unit->Registers->Features & AMDVI_FEATURE_INVALIDATE_ALL) != 0)
    {
        IopAmdviSubmit(Unit, AMDVI_COMMAND_INVALIDATE_UNIT, 0);
        IopAmdviFinish(Unit);
        return;
    }
    for (Id = 0; Id < AMDVI_DEVICES; Id++)
    {
        IopAmdviSubmit(Unit, AMDVI_COMMAND_INVALIDATE_DEVICE | Id, 0);
        IopAmdviSubmit(Unit, AMDVI_COMMAND_INVALIDATE_PAGES | ((ULONG64)Id << 32), AMDVI_INVALIDATE_ALL);
        if (Id % (AMDVI_COMMANDS / 4) == AMDVI_COMMANDS / 4 - 1)
            IopAmdviFinish(Unit);
    }
}

static
VOID
IopAmdviReportEvent(
    _In_ ULONG64 Low,
    _In_ ULONG64 Address)
{
    if (AMDVI_EVENT_CODE(Low) == AMDVI_EVENT_PAGE_FAULT)
    {
        DPRINT1("AMD-Vi: device %04x was refused a %s at 0x%I64x, domain %u\n",
                (USHORT)Low,
                (Low & AMDVI_EVENT_WRITE) != 0 ? "write" : "read",
                Address,
                (USHORT)(Low >> 32));
        return;
    }
    DPRINT1("AMD-Vi: event %lu: 0x%016I64x 0x%016I64x\n", AMDVI_EVENT_CODE(Low), Low, Address);
}

/* TODO: take the events when the unit interrupts; until then they wait for the next change of a domain or a device */
static
VOID
IopAmdviTakeEvents(
    _In_ PAMDVI_UNIT Unit)
{
    ULONG Head = (ULONG)Unit->Registers->EventHead / sizeof(AMDVI_EVENT);
    ULONG Tail = (ULONG)Unit->Registers->EventTail / sizeof(AMDVI_EVENT);
    ULONG Count = 0;
    ULONG64 Low;

    ASSERT(Head < AMDVI_EVENTS);
    ASSERT(Tail < AMDVI_EVENTS);
    for (; Head != Tail; Head = (Head + 1) % AMDVI_EVENTS)
    {
        /* The tail can move before the event is in memory */
        Low = ReadAcquire64((volatile LONG64 *)&Unit->Events[Head].Low);
        if (AMDVI_EVENT_CODE(Low) == 0)
            break;
        if (Count++ < AMDVI_REPORTED_EVENTS)
            IopAmdviReportEvent(Low, Unit->Events[Head].Address);
        WriteRelease64((volatile LONG64 *)&Unit->Events[Head].Low, 0);
    }
    if (Count > AMDVI_REPORTED_EVENTS)
        DPRINT1("AMD-Vi: %lu more event(s)\n", Count - AMDVI_REPORTED_EVENTS);
    if (Count != 0)
        Unit->Registers->EventHead = Head * sizeof(AMDVI_EVENT);

    if ((Unit->Registers->Status & AMDVI_STATUS_EVENT_OVERFLOW) != 0)
    {
        Unit->Registers->Control &= ~AMDVI_CONTROL_EVENTS;
        /* An entry the unit has begun is finished first; the next call goes on from here */
        if ((Unit->Registers->Status & AMDVI_STATUS_EVENTS_RUN) != 0)
            return;
        DPRINT1("AMD-Vi: the event log was full, later events are lost\n");
        Unit->Registers->Status = AMDVI_STATUS_EVENT_OVERFLOW;
        Unit->Registers->Control |= AMDVI_CONTROL_EVENTS;
    }
}

/* TODO: invalidate only the pages that changed */
static
VOID
IopAmdviInvalidate(
    _In_ PIOMMU_DMA_DOMAIN Domain)
{
    ULONG Unit;

    for (Unit = 0; Unit < IopAmdviUnitCount; Unit++)
    {
        IopAmdviSubmit(&IopAmdviUnits[Unit],
                       AMDVI_COMMAND_INVALIDATE_PAGES | ((ULONG64)Domain->Id << 32),
                       AMDVI_INVALIDATE_ALL);
        IopAmdviFinish(&IopAmdviUnits[Unit]);
        IopAmdviTakeEvents(&IopAmdviUnits[Unit]);
    }
}

/* The entry of a device in no domain. It reaches all memory as if the unit were off, translation requests included */
static
AMDVI_DEVICE_ENTRY
IopAmdviPassThrough(
    _In_ USHORT RequesterId)
{
    BOOLEAN Covered = FALSE, Alias = FALSE, NoRequests = FALSE;
    AMDVI_DEVICE_ENTRY Entry = { { 0 } };
    PIVRS_BLOCK Block = NULL;

    while ((Block = IopAmdviNextBlock(Block)) != NULL)
    {
        if (!IopAmdviIsHardware(Block) || !IopAmdviCovers(Block, RequesterId, &Alias, &NoRequests))
            continue;
        Covered = TRUE;
        NoRequests = NoRequests || (Block->Flags & IVRS_FLAG_IOTLB) == 0;
    }
    if (Covered && !NoRequests)
    {
        Entry.Data[0] = AMDVI_DEVICE_VALID | AMDVI_DEVICE_TRANSLATION | AMDVI_DEVICE_LEVELS(0) |
                        AMDVI_DEVICE_READ | AMDVI_DEVICE_WRITE;
        Entry.Data[1] = AMDVI_DEVICE_IOTLB | AMDVI_DEVICE_PASS_PORTS | AMDVI_DEVICE_PASS_SYSTEM_MANAGEMENT;
    }
    return Entry;
}

static
VOID
IopAmdviSetDevice(
    _In_ USHORT RequesterId,
    _In_opt_ PIOMMU_DMA_DOMAIN Domain)
{
    PAMDVI_DEVICE_ENTRY Entry = &IopAmdviDevices[RequesterId];
    AMDVI_DEVICE_ENTRY PassThrough;
    ULONG Unit;

    /* A device in a domain gets no translations to keep, so the order below never leaves it with one */
    if (Domain != NULL)
    {
        ASSERT(Domain->Id >= IopAmdviHardware.FirstDomain);
        WriteRelease64((volatile LONG64 *)&Entry->Data[1], (LONG64)(Domain->Id | AMDVI_DEVICE_ONE_FAULT));
        WriteRelease64((volatile LONG64 *)&Entry->Data[0],
                       (LONG64)(MmGetPhysicalAddress(Domain->Table).QuadPart | AMDVI_DEVICE_LEVELS(IopAmdviHardware.Levels) |
                                AMDVI_DEVICE_VALID | AMDVI_DEVICE_TRANSLATION | AMDVI_DEVICE_READ | AMDVI_DEVICE_WRITE));
    }
    else
    {
        PassThrough = IopAmdviPassThrough(RequesterId);
        WriteRelease64((volatile LONG64 *)&Entry->Data[0], (LONG64)PassThrough.Data[0]);
        WriteRelease64((volatile LONG64 *)&Entry->Data[1], (LONG64)PassThrough.Data[1]);
    }
    for (Unit = 0; Unit < IopAmdviUnitCount; Unit++)
    {
        IopAmdviSubmit(&IopAmdviUnits[Unit], AMDVI_COMMAND_INVALIDATE_DEVICE | RequesterId, 0);
        IopAmdviFinish(&IopAmdviUnits[Unit]);
        IopAmdviTakeEvents(&IopAmdviUnits[Unit]);
    }
}

static
NTSTATUS
IopAmdviPrepareUnit(
    _Inout_ PAMDVI_UNIT Unit)
{
    if (Unit->Registers->Control & AMDVI_CONTROL_ENABLE)
    {
        DPRINT1("AMD-Vi: the firmware left translation on, which is not taken over\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (Unit->Commands == NULL)
        Unit->Commands = (PAMDVI_COMMAND)IopDmaAllocateTable();
    if (Unit->Events == NULL)
        Unit->Events = (PAMDVI_EVENT)IopDmaAllocateTable();
    if (Unit->Completion == NULL)
        Unit->Completion = IopDmaAllocateTable();
    if (Unit->Commands == NULL || Unit->Events == NULL || Unit->Completion == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    return STATUS_SUCCESS;
}

static
ULONG64
IopAmdviDeviceTable(VOID)
{
    ASSERT(IopAmdviDevices != NULL);
    return MmGetPhysicalAddress(IopAmdviDevices).QuadPart | (AMDVI_DEVICE_TABLE_PAGES - 1);
}

static
VOID
IopAmdviStartUnit(
    _In_ PAMDVI_UNIT Unit)
{
    ULONG64 Control = AMDVI_CONTROL_ENABLE | AMDVI_CONTROL_COMMANDS | AMDVI_CONTROL_EVENTS;

    ASSERT(!(Unit->Registers->Control & AMDVI_CONTROL_ENABLE));
    ASSERT(Unit->Commands != NULL);
    ASSERT(Unit->Events != NULL);
    ASSERT(Unit->Completion != NULL);

    Unit->Registers->DeviceTable = IopAmdviDeviceTable();
    Unit->Registers->CommandBuffer = MmGetPhysicalAddress(Unit->Commands).QuadPart | AMDVI_COMMAND_BUFFER_LENGTH;
    Unit->Registers->CommandHead = 0;
    Unit->Registers->CommandTail = 0;
    Unit->Registers->EventLog = MmGetPhysicalAddress(Unit->Events).QuadPart | AMDVI_EVENT_LOG_LENGTH;
    Unit->Registers->EventHead = 0;
    Unit->Registers->EventTail = 0;

    if (Unit->Flags & IVRS_FLAG_TUNNEL)
        Control |= AMDVI_CONTROL_TUNNEL;
    if (Unit->Flags & IVRS_FLAG_PASS_POSTED)
        Control |= AMDVI_CONTROL_PASS_POSTED;
    if (Unit->Flags & IVRS_FLAG_RESPONSE_PASS_POSTED)
        Control |= AMDVI_CONTROL_RESPONSE_PASS_POSTED;
    if (Unit->Flags & IVRS_FLAG_ISOCHRONOUS)
        Control |= AMDVI_CONTROL_ISOCHRONOUS;
    if (Unit->Flags & IVRS_FLAG_COHERENT)
        Control |= AMDVI_CONTROL_COHERENT;
    KeMemoryBarrier();
    Unit->Registers->Control = Control;
    IopAmdviForgetAll(Unit);
}

static
NTSTATUS
IopAmdviEnable(VOID)
{
    PHYSICAL_ADDRESS Highest = { .QuadPart = IOP_DMA_ADDRESS_MASK };
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < IopAmdviUnitCount; Index++)
    {
        Status = IopAmdviPrepareUnit(&IopAmdviUnits[Index]);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (IopAmdviDevices == NULL)
    {
        IopAmdviDevices = MmAllocateContiguousMemory(AMDVI_DEVICES * sizeof(AMDVI_DEVICE_ENTRY), Highest);
        if (IopAmdviDevices == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        for (Index = 0; Index < AMDVI_DEVICES; Index++)
            IopAmdviDevices[Index] = IopAmdviPassThrough((USHORT)Index);
    }

    for (Index = 0; Index < IopAmdviUnitCount; Index++)
    {
        IopAmdviStartUnit(&IopAmdviUnits[Index]);
    }
    DPRINT1("AMD-Vi: translation on, %lu unit(s), other devices pass through\n", IopAmdviUnitCount);
    return STATUS_SUCCESS;
}

static
VOID
IopAmdviWake(VOID)
{
    PAMDVI_UNIT Unit;
    ULONG Index;

    for (Index = 0; Index < IopAmdviUnitCount; Index++)
    {
        Unit = &IopAmdviUnits[Index];
        if ((Unit->Registers->Control & AMDVI_CONTROL_ENABLE) != 0 && Unit->Registers->DeviceTable == IopAmdviDeviceTable())
            continue;
        /* The firmware may have used it; the refusals that were not taken are lost with the log's position */
        Unit->Registers->Control = 0;
        RtlZeroMemory(Unit->Events, PAGE_SIZE);
        IopAmdviStartUnit(Unit);
        DPRINT1("AMD-Vi: translation of unit %lu on again\n", Index);
    }
}

static
ULONG64
IopAmdviTableEntry(
    _In_ ULONG64 Address,
    _In_ ULONG Level)
{
    return Address | AMDVI_PAGE_NEXT_LEVEL(Level) | AMDVI_PAGE_PRESENT | AMDVI_PAGE_READ | AMDVI_PAGE_WRITE;
}

static
ULONG64
IopAmdviPageEntry(
    _In_ ULONG64 Address,
    _In_ ULONG Level,
    _In_ ULONG Access)
{
    UNREFERENCED_PARAMETER(Level);
    if (Access & IOMMU_ACCESS_READ)
        Address |= AMDVI_PAGE_READ;
    if (Access & IOMMU_ACCESS_WRITE)
        Address |= AMDVI_PAGE_WRITE;
    return Address | AMDVI_PAGE_PRESENT | AMDVI_PAGE_COHERENT;
}

static
BOOLEAN
IopAmdviIsPage(
    _In_ ULONG64 Entry,
    _In_ ULONG Level)
{
    UNREFERENCED_PARAMETER(Level);
    return (Entry & AMDVI_PAGE_NEXT_LEVEL(7)) == 0;
}

static
ULONG
IopAmdviPageAccess(
    _In_ ULONG64 Entry)
{
    return ((Entry & AMDVI_PAGE_READ) != 0 ? IOMMU_ACCESS_READ : 0) | ((Entry & AMDVI_PAGE_WRITE) != 0 ? IOMMU_ACCESS_WRITE : 0);
}

const IOP_DMA_HARDWARE *
IopFindAmdRemapping(VOID)
{
    PIVRS_BLOCK Block = NULL;
    PHYSICAL_ADDRESS Address;
    PAMDVI_UNIT Unit;
    ULONG Index;

    PAGED_CODE();

    IopAmdviTable = IopDmaReadFirmwareTable('SRVI', sizeof(IVRS_TABLE));
    if (IopAmdviTable == NULL)
        return NULL;

    while ((Block = IopAmdviNextBlock(Block)) != NULL)
    {
        if (!IopAmdviIsHardware(Block))
            continue;
        /* Newer kinds of block describe a unit again that an older one already named */
        for (Index = 0; Index < IopAmdviUnitCount && IopAmdviUnits[Index].Address != Block->Hardware.Address; Index++)
            ;
        if (Index != IopAmdviUnitCount || Index == AMDVI_MAXIMUM_UNITS)
            continue;
        Address.QuadPart = Block->Hardware.Address;
        Unit = &IopAmdviUnits[Index];
        Unit->Registers = MmMapIoSpace(Address, AMDVI_REGISTER_SPACE, MmNonCached);
        if (Unit->Registers == NULL)
            break;
        Unit->Address = Block->Hardware.Address;
        Unit->Flags = Block->Flags;
        IopAmdviUnitCount++;
    }
    if (IopAmdviUnitCount == 0)
    {
        ExFreePoolWithTag(IopAmdviTable, TAG_DMA_REMAP);
        IopAmdviTable = NULL;
        return NULL;
    }

    IopAmdviHardware.Levels = 4;
    IopAmdviHardware.LargePages = 3;
    IopAmdviHardware.FirstDomain = 1;
    IopAmdviHardware.MaximumDomains = 0x10000;
    IopAmdviHardware.TableEntry = IopAmdviTableEntry;
    IopAmdviHardware.PageEntry = IopAmdviPageEntry;
    IopAmdviHardware.IsPage = IopAmdviIsPage;
    IopAmdviHardware.PageAccess = IopAmdviPageAccess;
    IopAmdviHardware.Enable = IopAmdviEnable;
    IopAmdviHardware.Wake = IopAmdviWake;
    IopAmdviHardware.CheckDevice = IopAmdviCheckDevice;
    IopAmdviHardware.SetDevice = IopAmdviSetDevice;
    IopAmdviHardware.Invalidate = IopAmdviInvalidate;
    DPRINT1("AMD-Vi: %lu remapping unit(s)\n", IopAmdviUnitCount);
    return &IopAmdviHardware;
}
