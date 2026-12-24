/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bounded transport port allocation and cross-family exclusion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ports.h>

C_ASSERT(sizeof(ULONG) * 8 == 32);

NTSTATUS
PortsStartup(PPORT_SET Set, UINT First, UINT Count)
{
    ASSERT(Set != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    RtlZeroMemory(Set, sizeof(*Set));
    if (!First || First > MAXUSHORT || !Count || Count > MAXUSHORT + 1U - First)
        return STATUS_INVALID_PARAMETER;

    Set->First = First;
    Set->Last = First + Count - 1;
    Set->Next = First;
    KeInitializeSpinLock(&Set->Lock);
    Set->Bits = ExAllocatePoolZero(NonPagedPool, (Set->Last / 32 + 1) * sizeof(ULONG), PORT_SET_TAG);
    return Set->Bits ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

VOID
PortsShutdown(PPORT_SET Set)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Set->Bits)
        ExFreePoolWithTag(Set->Bits, PORT_SET_TAG);
    Set->Bits = NULL;
}

static ULONG
ReserveRange(PPORT_SET Set, PPORT_SET Other, ULONG Low, ULONG High)
{
    ULONG Index, Free, Value;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Low >= Set->First);
    ASSERT(High <= Set->Last);
    for (Index = Low / 32; Index <= High / 32; ++Index)
    {
        Free = ~Set->Bits[Index];
        if (Other && Index <= Other->Last / 32)
            Free &= ~Other->Bits[Index];
        if (Index == Low / 32)
            Free &= MAXULONG << (Low % 32);
        if (Index == High / 32)
            Free &= MAXULONG >> (31 - High % 32);
        if (!Free)
            continue;

        Value = Index * 32 + RtlFindLeastSignificantBit(Free);
        ASSERT(Value >= Low);
        ASSERT(Value <= High);
        Set->Bits[Index] |= 1U << (Value % 32);
        return Value;
    }
    return MAXULONG;
}

ULONG
AllocatePortFromRangeExcluding(PPORT_SET Set, ULONG Low, ULONG High, PPORT_SET Other)
{
    PPORT_SET First = Set, Second = Other;
    ULONG Start, Value;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    Low = max(Low, Set->First);
    High = min(High, Set->Last);
    if (High < Low || !Set->Bits || (Other && !Other->Bits))
        return MAXULONG;

    if (Other == Set)
        Second = NULL;
    else if (Other && (ULONG_PTR)Other < (ULONG_PTR)Set)
    {
        First = Other;
        Second = Set;
    }
    KeAcquireSpinLock(&First->Lock, &Irql);
    if (Second)
        KeAcquireSpinLockAtDpcLevel(&Second->Lock);
    Start = (Set->Next >= Low && Set->Next <= High) ? Set->Next : Low;
    Value = ReserveRange(Set, Other, Start, High);
    if (Value == MAXULONG && Start > Low)
        Value = ReserveRange(Set, Other, Low, Start - 1);
    if (Value != MAXULONG && Low != High)
        Set->Next = Value == High ? Low : Value + 1;
    if (Second)
        KeReleaseSpinLockFromDpcLevel(&Second->Lock);
    KeReleaseSpinLock(&First->Lock, Irql);
    return Value == MAXULONG ? MAXULONG : WH2N((USHORT)Value);
}

ULONG
AllocatePortFromRange(PPORT_SET Set, ULONG Low, ULONG High)
{
    return AllocatePortFromRangeExcluding(Set, Low, High, NULL);
}

ULONG
AllocateAnyPort(PPORT_SET Set)
{
    return AllocatePortFromRange(Set, Set->First, Set->Last);
}

BOOLEAN
AllocatePort(PPORT_SET Set, ULONG Port)
{
    ULONG Value = WN2H((USHORT)Port);
    return Port <= MAXUSHORT && AllocatePortFromRange(Set, Value, Value) != MAXULONG;
}

VOID
DeallocatePort(PPORT_SET Set, ULONG Port)
{
    ULONG Value = WN2H((USHORT)Port);
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Port > MAXUSHORT || Value < Set->First || Value > Set->Last || !Set->Bits)
        return;
    KeAcquireSpinLock(&Set->Lock, &Irql);
    Set->Bits[Value / 32] &= ~(1U << (Value % 32));
    KeReleaseSpinLock(&Set->Lock, Irql);
}
