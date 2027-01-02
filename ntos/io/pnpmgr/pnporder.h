/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Search decoding windows in the order specified by the resource arbiters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _IOP_WINDOW_ORDER
{
    PIO_RESOURCE_REQUIREMENTS_LIST Allocation;
    PIO_RESOURCE_REQUIREMENTS_LIST Reserved;
} IOP_WINDOW_ORDER;

extern PVOID IopWindowOrders[2];

static inline BOOLEAN
IopValidWindowOrder(const IO_RESOURCE_REQUIREMENTS_LIST *Value, ULONG Size)
{
    ULONG Header = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors);
    const IO_RESOURCE_LIST *List;

    if (!Value || Size < Header || Value->ListSize != Size || Value->AlternativeLists != 1)
        return FALSE;
    List = Value->List;
    if (List->Version != 1 || List->Revision != 1 || !List->Count ||
        (Size - Header) % sizeof(IO_RESOURCE_DESCRIPTOR) || List->Count != (Size - Header) / sizeof(IO_RESOURCE_DESCRIPTOR))
        return FALSE;
    for (ULONG I = 0; I < List->Count; ++I)
    {
        const IO_RESOURCE_DESCRIPTOR *Item = &List->Descriptors[I];

        if (Item->Type == CmResourceTypeInterrupt || Item->Type == CmResourceTypeDma || Item->Type == CmResourceTypeBusNumber)
            continue;
        if ((Item->Type != CmResourceTypeMemory && Item->Type != CmResourceTypePort) ||
            (ULONGLONG)Item->u.Generic.MinimumAddress.QuadPart > (ULONGLONG)Item->u.Generic.MaximumAddress.QuadPart)
            return FALSE;
    }
    return TRUE;
}

static inline BOOLEAN
IopNextWindowRange(const IO_RESOURCE_LIST *Reserved, UCHAR Type, ULONGLONG Minimum, PULONGLONG Maximum,
                   PULONGLONG First, PULONGLONG Last)
{
    ASSERT(Reserved != NULL);
    ASSERT(Type == CmResourceTypeMemory || Type == CmResourceTypePort);
    while (Minimum <= *Maximum)
    {
        ULONGLONG Low = Minimum, High = *Maximum;

        for (ULONG I = 0; I < Reserved->Count; ++I)
        {
            const IO_RESOURCE_DESCRIPTOR *Item = &Reserved->Descriptors[I];
            ULONGLONG Base, End;

            if (Item->Type != Type)
                continue;
            Base = (ULONGLONG)Item->u.Generic.MinimumAddress.QuadPart;
            End = (ULONGLONG)Item->u.Generic.MaximumAddress.QuadPart;
            ASSERT(Base <= End);
            if (Base > High || End < Low)
                continue;
            if (End >= High)
            {
                if (Base <= Minimum)
                    return FALSE;
                High = Base - 1;
                break;
            }
            Low = End + 1;
        }
        if (High == *Maximum)
        {
            *First = Low;
            *Last = High;
            ASSERT(Low <= High);
            return TRUE;
        }
        *Maximum = High;
    }
    return FALSE;
}

typedef struct _IOP_WINDOW_SEARCH
{
    ULONG Index;
    ULONGLONG Ceiling;
    BOOLEAN Ordered;
} IOP_WINDOW_SEARCH;

static inline BOOLEAN
IopNextOrderedRange(IOP_WINDOW_SEARCH *Search, const IOP_WINDOW_ORDER *Order, const IO_RESOURCE_DESCRIPTOR *Requirement,
                    PIO_RESOURCE_DESCRIPTOR Range)
{
    const IO_RESOURCE_LIST *List = Order->Allocation->List;
    UCHAR Type = Requirement->Type == CmResourceTypePort ? CmResourceTypePort : CmResourceTypeMemory;

    for (; Search->Index <= List->Count; ++Search->Index, Search->Ceiling = MAXULONGLONG)
    {
        ULONGLONG Minimum = (ULONGLONG)Requirement->u.Generic.MinimumAddress.QuadPart;
        ULONGLONG Maximum = min(Search->Ceiling, (ULONGLONG)Requirement->u.Generic.MaximumAddress.QuadPart);
        ULONGLONG First, Last;

        if (Search->Index < List->Count)
        {
            const IO_RESOURCE_DESCRIPTOR *Item = &List->Descriptors[Search->Index];

            if (Item->Type != Type)
                continue;
            Search->Ordered = TRUE;
            Minimum = max(Minimum, (ULONGLONG)Item->u.Generic.MinimumAddress.QuadPart);
            Maximum = min(Maximum, (ULONGLONG)Item->u.Generic.MaximumAddress.QuadPart);
        }
        /* Try unlisted space before falling back to reserved addresses. */
        else if (!Search->Ordered)
            return FALSE;

        if (!IopNextWindowRange(Order->Reserved->List, Type, Minimum, &Maximum, &First, &Last))
            continue;

        *Range = *Requirement;
        Range->u.Generic.MinimumAddress.QuadPart = (LONGLONG)First;
        Range->u.Generic.MaximumAddress.QuadPart = (LONGLONG)Last;
        if (First == Minimum)
        {
            ++Search->Index;
            Search->Ceiling = MAXULONGLONG;
        }
        else
            Search->Ceiling = First - 1;
        return TRUE;
    }
    return FALSE;
}

static inline BOOLEAN
IopCanOmitPort(PDEVICE_NODE Node, const IO_RESOURCE_LIST *List, ULONG Index)
{
    const IO_RESOURCE_DESCRIPTOR *Request;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Window;
    ULONG Count;

    ASSERT(Index < List->Count);
    Request = &List->Descriptors[Index];
    if (!Node || Request->Type != CmResourceTypePort || !(Request->Flags & CM_RESOURCE_PORT_BAR) ||
        Request->u.Port.MinimumAddress.QuadPart != 0 || Index + 1 >= List->Count || Request[1].Type != CmResourceTypeDevicePrivate)
        return FALSE;
    for (ULONG I = 0; I < List->Count; ++I)
    {
        const IO_RESOURCE_DESCRIPTOR *Item = &List->Descriptors[I];

        if ((Item->Type == CmResourceTypeMemory || Item->Type == CmResourceTypeMemoryLarge) &&
            (Item->Flags & CM_RESOURCE_MEMORY_BAR))
        {
            /* TODO: Rebalance an already started bridge when a newly plugged card needs its closed I/O window. */
            return IopResDbGetDecodingWindows(Node, CmResourceTypePort, &Window, 1, &Count) && !Count;
        }
    }
    return FALSE;
}
