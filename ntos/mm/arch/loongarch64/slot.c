/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Access aligned LoongArch64 page table slots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mienv.h>
#include "archdef.h"

MI_PTE
MiArchPteRead(PMI_PTE Slot)
{
    MI_ASSERT(Slot != NULL);
    MI_ASSERT(!((ULONG_PTR)Slot & (sizeof(*Slot) - 1)));
    return __atomic_load_n(Slot, __ATOMIC_ACQUIRE);
}

VOID
MiArchPteWrite(PMI_PTE Slot, MI_PTE Value)
{
    MI_ASSERT(Slot != NULL);
    MI_ASSERT(!((ULONG_PTR)Slot & (sizeof(*Slot) - 1)));
    __atomic_store_n(Slot, Value, __ATOMIC_RELEASE);
    if (Value & MI_LA_VALID)
        MiArchTlbInvalidateAll(TRUE);
}

VOID
MiArchPteReplaceTable(PMI_PTE Slot, MI_PTE Value)
{
    MI_ASSERT(!Value || MiArchPteIsValid(Value));
    MI_ASSERT(!MiArchPteIsLeafDescriptor(Value));
    MiArchPteWrite(Slot, Value);
}

BOOLEAN
MiArchPteCompareExchange(PMI_PTE Slot, MI_PTE Expected, MI_PTE Value)
{
    MI_ASSERT(Slot != NULL);
    MI_ASSERT(!((ULONG_PTR)Slot & (sizeof(*Slot) - 1)));
    if (!__atomic_compare_exchange_n(Slot, &Expected, Value, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return FALSE;
    if ((Value & MI_LA_VALID) && !(Expected & MI_LA_VALID))
        MiArchTlbInvalidateAll(TRUE);
    return TRUE;
}
