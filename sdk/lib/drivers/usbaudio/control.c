/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls of feature units as the nodes of a filter have them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <windef.h>
#include <ks.h>
#include <usbaudio/usbaudio.h>

static const GUID GeneralTypes = { STATIC_KSPROPTYPESETID_General };

#define CONTROL(Selector) (1UL << ((Selector) - 1))

/* The lowest volume of a device means silence, and so does the lowest one of Windows */
#define DEVICE_SILENCE (-32768)
#define SILENCE ((LONG)0x80000000)

ULONG
UaCountChannels(
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector)
{
    ULONG i, Count = 1;

    for (i = 1; i <= Entity->Channels; i++)
    {
        if (Entity->Controls[i] & CONTROL(Selector))
            Count = i;
    }
    return Count;
}

/* The channel of the device for one of the filter; zero is the control for all channels */
static
NTSTATUS
MapChannel(
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _Out_ PUCHAR Mapped)
{
    *Mapped = 0;
    if (Channel == UA_ALL_CHANNELS)
        Channel = 0;
    if (Channel < 0 || (ULONG)Channel >= UaCountChannels(Entity, Selector))
        return STATUS_INVALID_PARAMETER;
    if ((ULONG)Channel < Entity->Channels && (Entity->Controls[Channel + 1] & CONTROL(Selector)))
        *Mapped = (UCHAR)(Channel + 1);
    else if (!(Entity->Controls[0] & CONTROL(Selector)))
        return STATUS_NOT_FOUND;
    return STATUS_SUCCESS;
}

NTSTATUS
UaGetFeature(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _In_ ULONG Size,
    _Out_ PLONG Value)
{
    NTSTATUS Status;
    UCHAR Mapped;

    *Value = 0;
    Status = MapChannel(Entity, Selector, Channel, &Mapped);
    return NT_SUCCESS(Status) ? UaGetControl(Device, Entity->Id, Selector, Mapped, Size, Value) : Status;
}

NTSTATUS
UaSetFeature(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _In_ ULONG Size,
    _In_ LONG Value)
{
    const LONG Count = Channel == UA_ALL_CHANNELS ? (LONG)UaCountChannels(Entity, Selector) : 1, First = Channel == UA_ALL_CHANNELS ? 0 : Channel;
    NTSTATUS Status = STATUS_SUCCESS;
    UCHAR Mapped;
    LONG i;

    if (Entity->ReadOnlyControls & CONTROL(Selector))
        return STATUS_INVALID_DEVICE_REQUEST;
    for (i = 0; i < Count && NT_SUCCESS(Status); i++)
    {
        Status = MapChannel(Entity, Selector, First + i, &Mapped);
        if (NT_SUCCESS(Status))
            Status = UaSetControl(Device, Entity->Id, Selector, Mapped, Size, Value);
    }
    return Status;
}

/* A volume has two bytes with 8 digits behind the point, a tone one byte with 2 digits */
static
ULONG
LevelSize(
    _In_ UCHAR Selector)
{
    return Selector == UA_FEATURE_VOLUME ? 2 : 1;
}

static
LONG
LevelUnit(
    _In_ UCHAR Selector)
{
    return Selector == UA_FEATURE_VOLUME ? 0x100 : 0x4000;
}

/* The range as the device counts it. All channels of the devices that are known have the same one */
static
NTSTATUS
GetDeviceRange(
    _In_ PUA_DEVICE Device,
    _Inout_ PUA_ENTITY Entity,
    _In_ UCHAR Selector,
    _Out_ PUA_RANGE Range)
{
    NTSTATUS Status;
    UCHAR Mapped;

    if (Selector == UA_FEATURE_VOLUME && ReadAcquire(&Entity->RangeKnown))
    {
        Range->Minimum = Entity->RangeMinimum;
        Range->Maximum = Entity->RangeMaximum;
        Range->Step = Entity->RangeStep;
        return STATUS_SUCCESS;
    }
    RtlZeroMemory(Range, sizeof(*Range));
    Status = MapChannel(Entity, Selector, 0, &Mapped);
    if (NT_SUCCESS(Status))
        Status = UaGetControlRange(Device, Entity->Id, Selector, Mapped, LevelSize(Selector), Range);
    if (!NT_SUCCESS(Status) || Selector != UA_FEATURE_VOLUME)
        return Status;
    if (Range->Minimum == DEVICE_SILENCE)
        Range->Minimum = min(Range->Minimum + Range->Step, Range->Maximum - 1);

    /* Two requests at the same time write the same numbers */
    Entity->RangeMinimum = Range->Minimum;
    Entity->RangeMaximum = Range->Maximum;
    Entity->RangeStep = Range->Step;
    WriteRelease(&Entity->RangeKnown, TRUE);
    return STATUS_SUCCESS;
}

NTSTATUS
UaGetLevel(
    _In_ PUA_DEVICE Device,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _Out_ PLONG Level)
{
    const UA_VOLUME *Volume;
    NTSTATUS Status;
    UCHAR Mapped;
    LONG Value;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Entity->Channels <= UA_MAX_CHANNELS);
    *Level = 0;
    Status = MapChannel(Entity, Selector, Channel, &Mapped);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Mapped <= Entity->Channels);
    Volume = &Entity->Volumes[Mapped];
    KeWaitForSingleObject(&Device->Mutex, Executive, KernelMode, FALSE, NULL);
    Status = UaGetControl(Device, Entity->Id, Selector, Mapped, LevelSize(Selector), &Value);
    if (NT_SUCCESS(Status) && Selector == UA_FEATURE_VOLUME && Volume->Known && Volume->Device == Value)
        *Level = Volume->Level;
    else if (NT_SUCCESS(Status))
        *Level = Selector == UA_FEATURE_VOLUME && Value == DEVICE_SILENCE ? SILENCE : Value * LevelUnit(Selector);
    KeReleaseMutex(&Device->Mutex, FALSE);
    return Status;
}

NTSTATUS
UaSetLevel(
    _In_ PUA_DEVICE Device,
    _In_ PUA_ENTITY Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _In_ LONG Level)
{
    const LONG Unit = LevelUnit(Selector);
    const LONG Count = Channel == UA_ALL_CHANNELS ? (LONG)UaCountChannels(Entity, Selector) : 1, First = Channel == UA_ALL_CHANNELS ? 0 : Channel;
    LONGLONG Value = (LONGLONG)Level + Unit / 2;
    PUA_VOLUME Volume;
    UA_RANGE Range;
    NTSTATUS Status;
    UCHAR Mapped;
    LONG Taken, i;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Entity->Channels <= UA_MAX_CHANNELS);
    Status = GetDeviceRange(Device, Entity, Selector, &Range);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Rounds down for negative numbers too */
    Value = Value >= 0 ? Value / Unit : -((-Value + Unit - 1) / Unit);
    Value = max(min(Value, Range.Maximum), Range.Minimum);
    Value = Range.Minimum + (Value - Range.Minimum + Range.Step / 2) / Range.Step * Range.Step;
    KeWaitForSingleObject(&Device->Mutex, Executive, KernelMode, FALSE, NULL);
    Status = UaSetFeature(Device, Entity, Selector, Channel, LevelSize(Selector), (LONG)min(Value, Range.Maximum));
    for (i = 0; i < Count && NT_SUCCESS(Status) && Selector == UA_FEATURE_VOLUME; i++)
    {
        Status = MapChannel(Entity, Selector, First + i, &Mapped);
        ASSERT(NT_SUCCESS(Status));
        ASSERT(Mapped <= Entity->Channels);
        Volume = &Entity->Volumes[Mapped];
        Volume->Known = NT_SUCCESS(UaGetControl(Device, Entity->Id, Selector, Mapped, LevelSize(Selector), &Taken));
        Volume->Device = (SHORT)Taken;
        Volume->Level = max(min(Level, Range.Maximum * Unit), Range.Minimum * Unit);
    }
    KeReleaseMutex(&Device->Mutex, FALSE);
    return Status;
}

NTSTATUS
UaGetLevelRange(
    _In_ PUA_DEVICE Device,
    _In_ PUA_ENTITY Entity,
    _In_ UCHAR Selector,
    _Out_ PUA_RANGE Range)
{
    NTSTATUS Status = GetDeviceRange(Device, Entity, Selector, Range);

    Range->Minimum *= LevelUnit(Selector);
    Range->Maximum *= LevelUnit(Selector);
    Range->Step *= LevelUnit(Selector);
    return Status;
}

NTSTATUS
UaDescribeProperty(
    _Out_writes_bytes_to_opt_(Length, *Returned) PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG Type,
    _In_ ULONG Channels,
    _In_ const UA_RANGE *Range,
    _Out_ PULONG Returned)
{
    const ULONG Access = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
    const ULONG Full = sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) + Channels * sizeof(KSPROPERTY_STEPPING_LONG);
    PKSPROPERTY_DESCRIPTION Description = Buffer;
    PKSPROPERTY_MEMBERSHEADER Members;
    PKSPROPERTY_STEPPING_LONG Ranges;
    ULONG i;

    *Returned = Full;
    if (Length == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (Length < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    if (Length < sizeof(*Description))
    {
        *(PULONG)Buffer = Access;
        *Returned = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    RtlZeroMemory(Description, sizeof(*Description));
    Description->AccessFlags = Access;
    Description->DescriptionSize = Full;
    Description->PropTypeSet.Set = GeneralTypes;
    Description->PropTypeSet.Id = Type;
    Description->MembersListCount = 1;
    if (Length < Full)
    {
        *Returned = sizeof(*Description);
        return STATUS_SUCCESS;
    }
    Members = (PKSPROPERTY_MEMBERSHEADER)(Description + 1);
    Members->MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;
    Members->MembersSize = sizeof(KSPROPERTY_STEPPING_LONG);
    Members->MembersCount = Channels;
    Members->Flags = KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL;
    Ranges = (PKSPROPERTY_STEPPING_LONG)(Members + 1);
    for (i = 0; i < Channels; i++)
    {
        Ranges[i].SteppingDelta = Range->Step;
        Ranges[i].Reserved = 0;
        Ranges[i].Bounds.SignedMinimum = Range->Minimum;
        Ranges[i].Bounds.SignedMaximum = Range->Maximum;
    }
    return STATUS_SUCCESS;
}
