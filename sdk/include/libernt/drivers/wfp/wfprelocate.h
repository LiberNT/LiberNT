/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Relocation of filter copies passed between fwpuclnt.dll and the WFP filter engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _WFPRELOCATE_H_
#define _WFPRELOCATE_H_

#define WFP_RELOCATE_VIEW(View, OldBase, Pointer) ((PVOID)((View) + ((ULONG_PTR)(Pointer) - (OldBase))))
#define WFP_RELOCATE_MOVE(OldBase, NewBase, Pointer) ((PVOID)((ULONG_PTR)(Pointer) - (OldBase) + (NewBase)))

static __inline
VOID
WfpRelocateValue(
    _In_ FWP_DATA_TYPE Type,
    _Inout_ PVOID *Slot,
    _In_ PUCHAR View,
    _In_ ULONG_PTR OldBase,
    _In_ ULONG_PTR NewBase)
{
    FWP_BYTE_BLOB *Blob;
    FWP_RANGE0 *Range;

    if (*Slot == NULL)
    {
        return;
    }

    switch (Type)
    {
        case FWP_UINT64:
        case FWP_INT64:
        case FWP_DOUBLE:
        case FWP_BYTE_ARRAY16_TYPE:
        case FWP_BYTE_ARRAY6_TYPE:
        case FWP_SID:
        case FWP_UNICODE_STRING_TYPE:
        case FWP_V4_ADDR_MASK:
        case FWP_V6_ADDR_MASK:
            break;

        case FWP_BYTE_BLOB_TYPE:
        case FWP_SECURITY_DESCRIPTOR_TYPE:
        case FWP_TOKEN_ACCESS_INFORMATION_TYPE:
            Blob = WFP_RELOCATE_VIEW(View, OldBase, *Slot);
            if (Blob->data != NULL)
            {
                Blob->data = WFP_RELOCATE_MOVE(OldBase, NewBase, Blob->data);
            }
            break;

        case FWP_RANGE_TYPE:
            Range = WFP_RELOCATE_VIEW(View, OldBase, *Slot);
            WfpRelocateValue(Range->valueLow.type, (PVOID *)&Range->valueLow.uint64, View, OldBase, NewBase);
            WfpRelocateValue(Range->valueHigh.type, (PVOID *)&Range->valueHigh.uint64, View, OldBase, NewBase);
            break;

        default:
            return;
    }
    *Slot = WFP_RELOCATE_MOVE(OldBase, NewBase, *Slot);
}

static __inline
VOID
WfpRelocateFilter(
    _Inout_ FWPM_FILTER0 *Filter,
    _In_ PUCHAR View,
    _In_ ULONG_PTR OldBase,
    _In_ ULONG_PTR NewBase)
{
    FWPM_FILTER_CONDITION0 *Conditions;
    UINT32 Index;

    if (Filter->displayData.name != NULL)
    {
        Filter->displayData.name = WFP_RELOCATE_MOVE(OldBase, NewBase, Filter->displayData.name);
    }
    if (Filter->displayData.description != NULL)
    {
        Filter->displayData.description = WFP_RELOCATE_MOVE(OldBase, NewBase, Filter->displayData.description);
    }
    if (Filter->providerKey != NULL)
    {
        Filter->providerKey = WFP_RELOCATE_MOVE(OldBase, NewBase, Filter->providerKey);
    }
    if (Filter->providerData.data != NULL)
    {
        Filter->providerData.data = WFP_RELOCATE_MOVE(OldBase, NewBase, Filter->providerData.data);
    }
    if (Filter->weight.type == FWP_UINT64)
    {
        WfpRelocateValue(FWP_UINT64, (PVOID *)&Filter->weight.uint64, View, OldBase, NewBase);
    }
    if (Filter->effectiveWeight.type == FWP_UINT64)
    {
        WfpRelocateValue(FWP_UINT64, (PVOID *)&Filter->effectiveWeight.uint64, View, OldBase, NewBase);
    }
    if (Filter->filterCondition != NULL)
    {
        Conditions = WFP_RELOCATE_VIEW(View, OldBase, Filter->filterCondition);
        for (Index = 0; Index < Filter->numFilterConditions; Index++)
        {
            WfpRelocateValue(Conditions[Index].conditionValue.type,
                             (PVOID *)&Conditions[Index].conditionValue.uint64,
                             View,
                             OldBase,
                             NewBase);
        }
        Filter->filterCondition = WFP_RELOCATE_MOVE(OldBase, NewBase, Filter->filterCondition);
    }
}

#endif
