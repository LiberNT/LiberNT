/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Decode PCI host bridge bus numbers and address windows from a device tree
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/fdtlib.h>

typedef struct _HALP_FDT_PCI_RANGES
{
    const UCHAR *Data;
    ULONG Length;
    ULONG ParentCells;
} HALP_FDT_PCI_RANGES;

typedef struct _HALP_FDT_PCI_WINDOW
{
    ULONG64 BusAddress;
    ULONG64 ParentAddress;
    ULONG64 Size;
    BOOLEAN Io;
    BOOLEAN Prefetchable;
} HALP_FDT_PCI_WINDOW;

static __inline BOOLEAN
HalpFdtOpenPciRanges(
    _In_ const FDT *Fdt,
    _In_ ULONG Node,
    _In_ ULONG Parent,
    _Out_ PULONG FirstBus,
    _Out_ PULONG LastBus,
    _Out_ HALP_FDT_PCI_RANGES *Ranges)
{
    ULONG Length, Unused;
    const UCHAR *Buses = FdtGetProperty(Fdt, Node, "bus-range", &Length);

    *FirstBus = 0;
    *LastBus = 255;
    if (Buses && Length == 2 * sizeof(ULONG))
    {
        *FirstBus = FdtReadBigEndian32(Buses);
        *LastBus = FdtReadBigEndian32(Buses + sizeof(ULONG));
    }
    if (*FirstBus > *LastBus || *LastBus > 255)
        return FALSE;

    FdtGetCellCounts(Fdt, Parent, &Ranges->ParentCells, &Unused);
    Ranges->Length = 0;
    Ranges->Data = FdtGetProperty(Fdt, Node, "ranges", &Ranges->Length);
    return TRUE;
}

static __inline BOOLEAN
HalpFdtNextPciWindow(
    _Inout_ HALP_FDT_PCI_RANGES *Ranges,
    _Out_ HALP_FDT_PCI_WINDOW *Window)
{
    ULONG Cells = Ranges->ParentCells;
    ULONG Stride, Flags, Space;

    if (!Ranges->Data || Cells < 1 || Cells > 2)
        return FALSE;
    Stride = (5 + Cells) * sizeof(ULONG);
    while (Ranges->Length >= Stride)
    {
        const UCHAR *Entry = Ranges->Data;

        Ranges->Data += Stride;
        Ranges->Length -= Stride;
        Flags = FdtReadBigEndian32(Entry);
        Space = (Flags >> 24) & 3;
        if (!Space || !FdtReadCells(Entry, Stride, 1, 2, &Window->BusAddress) ||
            !FdtReadCells(Entry, Stride, 3, Cells, &Window->ParentAddress) ||
            !FdtReadCells(Entry, Stride, 3 + Cells, 2, &Window->Size) || !Window->Size)
            continue;
        Window->Io = Space == 1;
        Window->Prefetchable = (Flags & 0x40000000) != 0;
        return TRUE;
    }
    return FALSE;
}
