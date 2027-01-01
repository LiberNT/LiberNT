/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     64-bit lengths in memory and port resource descriptors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

typedef struct _RTLP_LENGTH_FORM
{
    ULONGLONG Maximum;
    USHORT Flag;
    UCHAR Type;
    UCHAR Shift;
} RTLP_LENGTH_FORM;

static const RTLP_LENGTH_FORM RtlpLengthForms[] =
{
    { MAXULONG,                           0,                           CmResourceTypeMemory,      0 },
    { CM_RESOURCE_MEMORY_LARGE_40_MAXLEN, CM_RESOURCE_MEMORY_LARGE_40, CmResourceTypeMemoryLarge, 8 },
    { CM_RESOURCE_MEMORY_LARGE_48_MAXLEN, CM_RESOURCE_MEMORY_LARGE_48, CmResourceTypeMemoryLarge, 16 },
    { CM_RESOURCE_MEMORY_LARGE_64_MAXLEN, CM_RESOURCE_MEMORY_LARGE_64, CmResourceTypeMemoryLarge, 32 },
};

static const RTLP_LENGTH_FORM *
RtlpSmallestLengthForm(
    _In_ ULONGLONG Length)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(RtlpLengthForms); ++Index)
    {
        if (Length <= RtlpLengthForms[Index].Maximum)
            return &RtlpLengthForms[Index];
    }

    return NULL;
}

static BOOLEAN
RtlpFitsLengthForm(
    _In_ const RTLP_LENGTH_FORM *Form,
    _In_ ULONGLONG Value)
{
    return Value <= Form->Maximum && !(Value & ((1ULL << Form->Shift) - 1));
}

/* The size flags of a memory descriptor count for every type but the two that hold a plain length. */
static ULONGLONG
RtlpExpandLength(
    _In_ UCHAR Type,
    _In_ USHORT Flags,
    _In_ ULONG Value)
{
    ULONG Index;

    if (Type == CmResourceTypePort || Type == CmResourceTypeMemory)
        return Value;

    for (Index = 1; Index < RTL_NUMBER_OF(RtlpLengthForms); ++Index)
    {
        if (Flags & RtlpLengthForms[Index].Flag)
            return (ULONGLONG)Value << RtlpLengthForms[Index].Shift;
    }

    return 0;
}

NTSTATUS
NTAPI
RtlFindClosestEncodableLength(
    _In_ ULONGLONG SourceLength,
    _Out_ PULONGLONG TargetLength)
{
    const RTLP_LENGTH_FORM *Form = RtlpSmallestLengthForm(SourceLength);
    ULONGLONG Unit;

    if (!Form)
    {
        *TargetLength = 0;
        return STATUS_UNSUCCESSFUL;
    }

    Unit = 1ULL << Form->Shift;
    *TargetLength = (SourceLength + Unit - 1) & ~(Unit - 1);
    ASSERT(*TargetLength >= SourceLength);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCmEncodeMemIoResource(
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
    _In_ UCHAR Type,
    _In_ ULONGLONG Length,
    _In_ ULONGLONG Start)
{
    const RTLP_LENGTH_FORM *Form;

    if (Type == CmResourceTypePort)
    {
        if (Length > MAXULONG)
            return STATUS_INVALID_PARAMETER;

        Descriptor->Type = Type;
        Descriptor->u.Port.Length = (ULONG)Length;
        Descriptor->u.Port.Start.QuadPart = Start;
        return STATUS_SUCCESS;
    }

    if (Type != CmResourceTypeMemory && Type != CmResourceTypeMemoryLarge)
        return STATUS_INVALID_PARAMETER;

    Descriptor->Flags &= ~CM_RESOURCE_MEMORY_LARGE;
    Descriptor->u.Memory.Start.QuadPart = Start;

    Form = RtlpSmallestLengthForm(Length);
    if (!Form || !RtlpFitsLengthForm(Form, Length))
        return STATUS_UNSUCCESSFUL;

    Descriptor->Type = Form->Type;
    Descriptor->Flags |= Form->Flag;
    Descriptor->u.Memory.Length = (ULONG)(Length >> Form->Shift);
    return STATUS_SUCCESS;
}

ULONGLONG
NTAPI
RtlCmDecodeMemIoResource(
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
    _Out_opt_ PULONGLONG Start)
{
    if (Start)
        *Start = Descriptor->u.Memory.Start.QuadPart;

    return RtlpExpandLength(Descriptor->Type, Descriptor->Flags, Descriptor->u.Memory.Length);
}

NTSTATUS
NTAPI
RtlIoEncodeMemIoResource(
    _In_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _In_ UCHAR Type,
    _In_ ULONGLONG Length,
    _In_ ULONGLONG Alignment,
    _In_ ULONGLONG MinimumAddress,
    _In_ ULONGLONG MaximumAddress)
{
    const RTLP_LENGTH_FORM *Form;
    ULONG Shift;

    if (Type == CmResourceTypePort)
    {
        if (Length > MAXULONG || Alignment > MAXULONG)
            return STATUS_INVALID_PARAMETER;

        Descriptor->Type = Type;
        Descriptor->u.Port.Length = (ULONG)Length;
        Descriptor->u.Port.Alignment = (ULONG)Alignment;
        Descriptor->u.Port.MinimumAddress.QuadPart = MinimumAddress;
        Descriptor->u.Port.MaximumAddress.QuadPart = MaximumAddress;
        return STATUS_SUCCESS;
    }

    if (Type != CmResourceTypeMemory && Type != CmResourceTypeMemoryLarge)
        return STATUS_INVALID_PARAMETER;

    Descriptor->Flags &= ~CM_RESOURCE_MEMORY_LARGE;
    Descriptor->u.Memory.MinimumAddress.QuadPart = MinimumAddress;
    Descriptor->u.Memory.MaximumAddress.QuadPart = MaximumAddress;

    /* A large alignment turns a plain length into the first scaled form and never into a later one. */
    Form = RtlpSmallestLengthForm(Length <= MAXULONG && Alignment > MAXULONG ? (ULONGLONG)MAXULONG + 1 : Length);
    if (!Form || !RtlpFitsLengthForm(Form, Length) || Alignment > Form->Maximum)
        return STATUS_UNSUCCESSFUL;

    for (Shift = Form->Shift; Shift && !(Alignment & 1); --Shift)
        Alignment >>= 1;
    if (Alignment > MAXULONG)
        return STATUS_UNSUCCESSFUL;

    Descriptor->Type = Form->Type;
    Descriptor->Flags |= Form->Flag;
    Descriptor->u.Memory.Length = (ULONG)(Length >> Form->Shift);
    Descriptor->u.Memory.Alignment = (ULONG)Alignment;
    return STATUS_SUCCESS;
}

ULONGLONG
NTAPI
RtlIoDecodeMemIoResource(
    _In_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _Out_opt_ PULONGLONG Alignment,
    _Out_opt_ PULONGLONG MinimumAddress,
    _Out_opt_ PULONGLONG MaximumAddress)
{
    if (Alignment)
        *Alignment = RtlpExpandLength(Descriptor->Type, Descriptor->Flags, Descriptor->u.Memory.Alignment);
    if (MinimumAddress)
        *MinimumAddress = Descriptor->u.Memory.MinimumAddress.QuadPart;
    if (MaximumAddress)
        *MaximumAddress = Descriptor->u.Memory.MaximumAddress.QuadPart;

    return RtlpExpandLength(Descriptor->Type, Descriptor->Flags, Descriptor->u.Memory.Length);
}
