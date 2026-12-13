/*
 * PROJECT:         ReactOS HDAudio Driver
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         Property handlers
 * COPYRIGHT:       Copyright 2025-2026 Oleg Dubinskiy <oleg.dubinskiy@reactos.org>
 */

#include "private.h"

#define NDEBUG
#include <debug.h>

// FIXME: halfplemented

NTSTATUS
NTAPI
PropertyHandler_JackDescription(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    const ULONG JackDescriptionSize = sizeof(KSMULTIPLE_ITEM) + sizeof(KSJACK_DESCRIPTION);

    if (PropertyRequest->ValueSize == 0)
    {
        PropertyRequest->ValueSize = JackDescriptionSize;
        return STATUS_BUFFER_OVERFLOW;
    }

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
    {
        if (PropertyRequest->ValueSize < sizeof(ULONG))
        {
            PropertyRequest->ValueSize = sizeof(ULONG);
            return STATUS_BUFFER_TOO_SMALL;
        }

        PULONG AccessFlags = (PULONG)PropertyRequest->Value;
        *AccessFlags = KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET;
        PropertyRequest->ValueSize = sizeof(ULONG);
        return STATUS_SUCCESS;
    }

    if (!(PropertyRequest->Verb & KSPROPERTY_TYPE_GET))
        return STATUS_NOT_SUPPORTED;

    if (PropertyRequest->ValueSize < JackDescriptionSize)
    {
        PropertyRequest->ValueSize = JackDescriptionSize;
        return STATUS_BUFFER_TOO_SMALL;
    }

    PUNKNOWN UnknownMiniport = (PUNKNOWN)PropertyRequest->MajorTarget;
    if (!UnknownMiniport)
        return STATUS_INVALID_PARAMETER;

    CMiniportTopology *Miniport = NULL;
    NTSTATUS Status = UnknownMiniport->QueryInterface(IID_IMiniportTopology, (PVOID*)&Miniport);
    if (!NT_SUCCESS(Status) || !Miniport)
        return Status;

    CFunctionGroupNode *Node = (CFunctionGroupNode*)Miniport->GetNode();
    if (!Node)
    {
        Miniport->Release();
        return STATUS_INVALID_PARAMETER;
    }

    BOOL IsConnected = (Miniport->GetPinCount() == 0);
    for (ULONG Index = 0; Index < Miniport->GetPinCount() && !IsConnected; Index++)
    {
        PIN_CONFIGURATION_DEFAULT PinConfig;
        PIN_CAPABILITIES PinCaps;
        ULONG DevicePresent = 0;
        ULONG PinId = Miniport->GetPinId(Index);

        if (!NT_SUCCESS(Node->GetPinConfigurationDefault(PinId, &PinConfig)))
        {
            IsConnected = TRUE;
            break;
        }
        if (PinConfig.PortConnectivity == 0x1)
            continue;

        if (!NT_SUCCESS(Node->GetPinCapabilities(PinId, &PinCaps)) ||
            PinConfig.PortConnectivity == 0x2 ||
            (PinConfig.Misc & 0x1) ||
            !PinCaps.PresenceDetectCapable ||
            !NT_SUCCESS(Node->GetPinSense(PinId, &DevicePresent)) ||
            DevicePresent)
        {
            IsConnected = TRUE;
        }
    }

    PIN_CONFIGURATION_DEFAULT PinConfiguration;
    Status = Node->GetPinConfigurationDefault(Miniport->GetPinCount() ? Miniport->GetPinId(0) : Node->GetStartNodeId(),
                                              &PinConfiguration);
    if (NT_SUCCESS(Status))
    {
        PKSMULTIPLE_ITEM MultipleItem = (PKSMULTIPLE_ITEM)PropertyRequest->Value;
        MultipleItem->Size = JackDescriptionSize;
        MultipleItem->Count = 1;
        PKSJACK_DESCRIPTION JackDescription = (PKSJACK_DESCRIPTION)(MultipleItem + 1);
        JackDescription->ChannelMapping = KSAUDIO_SPEAKER_STEREO; // FIXME
        JackDescription->Color = PinConfiguration.Color;
        JackDescription->ConnectionType = (EPcxConnectionType)PinConfiguration.ConnectionType;
        JackDescription->GeoLocation = (EPcxGeoLocation)PinConfiguration.Location;
        JackDescription->GenLocation = (EPcxGenLocation)(PinConfiguration.Location << 4);
        JackDescription->PortConnection = (EPxcPortConnection)PinConfiguration.PortConnectivity;
        JackDescription->IsConnected = IsConnected;
        PropertyRequest->ValueSize = JackDescriptionSize;
    }

    Miniport->Release();
    return Status;
}

NTSTATUS
NTAPI
PropertyHandler_ChannelConfig(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    if (PropertyRequest->Node == (ULONG)-1)
        return STATUS_INVALID_PARAMETER;

    if (PropertyRequest->ValueSize < sizeof(KSAUDIO_CHANNEL_CONFIG))
        return STATUS_BUFFER_TOO_SMALL;

    PUNKNOWN UnknownMiniport = (PUNKNOWN)PropertyRequest->MajorTarget;
    if (!UnknownMiniport)
        return STATUS_INVALID_PARAMETER;

    CMiniportWaveRT *Miniport = NULL;
    NTSTATUS Status = UnknownMiniport->QueryInterface(IID_IMiniportWaveRT, (PVOID*)&Miniport);
    if (!NT_SUCCESS(Status) || !Miniport)
        return Status;

    CFunctionGroupNode *Node = (CFunctionGroupNode*)Miniport->GetNode();
    if (!Node)
    {
        Miniport->Release();
        return STATUS_INVALID_PARAMETER;
    }

    PKSAUDIO_CHANNEL_CONFIG ChannelConfig = (PKSAUDIO_CHANNEL_CONFIG)PropertyRequest->Value;
    if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET)
    {
        UNIMPLEMENTED;
        ChannelConfig->ActiveSpeakerPositions = KSAUDIO_SPEAKER_7POINT1;
        Miniport->Release();
        return STATUS_SUCCESS;
    }
    else if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET)
    {
        UNIMPLEMENTED;
        Miniport->Release();
        return STATUS_SUCCESS;
    }
    Miniport->Release();
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
PropertyHandler_SpeakerGeometry(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    if (PropertyRequest->Node == (ULONG)-1)
        return STATUS_INVALID_PARAMETER;

    if (PropertyRequest->ValueSize < sizeof(LONG))
        return STATUS_BUFFER_TOO_SMALL;

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET)
    {
        UNIMPLEMENTED;
        *(PLONG)PropertyRequest->Value = -1;
        PropertyRequest->ValueSize = sizeof(LONG);
        return STATUS_SUCCESS;
    }
    else if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET)
    {
        UNIMPLEMENTED;
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_SUPPORTED;
}

#define HDA_DEFAULT_LEVEL (-6 * 0x10000)

typedef struct _HDA_AMPS
{
    PULONG Nids;
    ULONG Count;
    ULONG Input;
    ULONG Channels;
    AMPLIFIER_CAPABILITIES Caps;
} HDA_AMPS, *PHDA_AMPS;

static
NTSTATUS
HdaGetMasterAmps(
    IN CMiniportTopology *Miniport,
    OUT PHDA_AMPS Amps)
{
    CFunctionGroupNode *Node = Miniport->GetNode();
    PULONG Nodes = NULL;
    ULONG Total = 0, Found = 0, Index;
    AMPLIFIER_CAPABILITIES Probe;
    PNODE_CONTEXT Context;
    NTSTATUS Status;

    ASSERT(Node);
    RtlZeroMemory(Amps, sizeof(*Amps));
    Amps->Input = Miniport->IsCapture() ? 1 : 0;
    Amps->Channels = 1;

    Status = Node->GetNodesWithType(Amps->Input ? 0x01 : 0x00, &Total, &Nodes);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Index = 0; Index < Total; Index++)
    {
        PNODE_CONTEXT Path;
        ULONG Nid = Nodes[Index];
        ULONG Steps;

        Context = Node->FindNodeId(Nid);
        if (Context && Context->Digital)
            continue;
        Path = Context;
        for (Steps = 0; !NT_SUCCESS(Node->GetAmplifierDetails(Nid, Amps->Input, &Probe)); Steps++)
        {
            /* A capture converter without an input amp is controlled by the first input amp on its path */
            if (!Amps->Input || !Path || Path->ConnectionCount != 1 || Steps >= 0x80)
            {
                Nid = 0;
                break;
            }
            Nid = Path->Connections[0];
            Path = Node->FindNodeId(Nid);
            if (!Path || Path->NodeType == 0x04)
            {
                Nid = 0;
                break;
            }
        }
        if (!Nid)
            continue;
        if (!Found)
        {
            Amps->Caps = Probe;
            Amps->Channels = (Context && Context->ChannelCount >= 2) ? 2 : 1;
        }
        Nodes[Found++] = Nid;
    }

    if (!Found)
    {
        if (Nodes)
            ExFreePoolWithTag(Nodes, TAG_HDAUDIO);
        return STATUS_NOT_SUPPORTED;
    }

    ASSERT(Amps->Channels == 1 || Amps->Channels == 2);
    Amps->Nids = Nodes;
    Amps->Count = Found;
    return STATUS_SUCCESS;
}

static
LONG
HdaGetRequestChannel(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    if (PropertyRequest->Instance && PropertyRequest->InstanceSize >= sizeof(LONG))
        return *(PLONG)PropertyRequest->Instance;
    return -1;
}

static
LONG
HdaStepLevel(IN PAMPLIFIER_CAPABILITIES Caps)
{
    return ((LONG)Caps->Steps + 1) * 0x4000;
}

static
LONG
HdaLevelFromGain(
    IN UCHAR Gain,
    IN PAMPLIFIER_CAPABILITIES Caps)
{
    return ((LONG)Gain - (LONG)Caps->Offset) * HdaStepLevel(Caps);
}

static
UCHAR
HdaGainFromLevel(
    IN LONG Level,
    IN PAMPLIFIER_CAPABILITIES Caps)
{
    LONG Step = HdaStepLevel(Caps);
    LONG Gain = (Level >= 0 ? Level + Step / 2 : Level - Step / 2) / Step + (LONG)Caps->Offset;

    if (Gain < 0)
        Gain = 0;
    if (Gain > (LONG)Caps->NumSteps)
        Gain = Caps->NumSteps;
    return (UCHAR)Gain;
}

static
NTSTATUS
HdaOpenSettingsKey(
    IN CMiniportTopology *Miniport,
    OUT PREGISTRYKEY *SettingsKey)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Settings");
    PPORTTOPOLOGY Port = Miniport->GetPort();
    PREGISTRYKEY DriverKey;
    NTSTATUS Status;

    if (!Port)
        return STATUS_DEVICE_NOT_READY;

    Status = Port->NewRegistryKey(&DriverKey, NULL, DriverRegistryKey, KEY_ALL_ACCESS, NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = DriverKey->NewSubKey(SettingsKey, NULL, KEY_ALL_ACCESS, &Name, REG_OPTION_NON_VOLATILE, NULL);
    DriverKey->Release();
    return Status;
}

static
PCWSTR
HdaSettingName(
    IN CMiniportTopology *Miniport,
    IN BOOLEAN Mute,
    IN ULONG Channel)
{
    static const PCWSTR Names[2][3] =
    {
        { L"OutLevel0", L"OutLevel1", L"OutMute" },
        { L"InLevel0", L"InLevel1", L"InMute" }
    };

    ASSERT(Channel < 2);
    return Names[Miniport->IsCapture() ? 1 : 0][Mute ? 2 : Channel];
}

static
VOID
HdaSaveSetting(
    IN CMiniportTopology *Miniport,
    IN PCWSTR ValueName,
    IN ULONG Value)
{
    UNICODE_STRING Name;
    PREGISTRYKEY Key;

    if (!NT_SUCCESS(HdaOpenSettingsKey(Miniport, &Key)))
        return;

    RtlInitUnicodeString(&Name, ValueName);
    Key->SetValueKey(&Name, REG_DWORD, &Value, sizeof(Value));
    Key->Release();
}

static
BOOLEAN
HdaQuerySetting(
    IN PREGISTRYKEY Key,
    IN PCWSTR ValueName,
    OUT PULONG Value)
{
    ULONG Buffer[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 2 * sizeof(ULONG) - 1) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    UNICODE_STRING Name;
    ULONG Length;

    RtlInitUnicodeString(&Name, ValueName);
    if (!NT_SUCCESS(Key->QueryValueKey(&Name, KeyValuePartialInformation, Info, sizeof(Buffer), &Length)) ||
        Info->Type != REG_DWORD || Info->DataLength != sizeof(ULONG))
    {
        return FALSE;
    }

    *Value = *(PULONG)Info->Data;
    return TRUE;
}

static
NTSTATUS
HdaSetChannelGain(
    IN CFunctionGroupNode *Node,
    IN PHDA_AMPS Amps,
    IN ULONG Channel,
    IN UCHAR Gain)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    ASSERT(Channel < Amps->Channels);
    for (Index = 0; Index < Amps->Count; Index++)
    {
        UCHAR Mute, Current;

        if (!NT_SUCCESS(Node->GetAmplifierGainMute(Amps->Nids[Index], Amps->Input, Channel, &Mute, &Current)))
            Mute = 0;
        Status = Node->SetAmplifierGainMute(Amps->Nids[Index], Amps->Input, Channel, Mute, Gain);
        if (Amps->Channels == 1)
            Node->SetAmplifierGainMute(Amps->Nids[Index], Amps->Input, 1, Mute, Gain);
    }
    return Status;
}

static
NTSTATUS
HdaSetMute(
    IN CFunctionGroupNode *Node,
    IN PHDA_AMPS Amps,
    IN UCHAR Mute)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index, Right;

    for (Index = 0; Index < Amps->Count; Index++)
    {
        for (Right = 0; Right < 2; Right++)
        {
            UCHAR Current, Gain;

            if (!NT_SUCCESS(Node->GetAmplifierGainMute(Amps->Nids[Index], Amps->Input, Right, &Current, &Gain)))
                Gain = Amps->Caps.Offset;
            Status = Node->SetAmplifierGainMute(Amps->Nids[Index], Amps->Input, Right, Mute, Gain);
        }
    }
    return Status;
}

VOID
HDAUDIO_RestoreMasterSettings(
    IN CMiniportTopology *Miniport)
{
    CFunctionGroupNode *Node = Miniport->GetNode();
    PREGISTRYKEY Key = NULL;
    HDA_AMPS Amps;
    ULONG Channel, Value;

    if (!Node || !NT_SUCCESS(HdaGetMasterAmps(Miniport, &Amps)))
        return;
    if (!NT_SUCCESS(HdaOpenSettingsKey(Miniport, &Key)))
        Key = NULL;

    if (Amps.Caps.NumSteps)
    {
        for (Channel = 0; Channel < Amps.Channels; Channel++)
        {
            /* Windows 11's HD Audio class driver reports -6 dB for a codec amp with no saved level and leaves its gain as is */
            if (!Key || !HdaQuerySetting(Key, HdaSettingName(Miniport, FALSE, Channel), &Value) ||
                (LONG)Value < HdaLevelFromGain(0, &Amps.Caps) || (LONG)Value > HdaLevelFromGain(Amps.Caps.NumSteps, &Amps.Caps))
            {
                Value = (ULONG)max(HDA_DEFAULT_LEVEL, HdaLevelFromGain(0, &Amps.Caps));
                Value = (ULONG)min((LONG)Value, HdaLevelFromGain(Amps.Caps.NumSteps, &Amps.Caps));
                Miniport->SetLevel(Channel, (LONG)Value);
            }
            else if (NT_SUCCESS(HdaSetChannelGain(Node, &Amps, Channel, HdaGainFromLevel((LONG)Value, &Amps.Caps))))
            {
                Miniport->SetLevel(Channel, (LONG)Value);
            }
        }
    }
    if (Amps.Caps.MuteCapable)
    {
        if (!Key || !HdaQuerySetting(Key, HdaSettingName(Miniport, TRUE, 0), &Value))
            Value = 0;
        HdaSetMute(Node, &Amps, Value ? 1 : 0);
    }

    if (Key)
        Key->Release();
    ExFreePoolWithTag(Amps.Nids, TAG_HDAUDIO);
}

static
CMiniportTopology *
HdaTopologyFromRequest(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    PUNKNOWN UnknownMiniport = (PUNKNOWN)PropertyRequest->MajorTarget;
    CMiniportTopology *Miniport = NULL;

    if (!UnknownMiniport)
        return NULL;
    if (!NT_SUCCESS(UnknownMiniport->QueryInterface(IID_IMiniportTopology, (PVOID*)&Miniport)) || !Miniport)
        return NULL;
    if (!Miniport->GetNode())
    {
        Miniport->Release();
        return NULL;
    }
    return Miniport;
}

NTSTATUS
NTAPI
PropertyHandler_Volume(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    if (PropertyRequest->Node == (ULONG)-1)
        return STATUS_INVALID_PARAMETER;

    if (PropertyRequest->ValueSize < sizeof(LONG))
        return STATUS_BUFFER_TOO_SMALL;

    CMiniportTopology *Miniport = HdaTopologyFromRequest(PropertyRequest);
    if (!Miniport)
        return STATUS_INVALID_PARAMETER;

    CFunctionGroupNode *Node = Miniport->GetNode();
    HDA_AMPS Amps;
    NTSTATUS Status = HdaGetMasterAmps(Miniport, &Amps);
    if (!NT_SUCCESS(Status) || !Amps.Caps.NumSteps)
    {
        if (NT_SUCCESS(Status))
            ExFreePoolWithTag(Amps.Nids, TAG_HDAUDIO);
        Miniport->Release();
        return STATUS_NOT_SUPPORTED;
    }

    LONG Step = HdaStepLevel(&Amps.Caps);
    LONG Channel = HdaGetRequestChannel(PropertyRequest);
    ULONG Index;

    if (Channel >= (LONG)Amps.Channels || Channel < -1)
    {
        ExFreePoolWithTag(Amps.Nids, TAG_HDAUDIO);
        Miniport->Release();
        return STATUS_INVALID_PARAMETER;
    }

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
    {
        if (PropertyRequest->ValueSize >= sizeof(KSPROPERTY_DESCRIPTION))
        {
            PKSPROPERTY_DESCRIPTION Desc = (PKSPROPERTY_DESCRIPTION)PropertyRequest->Value;

            Desc->AccessFlags = KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET;
            Desc->DescriptionSize = sizeof(KSPROPERTY_DESCRIPTION) + sizeof(KSPROPERTY_MEMBERSHEADER) +
                                    Amps.Channels * sizeof(KSPROPERTY_STEPPING_LONG);
            Desc->PropTypeSet.Set = KSPROPTYPESETID_General;
            Desc->PropTypeSet.Id = VT_I4;
            Desc->PropTypeSet.Flags = 0;
            Desc->MembersListCount = 1;
            Desc->Reserved = 0;

            if (PropertyRequest->ValueSize >= Desc->DescriptionSize)
            {
                PKSPROPERTY_MEMBERSHEADER Members = (PKSPROPERTY_MEMBERSHEADER)(Desc + 1);
                PKSPROPERTY_STEPPING_LONG Range = (PKSPROPERTY_STEPPING_LONG)(Members + 1);

                Members->MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;
                Members->MembersSize = sizeof(KSPROPERTY_STEPPING_LONG);
                Members->MembersCount = Amps.Channels;
                Members->Flags = KSPROPERTY_MEMBER_FLAG_BASICSUPPORT_MULTICHANNEL;
                for (Index = 0; Index < Amps.Channels; Index++)
                {
                    Range[Index].SteppingDelta = Step;
                    Range[Index].Reserved = 0;
                    Range[Index].Bounds.SignedMinimum = HdaLevelFromGain(0, &Amps.Caps);
                    Range[Index].Bounds.SignedMaximum = HdaLevelFromGain(Amps.Caps.NumSteps, &Amps.Caps);
                }
                PropertyRequest->ValueSize = Desc->DescriptionSize;
            }
            else
            {
                PropertyRequest->ValueSize = sizeof(KSPROPERTY_DESCRIPTION);
            }
        }
        else
        {
            *(PULONG)PropertyRequest->Value = KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET;
            PropertyRequest->ValueSize = sizeof(ULONG);
        }
        Status = STATUS_SUCCESS;
    }
    else if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET)
    {
        PAGED_CODE();
        KeWaitForSingleObject(Miniport->GetLevelLock(), Executive, KernelMode, FALSE, NULL);
        *(PLONG)PropertyRequest->Value = Miniport->GetLevel(Channel > 0 ? Channel : 0);
        KeReleaseMutex(Miniport->GetLevelLock(), FALSE);
        PropertyRequest->ValueSize = sizeof(LONG);
        Status = STATUS_SUCCESS;
    }
    else if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET)
    {
        LONG Level = *(PLONG)PropertyRequest->Value;
        ULONG First = Channel < 0 ? 0 : (ULONG)Channel;
        ULONG Last = Channel < 0 ? Amps.Channels : (ULONG)Channel + 1;

        if (Level < HdaLevelFromGain(0, &Amps.Caps) || Level > HdaLevelFromGain(Amps.Caps.NumSteps, &Amps.Caps))
            Status = STATUS_INVALID_PARAMETER;
        else
            Status = STATUS_SUCCESS;
        PAGED_CODE();
        KeWaitForSingleObject(Miniport->GetLevelLock(), Executive, KernelMode, FALSE, NULL);
        for (Index = First; Index < Last && NT_SUCCESS(Status); Index++)
        {
            Status = HdaSetChannelGain(Node, &Amps, Index, HdaGainFromLevel(Level, &Amps.Caps));
            if (NT_SUCCESS(Status))
                Miniport->SetLevel(Index, Level);
        }
        KeReleaseMutex(Miniport->GetLevelLock(), FALSE);
        for (Index = First; Index < Last && NT_SUCCESS(Status); Index++)
            HdaSaveSetting(Miniport, HdaSettingName(Miniport, FALSE, Index), (ULONG)Level);
    }
    else
    {
        Status = STATUS_NOT_SUPPORTED;
    }

    ExFreePoolWithTag(Amps.Nids, TAG_HDAUDIO);
    Miniport->Release();
    return Status;
}

NTSTATUS
NTAPI
PropertyHandler_Mute(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    if (PropertyRequest->Node == (ULONG)-1)
        return STATUS_INVALID_PARAMETER;

    if (PropertyRequest->ValueSize < sizeof(BOOL))
        return STATUS_BUFFER_TOO_SMALL;

    CMiniportTopology *Miniport = HdaTopologyFromRequest(PropertyRequest);
    if (!Miniport)
        return STATUS_INVALID_PARAMETER;

    CFunctionGroupNode *Node = Miniport->GetNode();
    HDA_AMPS Amps;
    NTSTATUS Status = HdaGetMasterAmps(Miniport, &Amps);
    if (!NT_SUCCESS(Status) || !Amps.Caps.MuteCapable)
    {
        if (NT_SUCCESS(Status))
            ExFreePoolWithTag(Amps.Nids, TAG_HDAUDIO);
        Miniport->Release();
        return STATUS_NOT_SUPPORTED;
    }

    LONG Channel = HdaGetRequestChannel(PropertyRequest);

    if (Channel >= (LONG)Amps.Channels || Channel < -1)
    {
        ExFreePoolWithTag(Amps.Nids, TAG_HDAUDIO);
        Miniport->Release();
        return STATUS_INVALID_PARAMETER;
    }

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
    {
        *(PULONG)PropertyRequest->Value = KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET;
        PropertyRequest->ValueSize = sizeof(ULONG);
        Status = STATUS_SUCCESS;
    }
    else if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET)
    {
        UCHAR Mute, Gain;

        Status = Node->GetAmplifierGainMute(Amps.Nids[0], Amps.Input, 0, &Mute, &Gain);
        if (NT_SUCCESS(Status))
        {
            *(PBOOL)PropertyRequest->Value = Mute ? TRUE : FALSE;
            PropertyRequest->ValueSize = sizeof(BOOL);
        }
    }
    else if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET)
    {
        UCHAR Mute = *(PBOOL)PropertyRequest->Value ? 1 : 0;

        Status = HdaSetMute(Node, &Amps, Mute);
        if (NT_SUCCESS(Status))
            HdaSaveSetting(Miniport, HdaSettingName(Miniport, TRUE, 0), Mute);
    }
    else
    {
        Status = STATUS_NOT_SUPPORTED;
    }

    ExFreePoolWithTag(Amps.Nids, TAG_HDAUDIO);
    Miniport->Release();
    return Status;
}

NTSTATUS
NTAPI
EventHandler_JackInfoChange(IN PPCEVENT_REQUEST EventRequest)
{
    CMiniportTopology *Miniport;

    if (EventRequest->Verb == PCEVENT_VERB_SUPPORT || EventRequest->Verb == PCEVENT_VERB_REMOVE)
        return STATUS_SUCCESS;
    if (EventRequest->Verb != PCEVENT_VERB_ADD)
        return STATUS_INVALID_PARAMETER;
    if (!EventRequest->MajorTarget || !EventRequest->EventEntry)
        return STATUS_INVALID_PARAMETER;

    Miniport = NULL;
    NTSTATUS Status = EventRequest->MajorTarget->QueryInterface(IID_IMiniportTopology, (PVOID *)&Miniport);
    if (!NT_SUCCESS(Status) || !Miniport)
        return Status;
    Status = STATUS_NOT_SUPPORTED;
    if (Miniport->GetPortEvents())
    {
        Miniport->GetPortEvents()->AddEventToEventList(EventRequest->EventEntry);
        Status = STATUS_SUCCESS;
    }
    Miniport->Release();
    return Status;
}

NTSTATUS
NTAPI
EventHandler_Volume(IN PPCEVENT_REQUEST EventRequest)
{
    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
PropertyHandler_JackDescription2(IN PPCPROPERTY_REQUEST PropertyRequest)
{
    const ULONG JackDescriptionSize = sizeof(KSMULTIPLE_ITEM) + sizeof(KSJACK_DESCRIPTION2);
    ULONG Capabilities = 0;

    if (PropertyRequest->ValueSize == 0)
    {
        PropertyRequest->ValueSize = JackDescriptionSize;
        return STATUS_BUFFER_OVERFLOW;
    }

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT)
    {
        if (PropertyRequest->ValueSize < sizeof(ULONG))
        {
            PropertyRequest->ValueSize = sizeof(ULONG);
            return STATUS_BUFFER_TOO_SMALL;
        }

        *(PULONG)PropertyRequest->Value = KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET;
        PropertyRequest->ValueSize = sizeof(ULONG);
        return STATUS_SUCCESS;
    }

    if (!(PropertyRequest->Verb & KSPROPERTY_TYPE_GET))
        return STATUS_NOT_SUPPORTED;

    if (PropertyRequest->ValueSize < JackDescriptionSize)
    {
        PropertyRequest->ValueSize = JackDescriptionSize;
        return STATUS_BUFFER_TOO_SMALL;
    }

    PUNKNOWN UnknownMiniport = (PUNKNOWN)PropertyRequest->MajorTarget;
    if (!UnknownMiniport)
        return STATUS_INVALID_PARAMETER;

    CMiniportTopology *Miniport = NULL;
    NTSTATUS Status = UnknownMiniport->QueryInterface(IID_IMiniportTopology, (PVOID*)&Miniport);
    if (!NT_SUCCESS(Status) || !Miniport)
        return Status;

    CFunctionGroupNode *Node = (CFunctionGroupNode*)Miniport->GetNode();
    if (!Node)
    {
        Miniport->Release();
        return STATUS_INVALID_PARAMETER;
    }

    for (ULONG Index = 0; Index < Miniport->GetPinCount(); Index++)
    {
        PIN_CONFIGURATION_DEFAULT PinConfig;
        PIN_CAPABILITIES PinCaps;
        ULONG PinId = Miniport->GetPinId(Index);

        if (NT_SUCCESS(Node->GetPinConfigurationDefault(PinId, &PinConfig)) && PinConfig.PortConnectivity != 0x1 &&
            PinConfig.PortConnectivity != 0x2 && !(PinConfig.Misc & 0x1) &&
            NT_SUCCESS(Node->GetPinCapabilities(PinId, &PinCaps)) && PinCaps.PresenceDetectCapable)
        {
            Capabilities |= JACKDESC2_PRESENCE_DETECT_CAPABILITY;
        }
    }

    PKSMULTIPLE_ITEM MultipleItem = (PKSMULTIPLE_ITEM)PropertyRequest->Value;
    MultipleItem->Size = JackDescriptionSize;
    MultipleItem->Count = 1;
    PKSJACK_DESCRIPTION2 JackDescription = (PKSJACK_DESCRIPTION2)(MultipleItem + 1);
    JackDescription->DeviceStateInfo = 0;
    JackDescription->JackCapabilities = Capabilities;
    PropertyRequest->ValueSize = JackDescriptionSize;

    Miniport->Release();
    return STATUS_SUCCESS;
}
