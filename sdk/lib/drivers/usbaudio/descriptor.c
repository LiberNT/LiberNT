/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads the descriptors of an audio function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <usb.h>
#include <usbaudio/usbaudio.h>

/* Descriptor types and subtypes of the audio class */
#define CS_INTERFACE 0x24
#define CS_ENDPOINT 0x25
#define AC_HEADER 0x01
#define AC_INPUT_TERMINAL 0x02
#define AC_OUTPUT_TERMINAL 0x03
#define AC_MIXER_UNIT 0x04
#define AC_SELECTOR_UNIT 0x05
#define AC_FEATURE_UNIT 0x06
#define AC1_PROCESSING_UNIT 0x07
#define AC1_EXTENSION_UNIT 0x08
#define AC2_EFFECT_UNIT 0x07
#define AC2_PROCESSING_UNIT 0x08
#define AC2_EXTENSION_UNIT 0x09
#define AC2_CLOCK_SOURCE 0x0A
#define AC2_CLOCK_SELECTOR 0x0B
#define AC2_CLOCK_MULTIPLIER 0x0C
#define AS_GENERAL 0x01
#define AS_FORMAT_TYPE 0x02
#define EP_GENERAL 0x01
#define MS_IN_JACK 0x02
#define FORMAT_TYPE_I 0x01
#define FORMAT_TYPE_III 0x03

/* Walks the descriptors; one that does not fit into what is left ends the walk */
typedef struct _READER
{
    const UCHAR *Next;
    const UCHAR *End;
} READER, *PREADER;

static
const UCHAR *
ReadNext(
    _Inout_ PREADER Reader)
{
    const UCHAR *Descriptor = Reader->Next;

    if (Reader->End - Descriptor < 2 || Descriptor[0] < 2 || Descriptor[0] > Reader->End - Descriptor)
        return NULL;
    Reader->Next = Descriptor + Descriptor[0];
    return Descriptor;
}

static
USHORT
Read16(
    _In_reads_(2) const UCHAR *Data)
{
    return (USHORT)(Data[0] | (Data[1] << 8));
}

static
ULONG
Read32(
    _In_reads_(4) const UCHAR *Data)
{
    return Read16(Data) | ((ULONG)Read16(Data + 2) << 16);
}

ULONG
UaReadRate(
    _In_reads_(3) const UCHAR *Rate)
{
    return Read16(Rate) | ((ULONG)Rate[2] << 16);
}

/* Channels and their places, which stand behind the list of sources of some units */
static
BOOLEAN
ReadCluster(
    _Inout_ PUA_ENTITY Entity,
    _In_reads_bytes_(Length) const UCHAR *Cluster,
    _In_ LONG Length,
    _In_ BOOLEAN Class2)
{
    if (Length < (Class2 ? 5 : 3))
        return FALSE;
    Entity->Channels = min(Cluster[0], UA_MAX_CHANNELS);
    Entity->ChannelMask = Class2 ? Read32(Cluster + 1) : Read16(Cluster + 1);
    return TRUE;
}

static
BOOLEAN
ReadSources(
    _Inout_ PUA_ENTITY Entity,
    _In_ const UCHAR *Descriptor,
    _In_ ULONG Offset)
{
    if (Descriptor[0] <= Offset || Descriptor[0] - Offset - 1 < Descriptor[Offset])
        return FALSE;
    Entity->SourceCount = Descriptor[Offset];
    Entity->Sources = Descriptor + Offset + 1;
    return TRUE;
}

/* Class 2 has two bits for each control: 01 can be read, 11 can be set too */
static
VOID
ReadControls(
    _Inout_ PUA_ENTITY Entity,
    _In_ ULONG Channel,
    _In_ ULONG Value)
{
    ULONG Control, Bits;

    for (Control = 0; Control < 16; Control++)
    {
        Bits = (Value >> (2 * Control)) & 3;
        if (Bits == 0 || Bits == 2)
            continue;
        Entity->Controls[Channel] |= 1UL << Control;
        if (Bits == 1)
            Entity->ReadOnlyControls |= 1UL << Control;
    }
}

static
BOOLEAN
ReadFeatureUnit(
    _Inout_ PUA_ENTITY Entity,
    _In_ const UCHAR *Descriptor,
    _In_ BOOLEAN Class2)
{
    ULONG Size, Count, Channel;
    const UCHAR *Controls;

    if (Descriptor[0] < (Class2 ? 10 : 8))
        return FALSE;
    Entity->SourceCount = 1;
    Entity->Sources = Descriptor + 4;
    Size = Class2 ? 4 : Descriptor[5];
    Controls = Descriptor + (Class2 ? 5 : 6);
    if (Size == 0)
        return FALSE;
    Count = (Descriptor[0] - (ULONG)(Controls - Descriptor) - 1) / Size;
    if (Count == 0)
        return FALSE;
    Count = min(Count, UA_MAX_CHANNELS + 1);
    Entity->Channels = (UCHAR)(Count - 1);
    for (Channel = 0; Channel < Count; Channel++, Controls += Size)
    {
        if (Class2)
            ReadControls(Entity, Channel, Read32(Controls));
        else
            Entity->Controls[Channel] = Controls[0] | (Size > 1 ? Controls[1] << 8 : 0);
    }
    return TRUE;
}

static
BOOLEAN
ReadEntity(
    _Out_ PUA_ENTITY Entity,
    _In_ const UCHAR *Descriptor,
    _In_ BOOLEAN Class2)
{
    ULONG Behind;

    RtlZeroMemory(Entity, sizeof(*Entity));
    if (Descriptor[0] < 4 || Descriptor[3] == 0)
        return FALSE;
    Entity->Id = Descriptor[3];
    switch (Descriptor[2])
    {
        case AC_INPUT_TERMINAL:
            if (Descriptor[0] < (Class2 ? 17 : 12))
                return FALSE;
            Entity->Type = UaInputTerminal;
            Entity->Kind = Read16(Descriptor + 4);
            Entity->Associated = Descriptor[6];
            Entity->Clock = Class2 ? Descriptor[7] : 0;
            if (Class2)
                ReadControls(Entity, 0, Read16(Descriptor + 14));
            return ReadCluster(Entity, Descriptor + (Class2 ? 8 : 7), 5, Class2);

        case AC_OUTPUT_TERMINAL:
            if (Descriptor[0] < (Class2 ? 12 : 9))
                return FALSE;
            Entity->Type = UaOutputTerminal;
            Entity->Kind = Read16(Descriptor + 4);
            Entity->Associated = Descriptor[6];
            Entity->SourceCount = 1;
            Entity->Sources = Descriptor + 7;
            Entity->Clock = Class2 ? Descriptor[8] : 0;
            if (Class2)
                ReadControls(Entity, 0, Read16(Descriptor + 9));
            return TRUE;

        case AC_MIXER_UNIT:
            Entity->Type = UaMixerUnit;
            if (!ReadSources(Entity, Descriptor, 4))
                return FALSE;
            Behind = 5 + Entity->SourceCount;
            return ReadCluster(Entity, Descriptor + Behind, (LONG)(Descriptor[0] - Behind), Class2);

        case AC_SELECTOR_UNIT:
            Entity->Type = UaSelectorUnit;
            return ReadSources(Entity, Descriptor, 4);

        case AC_FEATURE_UNIT:
            Entity->Type = UaFeatureUnit;
            return ReadFeatureUnit(Entity, Descriptor, Class2);
    }

    if (Class2)
    {
        switch (Descriptor[2])
        {
            case AC2_EFFECT_UNIT:
                if (Descriptor[0] < 7)
                    return FALSE;
                Entity->Type = UaEffectUnit;
                Entity->Kind = Read16(Descriptor + 4);
                Entity->SourceCount = 1;
                Entity->Sources = Descriptor + 6;
                return TRUE;

            case AC2_CLOCK_SOURCE:
                if (Descriptor[0] < 8)
                    return FALSE;
                Entity->Type = UaClockSource;
                Entity->Kind = Descriptor[4];
                Entity->Controls[0] = Descriptor[5];
                return TRUE;

            case AC2_CLOCK_SELECTOR:
                Entity->Type = UaClockSelector;
                return ReadSources(Entity, Descriptor, 4);

            case AC2_CLOCK_MULTIPLIER:
                if (Descriptor[0] < 7)
                    return FALSE;
                Entity->Type = UaClockMultiplier;
                Entity->SourceCount = 1;
                Entity->Sources = Descriptor + 4;
                Entity->Controls[0] = Descriptor[5];
                return TRUE;
        }
    }

    if (Descriptor[2] == (Class2 ? AC2_PROCESSING_UNIT : AC1_PROCESSING_UNIT))
        Entity->Type = UaProcessingUnit;
    else if (Descriptor[2] == (Class2 ? AC2_EXTENSION_UNIT : AC1_EXTENSION_UNIT))
        Entity->Type = UaExtensionUnit;
    else
        return FALSE;
    if (!ReadSources(Entity, Descriptor, 6))
        return FALSE;
    Entity->Kind = Read16(Descriptor + 4);
    Behind = 7 + Entity->SourceCount;
    return ReadCluster(Entity, Descriptor + Behind, (LONG)(Descriptor[0] - Behind), Class2);
}

/* The encoding of an alternate setting, or zero for one that no Windows format describes */
static
UA_ENCODING
ReadEncoding(
    _In_ ULONG FormatType,
    _In_ ULONG Formats,
    _In_ BOOLEAN Class2)
{
    if (!Class2)
    {
        switch (Formats)
        {
            case 0x0001: return UaPcm;
            case 0x0002: return UaPcm8;
            case 0x0003: return UaFloat;
            case 0x2001: return UaAc3;
            default: return 0;
        }
    }

    /* Exactly one bit may be set */
    if (FormatType == FORMAT_TYPE_I)
    {
        switch (Formats)
        {
            case 1 << 0: return UaPcm;
            case 1 << 1: return UaPcm8;
            case 1 << 2: return UaFloat;
            default: return 0;
        }
    }
    if (FormatType == FORMAT_TYPE_III)
    {
        switch (Formats)
        {
            case 1 << 0: return UaAc3;
            case 1 << 4: return UaAacAdts;
            case 1 << 7:
            case 1 << 8:
            case 1 << 9: return UaDts;
            case 1 << 12: return UaWmaPro;
            default: return 0;
        }
    }
    return 0;
}

/* The container and the valid bits must fit the encoding, as the format specifications say */
static
BOOLEAN
CheckContainer(
    _In_ const UA_SETTING *Setting)
{
    switch (Setting->Encoding)
    {
        case UaPcm: return Setting->ContainerBytes >= 1 && Setting->ContainerBytes <= 4 && Setting->ValidBits >= 8 && Setting->ValidBits <= 8 * Setting->ContainerBytes;
        case UaPcm8: return Setting->ContainerBytes == 1 && Setting->ValidBits == 8;
        case UaFloat: return Setting->ContainerBytes == 4 && Setting->ValidBits == 32;
        default: return Setting->ContainerBytes == 2 && Setting->ValidBits == 16;
    }
}

/* Reads one alternate setting of a streaming interface; Reader stands behind its interface descriptor */
static
BOOLEAN
ReadSetting(
    _Out_ PUA_SETTING Setting,
    _In_ const UCHAR *Interface,
    _In_ READER Reader,
    _In_ BOOLEAN Class2)
{
    ULONG Formats = 0, FormatType = 0, Attributes, Packet, Sizes;
    BOOLEAN General = FALSE, Format = FALSE;
    const UCHAR *Descriptor;

    RtlZeroMemory(Setting, sizeof(*Setting));
    Setting->Interface = Interface[2];
    Setting->Alternate = Interface[3];
    while ((Descriptor = ReadNext(&Reader)) != NULL && Descriptor[1] != USB_INTERFACE_DESCRIPTOR_TYPE)
    {
        if (Descriptor[1] == CS_INTERFACE && Descriptor[0] >= 3 && Descriptor[2] == AS_GENERAL)
        {
            if (Descriptor[0] < (Class2 ? 16 : 7))
                return FALSE;
            Setting->Terminal = Descriptor[3];
            if (Class2)
            {
                FormatType = Descriptor[5];
                Formats = Read32(Descriptor + 6);
                Setting->Channels = Descriptor[10];
                Setting->ChannelMask = Read32(Descriptor + 11);
            }
            else
            {
                Formats = Read16(Descriptor + 5);
            }
            General = TRUE;
        }
        else if (Descriptor[1] == CS_INTERFACE && Descriptor[0] >= 4 && Descriptor[2] == AS_FORMAT_TYPE)
        {
            if (Descriptor[3] != FORMAT_TYPE_I && Descriptor[3] != FORMAT_TYPE_III)
                return FALSE;
            if (Class2)
            {
                if (Descriptor[0] < 6)
                    return FALSE;
                Setting->ContainerBytes = Descriptor[4];
                Setting->ValidBits = Descriptor[5];
            }
            else
            {
                if (Descriptor[0] < 8)
                    return FALSE;
                Setting->Channels = Descriptor[4];
                Setting->ContainerBytes = Descriptor[5];
                Setting->ValidBits = Descriptor[6];
                Setting->RateCount = Descriptor[7];
                Setting->Rates = Descriptor + 8;
                if ((ULONG)Descriptor[0] - 8 < 3UL * (Setting->RateCount != 0 ? Setting->RateCount : 2))
                    return FALSE;
            }
            Format = TRUE;
        }
        else if (Descriptor[1] == USB_ENDPOINT_DESCRIPTOR_TYPE && Descriptor[0] >= 7)
        {
            Attributes = Descriptor[3];
            Sizes = Read16(Descriptor + 4);
            Packet = (Sizes & 0x7FF) * (1 + ((Sizes >> 11) & 3));
            if ((Attributes & USB_ENDPOINT_TYPE_MASK) != USB_ENDPOINT_TYPE_ISOCHRONOUS)
                continue;

            /* The data endpoint comes first; one behind it without synchronization, or marked so, gives feedback */
            if (Setting->Endpoint == 0 && ((Attributes >> 4) & 3) != 1)
            {
                Setting->Endpoint = Descriptor[2];
                Setting->Input = USB_ENDPOINT_DIRECTION_IN(Descriptor[2]) != 0;
                Setting->Synchronization = (Attributes >> 2) & 3;
                Setting->MaximumPacket = Packet;
                Setting->Interval = Descriptor[6];
            }
            else if (Setting->FeedbackEndpoint == 0 && Setting->Endpoint != 0 && !Setting->Input && USB_ENDPOINT_DIRECTION_IN(Descriptor[2]))
            {
                Setting->FeedbackEndpoint = Descriptor[2];
                Setting->FeedbackPacket = (USHORT)Packet;
                Setting->FeedbackInterval = !Class2 && Descriptor[0] >= 9 && Descriptor[7] != 0 ? Descriptor[7] : Descriptor[6];
            }
        }
        else if (Descriptor[1] == CS_ENDPOINT && Descriptor[0] >= 4 && Descriptor[2] == EP_GENERAL && Setting->FeedbackEndpoint == 0)
        {
            Setting->RateControl = !Class2 && (Descriptor[3] & 1) != 0;
        }
    }

    if (!General || !Format || Setting->Endpoint == 0 || Setting->MaximumPacket == 0 || Setting->Channels == 0 || Setting->Channels > UA_MAX_CHANNELS)
        return FALSE;
    Setting->Encoding = ReadEncoding(FormatType, Formats, Class2);
    return Setting->Encoding != 0 && CheckContainer(Setting);
}

/* Adds the cables of the bulk endpoints of a MIDI streaming interface; with Cables NULL they are only counted */
static
ULONG
ReadCables(
    _Out_writes_opt_(16 * 32) PUA_CABLE Cables,
    _In_ const UCHAR *Interface,
    _In_ READER Reader)
{
    const UCHAR *Descriptor, *Endpoint = NULL;
    ULONG Count = 0, i;

    while ((Descriptor = ReadNext(&Reader)) != NULL && Descriptor[1] != USB_INTERFACE_DESCRIPTOR_TYPE)
    {
        if (Descriptor[1] == USB_ENDPOINT_DESCRIPTOR_TYPE && Descriptor[0] >= 7)
        {
            Endpoint = (Descriptor[3] & USB_ENDPOINT_TYPE_MASK) == USB_ENDPOINT_TYPE_BULK || (Descriptor[3] & USB_ENDPOINT_TYPE_MASK) == USB_ENDPOINT_TYPE_INTERRUPT ?
                       Descriptor : NULL;
        }
        else if (Descriptor[1] == CS_ENDPOINT && Descriptor[0] >= 4 && Descriptor[2] == EP_GENERAL && Endpoint != NULL)
        {
            for (i = 0; i < min(Descriptor[3], 16); i++, Count++)
            {
                if (Cables == NULL)
                    continue;
                Cables[Count].Interface = Interface[2];
                Cables[Count].Alternate = Interface[3];
                Cables[Count].Endpoint = Endpoint[2];
                Cables[Count].Number = (UCHAR)i;
                Cables[Count].Input = USB_ENDPOINT_DIRECTION_IN(Endpoint[2]) != 0;
                Cables[Count].MaximumPacket = Read16(Endpoint + 4) & 0x7FF;
            }
            Endpoint = NULL;
        }
    }
    return Count;
}

/* Reads everything once; what has no array yet is only counted */
static
BOOLEAN
ReadConfiguration(
    _Inout_ PUA_FUNCTION Function,
    _In_ READER Reader)
{
    const UCHAR *Descriptor;
    BOOLEAN Control = FALSE;
    UCHAR Subclass = 0;
    UA_ENTITY Entity;
    UA_SETTING Setting;
    READER Behind;

    Function->EntityCount = 0;
    Function->SettingCount = 0;
    Function->CableCount = 0;
    while ((Descriptor = ReadNext(&Reader)) != NULL)
    {
        if (Descriptor[1] == USB_INTERFACE_DESCRIPTOR_TYPE)
        {
            Subclass = 0;
            if (Descriptor[0] < sizeof(USB_INTERFACE_DESCRIPTOR) || Descriptor[5] != UA_CLASS_AUDIO)
                continue;
            Subclass = Descriptor[6];
            Behind = Reader;
            if (Subclass == UA_SUBCLASS_CONTROL)
            {
                /* One function has one control interface; what comes with another belongs to another function */
                if (Control)
                    break;
                Control = TRUE;
                Function->Class = Descriptor[7] == UA_PROTOCOL_2 ? 2 : 1;
                Function->ControlInterface = Descriptor[2];
            }
            else if (Subclass == UA_SUBCLASS_STREAMING && Control && ReadSetting(&Setting, Descriptor, Behind, Function->Class == 2))
            {
                if (Function->Settings != NULL)
                    Function->Settings[Function->SettingCount] = Setting;
                Function->SettingCount++;
            }
            else if (Subclass == UA_SUBCLASS_MIDI)
            {
                Function->CableCount += ReadCables(Function->Cables != NULL ? Function->Cables + Function->CableCount : NULL, Descriptor, Behind);
            }
        }
        else if (Descriptor[1] == CS_INTERFACE && Subclass == UA_SUBCLASS_CONTROL && Descriptor[0] >= 3 && Descriptor[2] != AC_HEADER)
        {
            if (!ReadEntity(&Entity, Descriptor, Function->Class == 2))
                continue;
            if (Function->Entities != NULL)
            {
                /* Two entities of one number cannot be told apart */
                if (UaFindEntity(Function, Entity.Id) != NULL)
                    return FALSE;
                Function->Entities[Function->EntityCount] = Entity;
            }
            Function->EntityCount++;
        }
    }
    return Control || Function->CableCount != 0;
}

VOID
UaFreeFunction(
    _In_ PUA_FUNCTION Function)
{
    ExFreePoolWithTag(Function, UA_TAG);
}

NTSTATUS
UaReadFunction(
    _In_reads_bytes_(Length) const VOID *Configuration,
    _In_ ULONG Length,
    _Outptr_ PUA_FUNCTION *Function)
{
    const READER Reader = { Configuration, (const UCHAR *)Configuration + Length };
    ULONG Entities, Settings, Cables;
    UA_FUNCTION Counted;
    PUA_FUNCTION Result;
    SIZE_T Size;

    *Function = NULL;
    RtlZeroMemory(&Counted, sizeof(Counted));
    if (!ReadConfiguration(&Counted, Reader))
        return STATUS_INVALID_PARAMETER;
    Entities = Counted.EntityCount;
    Settings = Counted.SettingCount;
    Cables = Counted.CableCount;

    C_ASSERT(TYPE_ALIGNMENT(UA_ENTITY) <= MEMORY_ALLOCATION_ALIGNMENT);
    Size = sizeof(*Result) + Entities * sizeof(UA_ENTITY) + Settings * sizeof(UA_SETTING) + Cables * sizeof(UA_CABLE);
    Result = ExAllocatePoolZero(NonPagedPoolNx, Size, UA_TAG);
    if (Result == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Result->Entities = (PUA_ENTITY)(Result + 1);
    Result->Settings = (PUA_SETTING)(Result->Entities + Entities);
    Result->Cables = (PUA_CABLE)(Result->Settings + Settings);
    if (!ReadConfiguration(Result, Reader))
    {
        UaFreeFunction(Result);
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(Result->EntityCount == Entities);
    ASSERT(Result->SettingCount == Settings);
    ASSERT(Result->CableCount == Cables);
    *Function = Result;
    return STATUS_SUCCESS;
}

PUA_ENTITY
UaFindEntity(
    _In_ const UA_FUNCTION *Function,
    _In_ UCHAR Id)
{
    ULONG i;

    for (i = 0; i < Function->EntityCount && Id != 0; i++)
    {
        if (Function->Entities[i].Id == Id)
            return &Function->Entities[i];
    }
    return NULL;
}

/* Whether the signal of Source reaches Entity; every entity is looked at once, so that circles and crossed paths end */
static
BOOLEAN
Reaches(
    _In_ const UA_FUNCTION *Function,
    _In_ const UA_ENTITY *Entity,
    _In_ UCHAR Source)
{
    ULONG Seen[256 / 32] = { 0 }, Count = 1, i, j;
    UCHAR Found[256] = { Entity->Id }, Id;

    Seen[Entity->Id / 32] |= 1UL << (Entity->Id % 32);
    for (i = 0; i < Count; i++)
    {
        if (Found[i] == Source)
            return TRUE;
        Entity = UaFindEntity(Function, Found[i]);
        for (j = 0; Entity != NULL && Entity->Type < UaClockSource && j < Entity->SourceCount; j++)
        {
            Id = Entity->Sources[j];
            if (Seen[Id / 32] & (1UL << (Id % 32)))
                continue;
            Seen[Id / 32] |= 1UL << (Id % 32);
            ASSERT(Count < RTL_NUMBER_OF(Found));
            Found[Count++] = Id;
        }
    }
    return FALSE;
}

PUA_ENTITY
UaFindFarTerminal(
    _In_ const UA_FUNCTION *Function,
    _In_ const UA_ENTITY *Terminal)
{
    PUA_ENTITY Other;
    ULONG i;

    for (i = 0; i < Function->EntityCount; i++)
    {
        Other = &Function->Entities[i];
        if (Other == Terminal || Other->Kind == UA_TERMINAL_STREAMING)
            continue;
        if (Terminal->Type == UaInputTerminal && Other->Type == UaOutputTerminal && Reaches(Function, Other, Terminal->Id))
            return Other;
        if (Terminal->Type == UaOutputTerminal && Other->Type == UaInputTerminal && Reaches(Function, Terminal, Other->Id))
            return Other;
    }
    return NULL;
}

BOOLEAN
UaSettingHasRate(
    _In_ const UA_SETTING *Setting,
    _In_ ULONG Rate)
{
    ULONG i;

    if (Setting->RateCount == 0)
        return Rate >= UaReadRate(Setting->Rates) && Rate <= UaReadRate(Setting->Rates + 3);
    for (i = 0; i < Setting->RateCount; i++)
    {
        if (UaReadRate(Setting->Rates + 3 * i) == Rate)
            return TRUE;
    }
    return FALSE;
}
