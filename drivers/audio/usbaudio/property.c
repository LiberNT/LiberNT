/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls of the nodes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio.h"

static const GUID AudioSet = { STATIC_KSPROPSETID_Audio };
static const GUID GeneralTypes = { STATIC_KSPROPTYPESETID_General };

/* A volume of the device has 8 binary digits behind the point and silence as its lowest value; Windows has 16 digits */
#define DEVICE_SILENCE (-32768)
#define SILENCE ((LONG)0x80000000)
#define ALL_CHANNELS (-1)

#define CONTROL(Selector) (1UL << ((Selector) - 1))

static
PNODE
NodeOfRequest(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Out_ PUA_DEVICE *Usb)
{
    PDEVICE Device = GetDevice(KsGetFilterFromIrp(Irp));
    const ULONG Id = ((PKSNODEPROPERTY)Request)->NodeId;

    PAGED_CODE();
    ASSERT(Id < Device->Topology->NodeCount);
    *Usb = Device->Usb;
    return &Device->Topology->Nodes[Id];
}

/* Channels that have a control of their own; one that only exists for all of them together counts as one channel */
static
ULONG
CountChannels(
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
    if (Channel == ALL_CHANNELS)
        Channel = 0;
    if (Channel < 0 || (ULONG)Channel >= CountChannels(Entity, Selector))
        return STATUS_INVALID_PARAMETER;
    if ((ULONG)Channel < Entity->Channels && (Entity->Controls[Channel + 1] & CONTROL(Selector)))
        *Mapped = (UCHAR)(Channel + 1);
    else if (!(Entity->Controls[0] & CONTROL(Selector)))
        return STATUS_NOT_FOUND;
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFeature(
    _In_ PUA_DEVICE Usb,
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
    return NT_SUCCESS(Status) ? UaGetControl(Usb, Entity->Id, Selector, Mapped, Size, Value) : Status;
}

static
NTSTATUS
SetFeature(
    _In_ PUA_DEVICE Usb,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Selector,
    _In_ LONG Channel,
    _In_ ULONG Size,
    _In_ LONG Value)
{
    const LONG Count = Channel == ALL_CHANNELS ? (LONG)CountChannels(Entity, Selector) : 1, First = Channel == ALL_CHANNELS ? 0 : Channel;
    NTSTATUS Status = STATUS_SUCCESS;
    UCHAR Mapped;
    LONG i;

    for (i = 0; i < Count && NT_SUCCESS(Status); i++)
    {
        Status = MapChannel(Entity, Selector, First + i, &Mapped);
        if (NT_SUCCESS(Status))
            Status = UaSetControl(Usb, Entity->Id, Selector, Mapped, Size, Value);
    }
    return Status;
}

/* Answers what a property can do, with the same range for every channel */
static
NTSTATUS
AnswerSupport(
    _In_ PIRP Irp,
    _In_ PVOID Data,
    _In_ ULONG Type,
    _In_ ULONG Channels,
    _In_ LONG Minimum,
    _In_ LONG Maximum,
    _In_ LONG Step)
{
    const ULONG Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    const ULONG Access = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
    const ULONG Full = sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) + Channels * sizeof(KSPROPERTY_STEPPING_LONG);
    PKSPROPERTY_DESCRIPTION Description = Data;
    PKSPROPERTY_MEMBERSHEADER Members;
    PKSPROPERTY_STEPPING_LONG Ranges;
    ULONG i;

    Irp->IoStatus.Information = Full;
    if (Length == 0)
        return STATUS_BUFFER_OVERFLOW;
    if (Length < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    if (Length < sizeof(*Description))
    {
        *(PULONG)Data = Access;
        Irp->IoStatus.Information = sizeof(ULONG);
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
        Irp->IoStatus.Information = sizeof(*Description);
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
        Ranges[i].SteppingDelta = Step;
        Ranges[i].Reserved = 0;
        Ranges[i].Bounds.SignedMinimum = Minimum;
        Ranges[i].Bounds.SignedMaximum = Maximum;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GetCpuResources(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Request);

    *(PULONG)Data = KSAUDIO_CPU_RESOURCES_NOT_HOST_CPU;
    return STATUS_SUCCESS;
}

/* The same range holds for all channels; devices that differ in this are not known */
static
NTSTATUS
GetVolumeRange(
    _In_ PUA_DEVICE Usb,
    _Inout_ PNODE Node,
    _Out_ PUA_RANGE Range)
{
    NTSTATUS Status;
    UCHAR Mapped;

    if (ReadAcquire(&Node->RangeKnown))
    {
        *Range = Node->Range;
        return STATUS_SUCCESS;
    }
    Status = MapChannel(Node->Entity, UA_FEATURE_VOLUME, 0, &Mapped);
    if (NT_SUCCESS(Status))
        Status = UaGetControlRange(Usb, Node->Entity->Id, UA_FEATURE_VOLUME, Mapped, 2, Range);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Range->Minimum == DEVICE_SILENCE)
        Range->Minimum = min(Range->Minimum + Range->Step, Range->Maximum);

    /* Two requests at the same time write the same numbers */
    Node->Range = *Range;
    WriteRelease(&Node->RangeKnown, TRUE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GetVolume(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    NTSTATUS Status;
    LONG Value;

    Status = GetFeature(Usb, Node->Entity, UA_FEATURE_VOLUME, ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 2, &Value);
    if (NT_SUCCESS(Status))
        *(PLONG)Data = Value == DEVICE_SILENCE ? SILENCE : Value * 256;
    return Status;
}

static
NTSTATUS
NTAPI
SetVolume(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    LONG Value = *(PLONG)Data;
    UA_RANGE Range;
    NTSTATUS Status;

    Status = GetVolumeRange(Usb, Node, &Range);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The device gets the nearest value that it has */
    Value = (LONG)(((LONGLONG)Value + 128) >> 8);
    Value = max(min(Value, Range.Maximum), Range.Minimum);
    Value = Range.Minimum + (Value - Range.Minimum + Range.Step / 2) / Range.Step * Range.Step;
    Value = min(Value, Range.Maximum);
    return SetFeature(Usb, Node->Entity, UA_FEATURE_VOLUME, ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 2, Value);
}

static
NTSTATUS
NTAPI
SupportVolume(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    UA_RANGE Range;
    NTSTATUS Status;

    Status = GetVolumeRange(Usb, Node, &Range);
    if (!NT_SUCCESS(Status))
        return Status;
    return AnswerSupport(Irp, Data, VT_I4, CountChannels(Node->Entity, UA_FEATURE_VOLUME), Range.Minimum * 256, Range.Maximum * 256, Range.Step * 256);
}

/* Switches: the property and the control of the device that belongs to it */
static
UCHAR
SwitchOfProperty(
    _In_ ULONG Id)
{
    switch (Id)
    {
        case KSPROPERTY_AUDIO_MUTE: return UA_FEATURE_MUTE;
        case KSPROPERTY_AUDIO_AGC: return UA_FEATURE_AUTOMATIC_GAIN;
        case KSPROPERTY_AUDIO_LOUDNESS: return UA_FEATURE_LOUDNESS;
        default: ASSERT(Id == KSPROPERTY_AUDIO_BASS_BOOST); return UA_FEATURE_BASS_BOOST;
    }
}

static
NTSTATUS
NTAPI
GetSwitch(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    NTSTATUS Status;
    LONG Value;

    Status = GetFeature(Usb, Node->Entity, SwitchOfProperty(Request->Id), ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 1, &Value);
    if (NT_SUCCESS(Status))
        *(PBOOL)Data = Value != 0;
    return Status;
}

static
NTSTATUS
NTAPI
SetSwitch(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);

    return SetFeature(Usb, Node->Entity, SwitchOfProperty(Request->Id), ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 1, *(PBOOL)Data != FALSE);
}

static
NTSTATUS
NTAPI
SupportSwitch(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);

    return AnswerSupport(Irp, Data, VT_BOOL, CountChannels(Node->Entity, SwitchOfProperty(Request->Id)), 0, 1, 1);
}

/* Bass, middle and treble: the device counts in quarters of a decibel */
static
UCHAR
ToneOfProperty(
    _In_ ULONG Id)
{
    switch (Id)
    {
        case KSPROPERTY_AUDIO_BASS: return UA_FEATURE_BASS;
        case KSPROPERTY_AUDIO_MID: return UA_FEATURE_MIDDLE;
        default: ASSERT(Id == KSPROPERTY_AUDIO_TREBLE); return UA_FEATURE_TREBLE;
    }
}

static
NTSTATUS
NTAPI
GetTone(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    NTSTATUS Status;
    LONG Value;

    Status = GetFeature(Usb, Node->Entity, ToneOfProperty(Request->Id), ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 1, &Value);
    if (NT_SUCCESS(Status))
        *(PLONG)Data = Value * 0x4000;
    return Status;
}

static
NTSTATUS
GetToneRange(
    _In_ PUA_DEVICE Usb,
    _In_ PNODE Node,
    _In_ UCHAR Selector,
    _Out_ PUA_RANGE Range)
{
    NTSTATUS Status;
    UCHAR Mapped;

    Status = MapChannel(Node->Entity, Selector, 0, &Mapped);
    return NT_SUCCESS(Status) ? UaGetControlRange(Usb, Node->Entity->Id, Selector, Mapped, 1, Range) : Status;
}

static
NTSTATUS
NTAPI
SetTone(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    const UCHAR Selector = ToneOfProperty(Request->Id);
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    LONG Value = *(PLONG)Data >> 14;
    UA_RANGE Range;
    NTSTATUS Status;

    Status = GetToneRange(Usb, Node, Selector, &Range);
    if (!NT_SUCCESS(Status))
        return Status;
    return SetFeature(Usb, Node->Entity, Selector, ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 1, max(min(Value, Range.Maximum), Range.Minimum));
}

static
NTSTATUS
NTAPI
SupportTone(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    const UCHAR Selector = ToneOfProperty(Request->Id);
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    UA_RANGE Range;
    NTSTATUS Status;

    Status = GetToneRange(Usb, Node, Selector, &Range);
    if (!NT_SUCCESS(Status))
        return Status;
    return AnswerSupport(Irp, Data, VT_I4, CountChannels(Node->Entity, Selector), Range.Minimum * 0x4000, Range.Maximum * 0x4000, Range.Step * 0x4000);
}

/* The source of a selector: both sides count the inputs from one */
static
NTSTATUS
NTAPI
GetSource(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    NTSTATUS Status;
    LONG Value;

    Status = UaGetControl(Usb, Node->Entity->Id, 0, 0, 1, &Value);
    if (NT_SUCCESS(Status))
        *(PULONG)Data = (UCHAR)Value;
    return Status;
}

static
NTSTATUS
NTAPI
SetSource(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PNODE Node = NodeOfRequest(Irp, Request, &Usb);
    const ULONG Source = *(PULONG)Data;

    if (Source < 1 || Source > Node->Entity->SourceCount)
        return STATUS_INVALID_PARAMETER;
    return UaSetControl(Usb, Node->Entity->Id, 0, 0, 1, (LONG)Source);
}

#define CPU_RESOURCES_ITEM DEFINE_KSPROPERTY_ITEM(KSPROPERTY_AUDIO_CPU_RESOURCES, GetCpuResources, sizeof(KSNODEPROPERTY), sizeof(ULONG), NULL, NULL, 0, NULL, NULL, 0)
#define CHANNEL_ITEM(Id, Name, Size) \
    DEFINE_KSPROPERTY_ITEM(Id, Get##Name, sizeof(KSNODEPROPERTY_AUDIO_CHANNEL), Size, Set##Name, NULL, 0, NULL, Support##Name, 0)

/* An automation table with one set of audio properties */
#define AUTOMATION(Name, ...) \
    static DEFINE_KSPROPERTY_TABLE(Name##Items) { __VA_ARGS__, CPU_RESOURCES_ITEM }; \
    static DEFINE_KSPROPERTY_SET_TABLE(Name##Sets) { DEFINE_KSPROPERTY_SET(&AudioSet, SIZEOF_ARRAY(Name##Items), Name##Items, 0, NULL) }; \
    DEFINE_KSAUTOMATION_TABLE(Name##Automation) { DEFINE_KSAUTOMATION_PROPERTIES(Name##Sets), DEFINE_KSAUTOMATION_METHODS_NULL, DEFINE_KSAUTOMATION_EVENTS_NULL }

AUTOMATION(Volume, CHANNEL_ITEM(KSPROPERTY_AUDIO_VOLUMELEVEL, Volume, sizeof(LONG)));
AUTOMATION(Mute, CHANNEL_ITEM(KSPROPERTY_AUDIO_MUTE, Switch, sizeof(BOOL)));
AUTOMATION(AutomaticGain, CHANNEL_ITEM(KSPROPERTY_AUDIO_AGC, Switch, sizeof(BOOL)));
AUTOMATION(Loudness, CHANNEL_ITEM(KSPROPERTY_AUDIO_LOUDNESS, Switch, sizeof(BOOL)));
AUTOMATION(Tone, CHANNEL_ITEM(KSPROPERTY_AUDIO_BASS, Tone, sizeof(LONG)), CHANNEL_ITEM(KSPROPERTY_AUDIO_MID, Tone, sizeof(LONG)),
           CHANNEL_ITEM(KSPROPERTY_AUDIO_TREBLE, Tone, sizeof(LONG)), CHANNEL_ITEM(KSPROPERTY_AUDIO_BASS_BOOST, Switch, sizeof(BOOL)));
AUTOMATION(Selector, DEFINE_KSPROPERTY_ITEM(KSPROPERTY_AUDIO_MUX_SOURCE, GetSource, sizeof(KSNODEPROPERTY), sizeof(ULONG), SetSource, NULL, 0, NULL, NULL, 0));

static DEFINE_KSPROPERTY_TABLE(ConverterItems) { CPU_RESOURCES_ITEM };
static DEFINE_KSPROPERTY_SET_TABLE(ConverterSets) { DEFINE_KSPROPERTY_SET(&AudioSet, SIZEOF_ARRAY(ConverterItems), ConverterItems, 0, NULL) };
DEFINE_KSAUTOMATION_TABLE(ConverterAutomation) { DEFINE_KSAUTOMATION_PROPERTIES(ConverterSets), DEFINE_KSAUTOMATION_METHODS_NULL, DEFINE_KSAUTOMATION_EVENTS_NULL };
