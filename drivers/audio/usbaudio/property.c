/*
 * PROJECT:     LiberNT USB Audio Class 1 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls of the nodes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbaudio.h"

static const GUID AudioSet = { STATIC_KSPROPSETID_Audio };

static
PUA_ENTITY
EntityOfRequest(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Out_ PUA_DEVICE *Usb)
{
    PDEVICE Device = GetDevice(KsGetFilterFromIrp(Irp));
    const ULONG Id = ((PKSNODEPROPERTY)Request)->NodeId;

    PAGED_CODE();
    ASSERT(Id < Device->Topology->Shape->NodeCount);
    *Usb = Device->Usb;
    return Device->Topology->Shape->Nodes[Id].Entity;
}

static
NTSTATUS
AnswerSupport(
    _In_ PIRP Irp,
    _Inout_ PVOID Data,
    _In_ ULONG Type,
    _In_ ULONG Channels,
    _In_ const UA_RANGE *Range)
{
    NTSTATUS Status;
    ULONG Returned;

    Status = UaDescribeProperty(Data, IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength, Type, Channels, Range, &Returned);
    Irp->IoStatus.Information = Returned;
    return Status;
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

/* Volume, bass, middle and treble */
static
UCHAR
LevelOfProperty(
    _In_ ULONG Id)
{
    switch (Id)
    {
        case KSPROPERTY_AUDIO_VOLUMELEVEL: return UA_FEATURE_VOLUME;
        case KSPROPERTY_AUDIO_BASS: return UA_FEATURE_BASS;
        case KSPROPERTY_AUDIO_MID: return UA_FEATURE_MIDDLE;
        default: ASSERT(Id == KSPROPERTY_AUDIO_TREBLE); return UA_FEATURE_TREBLE;
    }
}

static
NTSTATUS
NTAPI
GetLevel(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);

    return UaGetLevel(Usb, Entity, LevelOfProperty(Request->Id), ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, Data);
}

static
NTSTATUS
NTAPI
SetLevel(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PUA_DEVICE Usb;
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);

    return UaSetLevel(Usb, Entity, LevelOfProperty(Request->Id), ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, *(PLONG)Data);
}

static
NTSTATUS
NTAPI
SupportLevel(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    const UCHAR Selector = LevelOfProperty(Request->Id);
    PUA_DEVICE Usb;
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);
    UA_RANGE Range;
    NTSTATUS Status;

    Status = UaGetLevelRange(Usb, Entity, Selector, &Range);
    return NT_SUCCESS(Status) ? AnswerSupport(Irp, Data, VT_I4, UaCountChannels(Entity, Selector), &Range) : Status;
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
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);
    NTSTATUS Status;
    LONG Value;

    Status = UaGetFeature(Usb, Entity, SwitchOfProperty(Request->Id), ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 1, &Value);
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
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);

    return UaSetFeature(Usb, Entity, SwitchOfProperty(Request->Id), ((PKSNODEPROPERTY_AUDIO_CHANNEL)Request)->Channel, 1, *(PBOOL)Data != FALSE);
}

static
NTSTATUS
NTAPI
SupportSwitch(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    static const UA_RANGE Range = { 0, 1, 1 };
    PUA_DEVICE Usb;
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);

    return AnswerSupport(Irp, Data, VT_BOOL, UaCountChannels(Entity, SwitchOfProperty(Request->Id)), &Range);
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
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);
    NTSTATUS Status;
    LONG Value;

    Status = UaGetControl(Usb, Entity->Id, 0, 0, 1, &Value);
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
    PUA_ENTITY Entity = EntityOfRequest(Irp, Request, &Usb);
    const ULONG Source = *(PULONG)Data;

    if (Source < 1 || Source > Entity->SourceCount)
        return STATUS_INVALID_PARAMETER;
    return UaSetControl(Usb, Entity->Id, 0, 0, 1, (LONG)Source);
}

#define CPU_RESOURCES_ITEM DEFINE_KSPROPERTY_ITEM(KSPROPERTY_AUDIO_CPU_RESOURCES, GetCpuResources, sizeof(KSNODEPROPERTY), sizeof(ULONG), NULL, NULL, 0, NULL, NULL, 0)
#define CHANNEL_ITEM(Id, Name, Size) \
    DEFINE_KSPROPERTY_ITEM(Id, Get##Name, sizeof(KSNODEPROPERTY_AUDIO_CHANNEL), Size, Set##Name, NULL, 0, NULL, Support##Name, 0)

/* An automation table with one set of audio properties */
#define AUTOMATION(Name, ...) \
    static DEFINE_KSPROPERTY_TABLE(Name##Items) { __VA_ARGS__, CPU_RESOURCES_ITEM }; \
    static DEFINE_KSPROPERTY_SET_TABLE(Name##Sets) { DEFINE_KSPROPERTY_SET(&AudioSet, SIZEOF_ARRAY(Name##Items), Name##Items, 0, NULL) }; \
    DEFINE_KSAUTOMATION_TABLE(Name##Automation) { DEFINE_KSAUTOMATION_PROPERTIES(Name##Sets), DEFINE_KSAUTOMATION_METHODS_NULL, DEFINE_KSAUTOMATION_EVENTS_NULL }

AUTOMATION(Volume, CHANNEL_ITEM(KSPROPERTY_AUDIO_VOLUMELEVEL, Level, sizeof(LONG)));
AUTOMATION(Mute, CHANNEL_ITEM(KSPROPERTY_AUDIO_MUTE, Switch, sizeof(BOOL)));
AUTOMATION(AutomaticGain, CHANNEL_ITEM(KSPROPERTY_AUDIO_AGC, Switch, sizeof(BOOL)));
AUTOMATION(Loudness, CHANNEL_ITEM(KSPROPERTY_AUDIO_LOUDNESS, Switch, sizeof(BOOL)));
AUTOMATION(Tone, CHANNEL_ITEM(KSPROPERTY_AUDIO_BASS, Level, sizeof(LONG)), CHANNEL_ITEM(KSPROPERTY_AUDIO_MID, Level, sizeof(LONG)),
           CHANNEL_ITEM(KSPROPERTY_AUDIO_TREBLE, Level, sizeof(LONG)), CHANNEL_ITEM(KSPROPERTY_AUDIO_BASS_BOOST, Switch, sizeof(BOOL)));
AUTOMATION(Selector, DEFINE_KSPROPERTY_ITEM(KSPROPERTY_AUDIO_MUX_SOURCE, GetSource, sizeof(KSNODEPROPERTY), sizeof(ULONG), SetSource, NULL, 0, NULL, NULL, 0));

static DEFINE_KSPROPERTY_TABLE(ConverterItems) { CPU_RESOURCES_ITEM };
static DEFINE_KSPROPERTY_SET_TABLE(ConverterSets) { DEFINE_KSPROPERTY_SET(&AudioSet, SIZEOF_ARRAY(ConverterItems), ConverterItems, 0, NULL) };
DEFINE_KSAUTOMATION_TABLE(ConverterAutomation) { DEFINE_KSAUTOMATION_PROPERTIES(ConverterSets), DEFINE_KSAUTOMATION_METHODS_NULL, DEFINE_KSAUTOMATION_EVENTS_NULL };
