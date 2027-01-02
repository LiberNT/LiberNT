/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Assignment of PCI bridge window and interrupt placeholders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static BOOLEAN
IopEmptyPciWindow(const IO_RESOURCE_DESCRIPTOR *Request)
{
    if (Request->Type == CmResourceTypePort)
        return (Request->Flags & CM_RESOURCE_PORT_WINDOW_DECODE) && !Request->u.Port.Length;
    return (Request->Type == CmResourceTypeMemory || Request->Type == CmResourceTypeMemoryLarge) &&
           (Request->Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE) && !Request->u.Memory.Length;
}

static BOOLEAN
IopHasEmptyPciWindow(INTERFACE_TYPE Bus, const IO_RESOURCE_LIST *List, ULONG First, ULONG End)
{
    ASSERT(First < End);
    ASSERT(End <= List->Count);
    if (Bus == PCIBus)
    {
        for (ULONG I = First; I < End; ++I)
            if (IopEmptyPciWindow(&List->Descriptors[I]))
                return TRUE;
    }
    return FALSE;
}

static BOOLEAN
IopNullPciInterrupt(const IO_RESOURCE_DESCRIPTOR *Request)
{
    return Request->Type == CmResourceTypeNull && Request->ShareDisposition == CmResourceShareShared && !Request->Flags;
}

static BOOLEAN
IopAssignPciPlaceholder(const IO_RESOURCE_DESCRIPTOR *Request, PCM_PARTIAL_RESOURCE_DESCRIPTOR Item)
{
    BOOLEAN Interrupt = IopNullPciInterrupt(Request);

    if (!Interrupt && !IopEmptyPciWindow(Request))
        return FALSE;
    RtlZeroMemory(Item, sizeof(*Item));
    Item->Type = CmResourceTypeNull;
    Item->ShareDisposition = Request->ShareDisposition;
    Item->Flags = Request->Flags;
    if (Interrupt)
    {
        Item->u.Interrupt.Level = Request->u.Interrupt.MinimumVector;
        Item->u.Interrupt.Vector = Request->u.Interrupt.MaximumVector;
    }
    return TRUE;
}

static VOID
IopPreferNullPciInterrupt(PIO_RESOURCE_REQUIREMENTS_LIST Requirements)
{
    ULONG Header = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors);
    PIO_RESOURCE_DESCRIPTOR Last;
    ULONG Count;

    if (!Requirements || Requirements->ListSize < Header || Requirements->InterfaceType != PCIBus || Requirements->AlternativeLists != 1)
        return;
    Count = Requirements->List->Count;
    if (!Count || Count > (Requirements->ListSize - Header) / sizeof(*Last))
        return;
    Last = &Requirements->List->Descriptors[Count - 1];
    if (IopNullPciInterrupt(Last) && !Last->Option && !Last->u.Interrupt.MinimumVector && Last->u.Interrupt.MaximumVector == MAXULONG)
        Last->Option = IO_RESOURCE_PREFERRED;
}
