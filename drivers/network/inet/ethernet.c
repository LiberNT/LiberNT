/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS Ethernet frame selection and media transitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lan.h>
#include "ethernet.h"

VOID
LANPrepareOpen(PINET_OPEN Open, PNDIS_STRING Name)
{
    PNDIS_OPEN_PARAMETERS Parameters = &Open->Parameters;

    ASSERT(Name->Length > 0);
    RtlZeroMemory(Open, sizeof(*Open));
    Open->Medium = NdisMedium802_3;
    Open->Frames[0] = ETYPE_IPv4;
    Open->Frames[1] = ETYPE_ARP;
    Open->Frames[2] = ETYPE_IPv6;
    Parameters->Header.Type = NDIS_OBJECT_TYPE_OPEN_PARAMETERS;
    Parameters->Header.Revision = NDIS_OPEN_PARAMETERS_REVISION_1;
    Parameters->Header.Size = NDIS_SIZEOF_OPEN_PARAMETERS_REVISION_1;
    Parameters->AdapterName = Name;
    Parameters->MediumArray = &Open->Medium;
    Parameters->MediumArraySize = 1;
    Parameters->SelectedMediumIndex = &Open->Selected;
    Parameters->FrameTypeArray = Open->Frames;
    Parameters->FrameTypeArraySize = RTL_NUMBER_OF(Open->Frames);
}

BOOLEAN
LANMediaState(PLAN_ADAPTER Adapter, NDIS_STATUS Status)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&Adapter->Lock));
    switch (Status)
    {
        case NDIS_STATUS_MEDIA_CONNECT:
        case NDIS_STATUS_MEDIA_DISCONNECT:
            Adapter->MediaConnected = Status == NDIS_STATUS_MEDIA_CONNECT;
            break;
        case NDIS_STATUS_RESET_START:
        case NDIS_STATUS_RESET_END:
            Adapter->Resetting = Status == NDIS_STATUS_RESET_START;
            break;
        default:
            ASSERT(Status == NDIS_STATUS_SUCCESS);
            break;
    }
    return Adapter->MediaConnected && !Adapter->Resetting && !Adapter->Paused && !Adapter->Closing;
}
