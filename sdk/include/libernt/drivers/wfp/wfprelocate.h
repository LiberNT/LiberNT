/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Encode WFP filter records and reconstruct them with the caller's pointer width
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

/* Filter encoding and decoding moved from fwpuclnt.c and device.c.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef _WFPRELOCATE_H_
#define _WFPRELOCATE_H_

/* Offsets are relative to Filter. Each result starts at an eight-byte boundary. */
typedef struct _WFP_FILTER_RESULT
{
    UINT64 Id;
    UINT64 EffectiveWeight;
    ULONG Size;
    ULONG Reserved;
    WFP_IOCTL_FILTER Filter;
} WFP_FILTER_RESULT, *PWFP_FILTER_RESULT;

C_ASSERT(sizeof(FWPM_FILTER0) % sizeof(UINT64) == 0);
C_ASSERT(FIELD_OFFSET(WFP_FILTER_RESULT, Filter) == 3 * sizeof(UINT64));
C_ASSERT(FIELD_OFFSET(WFP_IOCTL_FILTER, Conditions) % sizeof(UINT64) == 0);
C_ASSERT(sizeof(WFP_IOCTL_CONDITION) % sizeof(UINT64) == 0);

static __inline
BOOLEAN
WfpEncodeValue(
    _In_ const FWP_CONDITION_VALUE0 *Value,
    _Out_opt_ PWFP_IOCTL_VALUE Encoded,
    _In_opt_ PUCHAR Base,
    _In_ ULONG Capacity,
    _Inout_ PULONG Offset)
{
    const VOID *Data = NULL;
    ULONG Size = 0, Aligned;
    ULONG64 Number = 0;
    SIZE_T Characters;

    switch (Value->type)
    {
        case FWP_EMPTY:
            break;

        case FWP_UINT8:
            Number = Value->uint8;
            break;

        case FWP_UINT16:
            Number = Value->uint16;
            break;

        case FWP_UINT32:
            Number = Value->uint32;
            break;

        case FWP_INT8:
            Number = (UINT8)Value->int8;
            break;

        case FWP_INT16:
            Number = (UINT16)Value->int16;
            break;

        case FWP_INT32:
        case FWP_FLOAT:
            RtlCopyMemory(&Number, &Value->uint32, sizeof(UINT32));
            break;

        case FWP_INT64:
        case FWP_DOUBLE:
        case FWP_UINT64:
            if (Value->uint64 == NULL)
            {
                return FALSE;
            }
            RtlCopyMemory(&Number, Value->uint64, sizeof(Number));
            break;

        case FWP_BYTE_ARRAY16_TYPE:
            Data = Value->byteArray16;
            Size = sizeof(FWP_BYTE_ARRAY16);
            break;

        case FWP_BYTE_ARRAY6_TYPE:
            Data = Value->byteArray6;
            Size = sizeof(FWP_BYTE_ARRAY6);
            break;

        case FWP_BYTE_BLOB_TYPE:
        case FWP_SECURITY_DESCRIPTOR_TYPE:
        case FWP_TOKEN_ACCESS_INFORMATION_TYPE:
            if (Value->byteBlob == NULL)
            {
                return FALSE;
            }
            Data = Value->byteBlob->data;
            Size = Value->byteBlob->size;
            break;

        case FWP_SID:
            if (Value->sid == NULL || !RtlValidSid(Value->sid))
            {
                return FALSE;
            }
            Data = Value->sid;
            Size = RtlLengthSid(Value->sid);
            break;

        case FWP_UNICODE_STRING_TYPE:
            if (Value->unicodeString == NULL)
            {
                return FALSE;
            }
            Data = Value->unicodeString;
            Characters = wcslen(Value->unicodeString);
            if (Characters >= MAXULONG / sizeof(WCHAR))
                return FALSE;
            Size = (ULONG)(Characters + 1) * sizeof(WCHAR);
            break;

        case FWP_V4_ADDR_MASK:
            Data = Value->v4AddrMask;
            Size = sizeof(FWP_V4_ADDR_AND_MASK);
            break;

        case FWP_V6_ADDR_MASK:
            Data = Value->v6AddrMask;
            Size = sizeof(FWP_V6_ADDR_AND_MASK);
            break;

        default:
            return FALSE;
    }

    if (Size != 0 && Data == NULL)
    {
        return FALSE;
    }

    if (Size > MAXULONG - (sizeof(UINT64) - 1))
        return FALSE;
    Aligned = (Size + sizeof(UINT64) - 1) & ~(sizeof(UINT64) - 1);
    if (*Offset > Capacity || Aligned > Capacity - *Offset)
        return FALSE;

    if (Encoded != NULL)
    {
        Encoded->Type = Value->type;
        Encoded->Size = Size;
        Encoded->Offset = Size != 0 ? *Offset : 0;
        Encoded->Number = Number;
        if (Size != 0)
        {
            RtlCopyMemory(Base + *Offset, Data, Size);
        }
    }
    *Offset += Aligned;
    return TRUE;
}

static __inline
BOOLEAN
WfpEncodeCondition(
    _In_ const FWPM_FILTER_CONDITION0 *Condition,
    _Out_opt_ PWFP_IOCTL_CONDITION Encoded,
    _In_opt_ PUCHAR Base,
    _In_ ULONG Capacity,
    _Inout_ PULONG Offset)
{
    const FWP_RANGE0 *Range;

    if (Encoded != NULL)
    {
        RtlZeroMemory(Encoded, sizeof(*Encoded));
        Encoded->FieldKey = Condition->fieldKey;
        Encoded->MatchType = Condition->matchType;
    }

    if (Condition->conditionValue.type != FWP_RANGE_TYPE)
    {
        return WfpEncodeValue(&Condition->conditionValue, Encoded != NULL ? &Encoded->Value : NULL, Base, Capacity, Offset);
    }

    Range = Condition->conditionValue.rangeValue;
    if (Range == NULL || Range->valueHigh.type == FWP_EMPTY)
    {
        return FALSE;
    }
    return WfpEncodeValue((const FWP_CONDITION_VALUE0 *)&Range->valueLow,
                          Encoded != NULL ? &Encoded->Value : NULL,
                          Base,
                          Capacity,
                          Offset) &&
           WfpEncodeValue((const FWP_CONDITION_VALUE0 *)&Range->valueHigh,
                          Encoded != NULL ? &Encoded->High : NULL,
                          Base,
                          Capacity,
                          Offset);
}

static __inline
BOOLEAN
WfpEncodeFilter(
    _In_ const FWPM_FILTER0 *Filter,
    _Out_writes_bytes_opt_(Capacity) PWFP_IOCTL_FILTER Encoded,
    _In_ ULONG Capacity,
    _Out_ PULONG Length)
{
    FWP_CONDITION_VALUE0 Name = { FWP_EMPTY }, Description = { FWP_EMPTY }, ProviderData = { FWP_EMPTY };
    const ULONG Fixed = FIELD_OFFSET(WFP_IOCTL_FILTER, Conditions);
    ULONG Offset, Index;

    if (Capacity < Fixed || Filter->numFilterConditions > (Capacity - Fixed) / sizeof(WFP_IOCTL_CONDITION))
        return FALSE;
    Offset = Fixed + Filter->numFilterConditions * sizeof(WFP_IOCTL_CONDITION);
    if (Encoded)
    {
        RtlZeroMemory(Encoded, Capacity);
        Encoded->FilterKey = Filter->filterKey;
        Encoded->Flags = Filter->flags;
        if (Filter->providerKey)
        {
            Encoded->HasProvider = TRUE;
            Encoded->ProviderKey = *Filter->providerKey;
        }
        Encoded->LayerKey = Filter->layerKey;
        Encoded->SubLayerKey = Filter->subLayerKey;
        Encoded->ActionKey = Filter->action.calloutKey;
        Encoded->ActionType = Filter->action.type;
        Encoded->WeightType = Filter->weight.type;
        if (Filter->weight.type == FWP_UINT8)
            Encoded->Weight = Filter->weight.uint8;
        else if (Filter->weight.type == FWP_UINT64 && Filter->weight.uint64)
            Encoded->Weight = *Filter->weight.uint64;
        Encoded->RawContext = Filter->rawContext;
        Encoded->ConditionCount = Filter->numFilterConditions;
    }

    for (Index = 0; Index < Filter->numFilterConditions; Index++)
    {
        PWFP_IOCTL_CONDITION Condition = Encoded ? &Encoded->Conditions[Index] : NULL;

        if (!WfpEncodeCondition(&Filter->filterCondition[Index], Condition, (PUCHAR)Encoded, Capacity, &Offset))
            return FALSE;
    }
    if (Filter->displayData.name)
    {
        Name.type = FWP_UNICODE_STRING_TYPE;
        Name.unicodeString = Filter->displayData.name;
    }
    if (Filter->displayData.description)
    {
        Description.type = FWP_UNICODE_STRING_TYPE;
        Description.unicodeString = Filter->displayData.description;
    }
    if (Filter->providerData.size)
    {
        ProviderData.type = FWP_BYTE_BLOB_TYPE;
        ProviderData.byteBlob = (FWP_BYTE_BLOB *)&Filter->providerData;
    }
    if (!WfpEncodeValue(&Name, Encoded ? &Encoded->Name : NULL, (PUCHAR)Encoded, Capacity, &Offset) ||
        !WfpEncodeValue(&Description, Encoded ? &Encoded->Description : NULL, (PUCHAR)Encoded, Capacity, &Offset) ||
        !WfpEncodeValue(&ProviderData, Encoded ? &Encoded->ProviderData : NULL, (PUCHAR)Encoded, Capacity, &Offset))
        return FALSE;
    *Length = Offset;
    return TRUE;
}

typedef struct _WFP_SCRATCH
{
    UINT64 Number[2];
    FWP_BYTE_BLOB Blob[2];
    FWP_RANGE0 Range;
} WFP_SCRATCH, *PWFP_SCRATCH;

static __inline
NTSTATUS
WfpDecodeValue(
    _In_ PUCHAR Base,
    _In_ ULONG Length,
    _In_ const WFP_IOCTL_VALUE *Encoded,
    _Out_ FWP_CONDITION_VALUE0 *Value,
    _Out_ PUINT64 Number,
    _Out_ FWP_BYTE_BLOB *Blob)
{
    PUCHAR Data = NULL;
    PCWSTR Text;

    RtlZeroMemory(Value, sizeof(*Value));
    Value->type = Encoded->Type;
    switch (Encoded->Type)
    {
        case FWP_EMPTY:
            return STATUS_SUCCESS;

        case FWP_INT8:
        case FWP_UINT8:
            Value->uint8 = (UINT8)Encoded->Number;
            return STATUS_SUCCESS;

        case FWP_INT16:
        case FWP_UINT16:
            Value->uint16 = (UINT16)Encoded->Number;
            return STATUS_SUCCESS;

        case FWP_INT32:
        case FWP_FLOAT:
        case FWP_UINT32:
            Value->uint32 = (UINT32)Encoded->Number;
            return STATUS_SUCCESS;

        case FWP_INT64:
        case FWP_DOUBLE:
        case FWP_UINT64:
            *Number = Encoded->Number;
            Value->uint64 = Number;
            return STATUS_SUCCESS;

        default:
            break;
    }

    if (Encoded->Offset > Length || Encoded->Size > Length - Encoded->Offset ||
        (Encoded->Offset & (sizeof(UINT64) - 1)) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Data = Base + Encoded->Offset;

    switch (Encoded->Type)
    {
        case FWP_BYTE_ARRAY16_TYPE:
            if (Encoded->Size != sizeof(FWP_BYTE_ARRAY16))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Value->byteArray16 = (FWP_BYTE_ARRAY16 *)Data;
            return STATUS_SUCCESS;

        case FWP_BYTE_ARRAY6_TYPE:
            if (Encoded->Size != sizeof(FWP_BYTE_ARRAY6))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Value->byteArray6 = (FWP_BYTE_ARRAY6 *)Data;
            return STATUS_SUCCESS;

        case FWP_BYTE_BLOB_TYPE:
        case FWP_SECURITY_DESCRIPTOR_TYPE:
        case FWP_TOKEN_ACCESS_INFORMATION_TYPE:
            Blob->size = Encoded->Size;
            Blob->data = Data;
            Value->byteBlob = Blob;
            return STATUS_SUCCESS;

        case FWP_SID:
            if (Encoded->Size < RtlLengthRequiredSid(0) ||
                Encoded->Size < RtlLengthRequiredSid(((SID *)Data)->SubAuthorityCount) ||
                !RtlValidSid((PSID)Data))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Value->sid = (SID *)Data;
            return STATUS_SUCCESS;

        case FWP_UNICODE_STRING_TYPE:
            Text = (PCWSTR)Data;
            if (Encoded->Size < sizeof(WCHAR) || (Encoded->Size % sizeof(WCHAR)) != 0 ||
                Text[Encoded->Size / sizeof(WCHAR) - 1] != UNICODE_NULL)
            {
                return STATUS_INVALID_PARAMETER;
            }
            Value->unicodeString = (LPWSTR)Data;
            return STATUS_SUCCESS;

        case FWP_V4_ADDR_MASK:
            if (Encoded->Size != sizeof(FWP_V4_ADDR_AND_MASK))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Value->v4AddrMask = (FWP_V4_ADDR_AND_MASK *)Data;
            return STATUS_SUCCESS;

        case FWP_V6_ADDR_MASK:
            if (Encoded->Size != sizeof(FWP_V6_ADDR_AND_MASK))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Value->v6AddrMask = (FWP_V6_ADDR_AND_MASK *)Data;
            return STATUS_SUCCESS;

        default:
            return STATUS_FWP_TYPE_MISMATCH;
    }
}

static __inline
BOOLEAN
WfpFilterWorkspace(
    _In_reads_bytes_(Length) const WFP_IOCTL_FILTER *Encoded,
    _In_ ULONG Length,
    _Out_ PULONG Size)
{
    const ULONG Fixed = FIELD_OFFSET(WFP_IOCTL_FILTER, Conditions);
    const ULONG PerCondition = sizeof(FWPM_FILTER_CONDITION0) + sizeof(WFP_SCRATCH);

    if (Length < Fixed || Encoded->ConditionCount > (Length - Fixed) / sizeof(WFP_IOCTL_CONDITION) ||
        Encoded->ConditionCount > (MAXULONG - (sizeof(UINT64) - 1)) / PerCondition)
        return FALSE;
    *Size = (Encoded->ConditionCount * PerCondition + sizeof(UINT64) - 1) & ~(sizeof(UINT64) - 1);
    return TRUE;
}

static __inline
NTSTATUS
WfpDecodeFilter(
    _In_reads_bytes_(Length) PWFP_IOCTL_FILTER Encoded,
    _In_ ULONG Length,
    _Inout_opt_ FWPM_FILTER_CONDITION0 *Conditions,
    _Out_ FWPM_FILTER0 *Filter)
{
    PWFP_SCRATCH Scratch = NULL;
    FWP_CONDITION_VALUE0 Name = { FWP_EMPTY }, Description = { FWP_EMPTY }, ProviderData = { FWP_EMPTY };
    FWP_BYTE_BLOB Blob;
    UINT64 Number;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    if (Encoded->ConditionCount)
    {
        if (!Conditions)
            return STATUS_INVALID_PARAMETER;
        Scratch = (PWFP_SCRATCH)(((ULONG_PTR)(Conditions + Encoded->ConditionCount) + sizeof(UINT64) - 1) &
                                 ~(ULONG_PTR)(sizeof(UINT64) - 1));
    }
    for (Index = 0; NT_SUCCESS(Status) && Index < Encoded->ConditionCount; Index++)
    {
        Conditions[Index].fieldKey = Encoded->Conditions[Index].FieldKey;
        Conditions[Index].matchType = Encoded->Conditions[Index].MatchType;
        if (Encoded->Conditions[Index].High.Type == FWP_EMPTY)
        {
            Status = WfpDecodeValue((PUCHAR)Encoded,
                                    Length,
                                    &Encoded->Conditions[Index].Value,
                                    &Conditions[Index].conditionValue,
                                    &Scratch[Index].Number[0],
                                    &Scratch[Index].Blob[0]);
            continue;
        }

        Status = WfpDecodeValue((PUCHAR)Encoded,
                                Length,
                                &Encoded->Conditions[Index].Value,
                                (FWP_CONDITION_VALUE0 *)&Scratch[Index].Range.valueLow,
                                &Scratch[Index].Number[0],
                                &Scratch[Index].Blob[0]);
        if (NT_SUCCESS(Status))
        {
            Status = WfpDecodeValue((PUCHAR)Encoded,
                                    Length,
                                    &Encoded->Conditions[Index].High,
                                    (FWP_CONDITION_VALUE0 *)&Scratch[Index].Range.valueHigh,
                                    &Scratch[Index].Number[1],
                                    &Scratch[Index].Blob[1]);
        }
        Conditions[Index].conditionValue.type = FWP_RANGE_TYPE;
        Conditions[Index].conditionValue.rangeValue = &Scratch[Index].Range;
    }

    if (NT_SUCCESS(Status) &&
        ((Encoded->Name.Type != FWP_EMPTY && Encoded->Name.Type != FWP_UNICODE_STRING_TYPE) ||
         (Encoded->Description.Type != FWP_EMPTY && Encoded->Description.Type != FWP_UNICODE_STRING_TYPE) ||
         (Encoded->ProviderData.Type != FWP_EMPTY && Encoded->ProviderData.Type != FWP_BYTE_BLOB_TYPE)))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    if (NT_SUCCESS(Status))
    {
        Status = WfpDecodeValue((PUCHAR)Encoded, Length, &Encoded->Name, &Name, &Number, &Blob);
    }
    if (NT_SUCCESS(Status))
    {
        Status = WfpDecodeValue((PUCHAR)Encoded, Length, &Encoded->Description, &Description, &Number, &Blob);
    }
    if (NT_SUCCESS(Status))
    {
        Status = WfpDecodeValue((PUCHAR)Encoded, Length, &Encoded->ProviderData, &ProviderData, &Number, &Blob);
    }

    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(Filter, sizeof(*Filter));
        Filter->displayData.name = Name.type == FWP_UNICODE_STRING_TYPE ? Name.unicodeString : NULL;
        Filter->displayData.description = Description.type == FWP_UNICODE_STRING_TYPE ? Description.unicodeString : NULL;
        if (ProviderData.type == FWP_BYTE_BLOB_TYPE)
        {
            Filter->providerData = *ProviderData.byteBlob;
        }
        Filter->filterKey = Encoded->FilterKey;
        Filter->flags = Encoded->Flags;
        Filter->providerKey = Encoded->HasProvider ? &Encoded->ProviderKey : NULL;
        Filter->layerKey = Encoded->LayerKey;
        Filter->subLayerKey = Encoded->SubLayerKey;
        Filter->weight.type = Encoded->WeightType;
        if (Encoded->WeightType == FWP_UINT8)
        {
            Filter->weight.uint8 = (UINT8)Encoded->Weight;
        }
        else if (Encoded->WeightType == FWP_UINT64)
        {
            Filter->weight.uint64 = &Encoded->Weight;
        }
        Filter->numFilterConditions = Encoded->ConditionCount;
        Filter->filterCondition = Conditions;
        Filter->action.type = Encoded->ActionType;
        Filter->action.calloutKey = Encoded->ActionKey;
        Filter->rawContext = Encoded->RawContext;
    }
    return Status;
}

#endif
