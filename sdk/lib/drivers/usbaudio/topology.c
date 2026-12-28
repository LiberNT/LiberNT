/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Arranges an audio function as the pins and nodes of a filter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <usbaudio/usbaudio.h>

#define CONTROL(Selector) (1UL << ((Selector) - 1))

/* Pins of a node: one for what comes out, and one for each source from this number on */
#define NODE_OUT 0
#define NODE_IN 1

/* Nodes that a feature unit can have, in the order in which the signal goes through them */
static const struct
{
    ULONG Controls;
    UA_NODE_KIND Kind;
} FeatureNodes[] =
{
    { CONTROL(UA_FEATURE_BASS) | CONTROL(UA_FEATURE_MIDDLE) | CONTROL(UA_FEATURE_TREBLE) | CONTROL(UA_FEATURE_BASS_BOOST), UaNodeTone },
    { CONTROL(UA_FEATURE_LOUDNESS), UaNodeLoudness },
    { CONTROL(UA_FEATURE_AUTOMATIC_GAIN), UaNodeAutomaticGain },
    { CONTROL(UA_FEATURE_VOLUME), UaNodeVolume },
    { CONTROL(UA_FEATURE_MUTE), UaNodeMute }
};

typedef struct _BUILDER
{
    PUA_FUNCTION Function;
    ULONG Flags;
    UA_SETTING_FILTER *Filter;
    PUA_TOPOLOGY Topology;
} BUILDER, *PBUILDER;

/* The first or the last node of an entity; an entity without nodes passes the signal on */
static
ULONG
FindNode(
    _In_ const UA_TOPOLOGY *Topology,
    _In_ const UA_ENTITY *Entity,
    _In_ BOOLEAN Last)
{
    ULONG Found = UA_FILTER, i;

    for (i = 0; i < Topology->NodeCount; i++)
    {
        if (Topology->Nodes[i].Entity != Entity)
            continue;
        Found = i;
        if (!Last)
            break;
    }
    return Found;
}

static
ULONG
FindPin(
    _In_ const UA_TOPOLOGY *Topology,
    _In_ const UA_ENTITY *Terminal)
{
    ULONG i;

    for (i = 0; i < Topology->PinCount; i++)
    {
        if (Topology->Pins[i].Terminal == Terminal)
            return i;
    }
    return MAXULONG;
}

/* The arrays are missing while everything is only counted */
static
VOID
AddNode(
    _Inout_ PUA_TOPOLOGY Topology,
    _In_ UA_NODE_KIND Kind,
    _In_ PUA_ENTITY Entity)
{
    if (Topology->Nodes != NULL)
    {
        Topology->Nodes[Topology->NodeCount].Kind = Kind;
        Topology->Nodes[Topology->NodeCount].Entity = Entity;
    }
    Topology->NodeCount++;
}

static
VOID
AddPin(
    _Inout_ PUA_TOPOLOGY Topology,
    _In_ UA_PIN_KIND Kind,
    _In_ BOOLEAN In,
    _In_opt_ PUA_ENTITY Terminal,
    _In_opt_ const UA_CABLE *Cable)
{
    const UA_PIN Pin = { Kind, In, Terminal, Cable };

    if (Topology->Pins != NULL)
        Topology->Pins[Topology->PinCount] = Pin;
    Topology->PinCount++;
}

static
VOID
AddConnection(
    _Inout_ PUA_TOPOLOGY Topology,
    _In_ ULONG FromNode,
    _In_ ULONG FromPin,
    _In_ ULONG ToNode,
    _In_ ULONG ToPin)
{
    const UA_CONNECTION Connection = { FromNode, FromPin, ToNode, ToPin };

    if (Topology->Connections != NULL)
        Topology->Connections[Topology->ConnectionCount] = Connection;
    Topology->ConnectionCount++;
}

static
BOOLEAN
HasSetting(
    _In_ const BUILDER *Builder,
    _In_ UCHAR Terminal)
{
    ULONG i;

    for (i = 0; i < Builder->Function->SettingCount; i++)
    {
        if (Builder->Function->Settings[i].Terminal == Terminal && Builder->Filter(&Builder->Function->Settings[i]))
            return TRUE;
    }
    return FALSE;
}

static
VOID
AddEntity(
    _In_ const BUILDER *Builder,
    _In_ PUA_ENTITY Entity)
{
    ULONG Controls = 0, i;

    switch (Entity->Type)
    {
        case UaInputTerminal:
        case UaOutputTerminal:
            if (Entity->Kind != UA_TERMINAL_STREAMING)
            {
                AddPin(Builder->Topology, UaPinBridge, Entity->Type == UaInputTerminal, Entity, NULL);
            }
            else if (HasSetting(Builder, Entity->Id))
            {
                AddPin(Builder->Topology, UaPinSound, Entity->Type == UaInputTerminal, Entity, NULL);
                if (Builder->Flags & UA_TOPOLOGY_CONVERTERS)
                    AddNode(Builder->Topology, UaNodeConverter, Entity);
            }
            break;

        case UaMixerUnit:
            /* TODO: the levels of mixers that can be programmed; every input is mixed as the device has it */
            AddNode(Builder->Topology, UaNodeSum, Entity);
            break;

        case UaSelectorUnit:
            AddNode(Builder->Topology, UaNodeSelector, Entity);
            break;

        case UaFeatureUnit:
            for (i = 0; i <= Entity->Channels; i++)
                Controls |= Entity->Controls[i];
            for (i = 0; i < RTL_NUMBER_OF(FeatureNodes); i++)
            {
                if (Controls & FeatureNodes[i].Controls)
                    AddNode(Builder->Topology, FeatureNodes[i].Kind, Entity);
            }
            break;

        default:
            /* TODO: controls of processing, effect and extension units */
            break;
    }
}

/* Where the signal behind an entity comes out; units without nodes are passed by way of their first input */
static
BOOLEAN
FindOutput(
    _In_ const BUILDER *Builder,
    _In_ UCHAR Id,
    _Out_ PULONG Node,
    _Out_ PULONG Pin)
{
    PUA_ENTITY Entity;
    ULONG i;

    /* A path that is longer than the number of entities is a circle */
    for (i = 0; i <= Builder->Function->EntityCount; i++)
    {
        Entity = UaFindEntity(Builder->Function, Id);
        if (Entity == NULL)
            return FALSE;
        *Node = FindNode(Builder->Topology, Entity, TRUE);
        *Pin = NODE_OUT;
        if (*Node != UA_FILTER)
            return TRUE;
        if (Entity->Type == UaInputTerminal)
        {
            *Pin = FindPin(Builder->Topology, Entity);
            return *Pin != MAXULONG;
        }
        if (Entity->SourceCount == 0 || Entity->Type >= UaClockSource)
            return FALSE;
        Id = Entity->Sources[0];
    }
    return FALSE;
}

static
VOID
ConnectEntity(
    _In_ const BUILDER *Builder,
    _In_ PUA_ENTITY Entity)
{
    PUA_TOPOLOGY Topology = Builder->Topology;
    const ULONG First = FindNode(Topology, Entity, FALSE), Last = FindNode(Topology, Entity, TRUE), Pin = FindPin(Topology, Entity);
    ULONG Node, NodePin, i;

    if (Entity->Type == UaInputTerminal)
    {
        if (First != UA_FILTER)
            AddConnection(Topology, UA_FILTER, Pin, First, NODE_IN);
        return;
    }
    if (First == UA_FILTER && Pin == MAXULONG)
        return;

    /* The nodes of one feature unit follow each other */
    for (i = First; First != UA_FILTER && i < Last; i++)
        AddConnection(Topology, i, NODE_OUT, i + 1, NODE_IN);
    if (Pin != MAXULONG && Last != UA_FILTER)
        AddConnection(Topology, Last, NODE_OUT, UA_FILTER, Pin);
    for (i = 0; i < Entity->SourceCount; i++)
    {
        if (FindOutput(Builder, Entity->Sources[i], &Node, &NodePin))
            AddConnection(Topology, Node, NodePin, First, First != UA_FILTER ? NODE_IN + i : Pin);
    }
}

static
VOID
Build(
    _In_ const BUILDER *Builder)
{
    PUA_FUNCTION Function = Builder->Function;
    PUA_TOPOLOGY Topology = Builder->Topology;
    BOOLEAN In;
    ULONG i;

    for (i = 0; i < Function->EntityCount; i++)
        AddEntity(Builder, &Function->Entities[i]);

    /* Every MIDI cable has a pin for the programs and one for the plug */
    for (i = 0; i < Function->CableCount && (Builder->Flags & UA_TOPOLOGY_MIDI); i++)
    {
        In = !Function->Cables[i].Input;
        AddPin(Topology, UaPinMidi, In, NULL, &Function->Cables[i]);
        AddPin(Topology, UaPinPlug, !In, NULL, &Function->Cables[i]);
        AddConnection(Topology, UA_FILTER, Topology->PinCount - (In ? 2 : 1), UA_FILTER, Topology->PinCount - (In ? 1 : 2));
    }
    for (i = 0; i < Function->EntityCount && Topology->Connections != NULL; i++)
    {
        if (Function->Entities[i].Type <= UaFeatureUnit)
            ConnectEntity(Builder, &Function->Entities[i]);
    }
}

NTSTATUS
UaCreateTopology(
    _In_ PUA_FUNCTION Function,
    _In_ ULONG Flags,
    _In_ UA_SETTING_FILTER *Filter,
    _Outptr_ PUA_TOPOLOGY *Topology)
{
    UA_TOPOLOGY Counted = { 0 };
    BUILDER Builder = { Function, Flags, Filter, &Counted };
    PUA_TOPOLOGY Result;
    ULONG Connections, i;

    PAGED_CODE();
    *Topology = NULL;
    Build(&Builder);
    if (Counted.PinCount == 0)
        return STATUS_NOT_SUPPORTED;

    /* Every source of an entity makes one connection at most, and so does every node, every terminal and every cable */
    Connections = Counted.NodeCount + Counted.ConnectionCount;
    for (i = 0; i < Function->EntityCount; i++)
        Connections += 1UL + Function->Entities[i].SourceCount;
    C_ASSERT(sizeof(UA_PIN) % sizeof(PVOID) == 0 && sizeof(UA_NODE) % sizeof(PVOID) == 0);
    Result = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Result) + Counted.PinCount * sizeof(UA_PIN) + Counted.NodeCount * sizeof(UA_NODE) +
                                Connections * sizeof(UA_CONNECTION), UA_TAG);
    if (Result == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Result->Pins = (PUA_PIN)(Result + 1);
    Result->Nodes = (PUA_NODE)(Result->Pins + Counted.PinCount);
    Result->Connections = (PUA_CONNECTION)(Result->Nodes + Counted.NodeCount);
    Builder.Topology = Result;
    Build(&Builder);
    ASSERT(Result->PinCount == Counted.PinCount);
    ASSERT(Result->NodeCount == Counted.NodeCount);
    ASSERT(Result->ConnectionCount <= Connections);
    *Topology = Result;
    return STATUS_SUCCESS;
}
