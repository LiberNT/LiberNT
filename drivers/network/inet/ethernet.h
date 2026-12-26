/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ethernet binding parameters and media indications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _INET_OPEN
{
    NDIS_OPEN_PARAMETERS Parameters;
    NDIS_MEDIUM Medium;
    UINT Selected;
    NET_FRAME_TYPE Frames[3];
} INET_OPEN, *PINET_OPEN;

VOID
LANPrepareOpen(PINET_OPEN Open, PNDIS_STRING Name);

BOOLEAN
LANMediaState(PLAN_ADAPTER Adapter, NDIS_STATUS Status);
