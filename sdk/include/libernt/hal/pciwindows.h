/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Address translation for the lifetime of a registered PCI root
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _HALP_PCI_MAP
{
    struct _HALP_PCI_MAP *Next;
    ULONG Segment, FirstBus, LastBus, Count;
    HAL_ACPI_PCI_WINDOW Windows[ANYSIZE_ARRAY];
} HALP_PCI_MAP;

static PVOID volatile HalpPciMaps;

static HALP_PCI_MAP *
HalpCopyPciWindows(const HAL_ACPI_PCI_ROOT_INFO *Info)
{
    HALP_PCI_MAP *Map;
    SIZE_T Size;
    ULONG I;

    ASSERT(Info != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Info->WindowCount)
        return NULL;
    if (!Info->Windows || Info->WindowCount > (MAXULONG - sizeof(*Map)) / sizeof(*Info->Windows))
        return NULL;
    for (I = 0; I < Info->WindowCount; ++I)
    {
        const HAL_ACPI_PCI_WINDOW *Window = &Info->Windows[I];

        if (Window->Limit < Window->Base || Window->Translation > MAXULONGLONG - Window->Limit)
            return NULL;
    }
    Size = Info->WindowCount * sizeof(*Info->Windows);
    Map = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(HALP_PCI_MAP, Windows) + Size, 'wPcH');
    if (!Map)
        return NULL;
    Map->Segment = Info->Segment;
    Map->FirstBus = Info->BusRangePresent ? Info->BusStart : Info->Bus;
    Map->LastBus = Info->BusRangePresent ? Info->BusEnd : Info->Bus;
    Map->Count = Info->WindowCount;
    RtlCopyMemory(Map->Windows, Info->Windows, Size);
    return Map;
}

static BOOLEAN
HalpPublishPciWindows(HALP_PCI_MAP *Map)
{
    HALP_PCI_MAP *Head, *Entry;

    ASSERT(Map != NULL);
    ASSERT(Map->Count != 0);
    do
    {
        Head = ReadPointerAcquire(&HalpPciMaps);
        for (Entry = Head; Entry; Entry = Entry->Next)
        {
            if (Entry->Segment == Map->Segment && Entry->FirstBus == Map->FirstBus && Entry->LastBus == Map->LastBus)
                return FALSE;
        }
        Map->Next = Head;
    } while (InterlockedCompareExchangePointer(&HalpPciMaps, Map, Head) != Head);
    return TRUE;
}

static BOOLEAN
HalpMapPciAddress(ULONG Number, PHYSICAL_ADDRESS Address, PULONG Space, PPHYSICAL_ADDRESS Cpu, BOOLEAN MemoryMappedIo)
{
    const HALP_PCI_MAP *Head, *Map;
    ULONG Segment = Number >> 8, Bus = (UCHAR)Number, I;
    BOOLEAN Exact = Segment != 0;

    if (!Cpu || (Space && *Space > 1))
        return FALSE;
    Head = ReadPointerAcquire(&HalpPciMaps);
    /* A bare bus number also reaches a bus that only another segment has */
    for (Map = Head; Map && !Exact; Map = Map->Next)
        Exact = !Map->Segment && Bus >= Map->FirstBus && Bus <= Map->LastBus;
    for (Map = Head; Map; Map = Map->Next)
    {
        if ((Exact && Segment != Map->Segment) || Bus < Map->FirstBus || Bus > Map->LastBus)
            continue;
        for (I = 0; I < Map->Count; ++I)
        {
            const HAL_ACPI_PCI_WINDOW *Window = &Map->Windows[I];

            if (Window->Io == (Space && *Space == 1) && (ULONGLONG)Address.QuadPart >= Window->Base &&
                (ULONGLONG)Address.QuadPart <= Window->Limit)
            {
                ASSERT(Window->Translation <= MAXULONGLONG - Window->Limit);
                Cpu->QuadPart = (LONGLONG)((ULONGLONG)Address.QuadPart + Window->Translation);
                if (Window->Io && (Window->TypeTranslation || (MemoryMappedIo && Window->Translation)))
                    *Space = 0;
                return TRUE;
            }
        }
    }
    return FALSE;
}
