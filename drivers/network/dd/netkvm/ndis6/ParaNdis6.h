/*
 * NDIS 6 miniport interface of the NetKVM driver
 *
 * Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * Copyright (c) 2008-2017 Red Hat, Inc.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met :
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and / or other materials provided with the distribution.
 * 3. Neither the names of the copyright holders nor the names of their contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#pragma once

#include "ndis56common.h"

#define SEND_ENTRY_FLAG_READY       0x0001

typedef struct _tagSendEntry
{
    LIST_ENTRY          list;
    PNET_BUFFER_LIST    nbl;
    PNET_BUFFER         nb;
    NDIS_STATUS         status;
    ULONG               flags;
    ULONG               ipTransferUnit;
    union
    {
        ULONG PriorityDataLong;
        UCHAR PriorityData[4];
    };
} tSendEntry;

#define PARANDIS_NBL_PENDING(Nbl) ((PLONG)&(Nbl)->MiniportReserved[0])
#define PARANDIS_NBL_DESCRIPTOR(Nbl) (*(pIONetDescriptor *)&(Nbl)->MiniportReserved[0])

MINIPORT_SEND_NET_BUFFER_LISTS ParaNdis6_SendNetBufferLists;
MINIPORT_CANCEL_SEND ParaNdis6_CancelSend;
MINIPORT_RETURN_NET_BUFFER_LISTS ParaNdis6_ReturnNetBufferLists;
MINIPORT_OID_REQUEST ParaNdis6_OidRequest;
MINIPORT_CANCEL_OID_REQUEST ParaNdis6_CancelOidRequest;
MINIPORT_ISR ParaNdis6_MiniportISR;
MINIPORT_INTERRUPT_DPC ParaNdis6_MiniportDPC;
MINIPORT_DISABLE_INTERRUPT ParaNdis6_DisableInterrupt;
MINIPORT_ENABLE_INTERRUPT ParaNdis6_EnableInterrupt;
MINIPORT_MESSAGE_INTERRUPT ParaNdis6_MiniportMessageISR;
MINIPORT_MESSAGE_INTERRUPT_DPC ParaNdis6_MiniportMessageDPC;
MINIPORT_DISABLE_MESSAGE_INTERRUPT ParaNdis6_DisableMessageInterrupt;
MINIPORT_ENABLE_MESSAGE_INTERRUPT ParaNdis6_EnableMessageInterrupt;

NDIS_STATUS
ParaNdis6_StopSend(
    PARANDIS_ADAPTER *pContext,
    BOOLEAN bStop,
    ONPAUSECOMPLETEPROC Callback);

NDIS_STATUS
ParaNdis6_StopReceive(
    PARANDIS_ADAPTER *pContext,
    BOOLEAN bStop,
    ONPAUSECOMPLETEPROC Callback);

NDIS_STATUS
ParaNdis6_SetGeneralAttributes(
    PARANDIS_ADAPTER *pContext);
