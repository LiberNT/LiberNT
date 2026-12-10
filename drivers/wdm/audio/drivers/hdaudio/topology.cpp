/*
 * PROJECT:         ReactOS HDAudio Driver
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         Topology miniport
 * COPYRIGHT:       Copyright 2025-2026 Oleg Dubinskiy <oleg.dubinskiy@reactos.org>
 */

#include "private.h"

#define NDEBUG
#include <debug.h>

NTSTATUS
NTAPI
CMiniportTopology::QueryInterface(IN REFIID refiid, OUT PVOID *Output)
{
    UNICODE_STRING GuidString;

    if (IsEqualGUIDAligned(refiid, IID_IMiniport) ||
        IsEqualGUIDAligned(refiid, IID_IUnknown) ||
        IsEqualGUIDAligned(refiid, IID_IMiniportTopology))
    {
        *Output = PVOID(PMINIPORTTOPOLOGY(this));
        PUNKNOWN(*Output)->AddRef();
        return STATUS_SUCCESS;
    }

    if (RtlStringFromGUID(refiid, &GuidString) == STATUS_SUCCESS)
    {
        DPRINT("CMiniportTopology::QueryInterface no interface!!! iface %S\n", GuidString.Buffer);
        RtlFreeUnicodeString(&GuidString);
    }
    return STATUS_UNSUCCESSFUL;
}

const GUID *
CMiniportTopology::BridgeCategory()
{
    for (ULONG Index = 0; Index < m_PinCount; Index++)
    {
        PIN_CONFIGURATION_DEFAULT PinConfig;
        PIN_CAPABILITIES PinCaps;

        if (!NT_SUCCESS(m_Node->GetPinConfigurationDefault(m_PinIds[Index], &PinConfig)) || PinConfig.PortConnectivity == 0x1)
            continue;

        switch (PinConfig.DefaultDevice)
        {
            case 0x0:
                return &KSNODETYPE_LINE_CONNECTOR;
            case 0x2:
                return &KSNODETYPE_HEADPHONES;
            case 0x4:
                return &KSNODETYPE_SPDIF_INTERFACE;
            case 0x5:
                if (!NT_SUCCESS(m_Node->GetPinCapabilities(m_PinIds[Index], &PinCaps)))
                    return &KSNODETYPE_SPDIF_INTERFACE;
                /* FIXME: a pin capable of both HDMI and DisplayPort reports HDMI instead of the sink's ELD connection type */
                if (PinCaps.HdmiCapable)
                    return &KSNODETYPE_HDMI_INTERFACE;
                if (PinCaps.DisplayPortCapable)
                    return &KSNODETYPE_DISPLAYPORT_INTERFACE;
                return &KSNODETYPE_SPDIF_INTERFACE;
            default:
                return &KSNODETYPE_SPEAKER;
        }
    }
    return &KSNODETYPE_SPEAKER;
}

NTSTATUS
NTAPI
CMiniportTopology::GetDescription(OUT PPCFILTER_DESCRIPTOR* Description)
{
    *Description = m_FilterDescription;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
CMiniportTopology::DataRangeIntersection(
    IN ULONG PinId,
    IN PKSDATARANGE DataRange,
    IN PKSDATARANGE MatchingDataRange,
    IN ULONG OutputBufferLength,
    OUT PVOID ResultantFormat OPTIONAL,
    OUT PULONG ResultantFormatLength)
{
    UNIMPLEMENTED_ONCE;
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
CMiniportTopology::Init(
    IN PUNKNOWN UnknownAdapter,
    IN PRESOURCELIST ResourceList,
    IN PPORTTOPOLOGY Port)
{
    m_Port = Port;
    m_Port->AddRef();
    HDAUDIO_RestoreMasterSettings(this);
    if (!m_Capture && NT_SUCCESS(m_Port->QueryInterface(IID_IPortEvents, (PVOID *)&m_PortEvents)))
    {
        ASSERT(m_PortEvents != NULL);
        m_Adapter->AddRef();
        m_Adapter->RegisterJackTopology(&m_JackEntry);
    }
    /* TODO: report jack information changes on capture filters */
    return STATUS_SUCCESS;
}

VOID
CMiniportTopology::NotifyJackChange(IN ULONG PinNode)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(!m_Capture);
    ASSERT(m_PortEvents != NULL);

    for (ULONG Index = 0; Index < m_PinCount; Index++)
    {
        if (m_PinIds[Index] == PinNode)
        {
            m_PortEvents->GenerateEventList((GUID *)&KSEVENTSETID_PinCapsChange, KSEVENT_PINCAPS_JACKINFOCHANGE, TRUE, 1,
                                            FALSE, MAXULONG);
            return;
        }
    }
}

NTSTATUS
HDAUDIO_NewMiniportTopology(
    OUT PMINIPORTTOPOLOGY* OutMiniport,
    IN ULONG AssociatedPinsCount,
    IN PULONG AssociatedPinIds,
    IN CFunctionGroupNode * Node,
    IN CAdapterCommon * Adapter,
    IN PPCFILTER_DESCRIPTOR FilterDescription,
    IN BOOLEAN Capture)
{
    CMiniportTopology *This;

    This = new (NonPagedPool, TAG_HDAUDIO) CMiniportTopology(NULL, AssociatedPinsCount, AssociatedPinIds, Node, Adapter, FilterDescription, Capture);
    if (!This)
    {
        // out of memory
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    // add reference
    This->AddRef();

    // return result
    *OutMiniport = This;

    // done
    return STATUS_SUCCESS;
}
