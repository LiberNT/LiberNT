/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Filtering Platform stream helpers
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "wfp.h"

static
VOID
WfpFreeCloneChain(
    _In_opt_ PNET_BUFFER_LIST NetBufferList,
    _In_ ULONG FreeCloneFlags)
{
    while (NetBufferList != NULL)
    {
        PNET_BUFFER_LIST Next = NET_BUFFER_LIST_NEXT_NBL(NetBufferList);
        NdisFreeCloneNetBufferList(NetBufferList, FreeCloneFlags);
        NetBufferList = Next;
    }
}

/*
 * Computes the offset, relative to the start of the net buffer data, of the
 * byte located by the (mdl, mdlOffset) pair of an FWPS_STREAM_DATA_OFFSET0.
 * Per the WDK the combination of netBufferList, netBuffer, mdl and mdlOffset
 * provides the location of the first byte of the data of interest; mdlOffset
 * is the byte offset from the beginning of the MDL pointed to by mdl.
 * Returns TRUE when the MDL is part of the net buffer chain.
 */
static
BOOLEAN
WfpStreamByteOffsetInNetBuffer(
    _In_ const NET_BUFFER *NetBuffer,
    _In_ const MDL *Mdl,
    _In_ UINT32 MdlOffset,
    _Out_ ULONG *Offset)
{
    ULONG ChainPosition = 0;
    const MDL *Current;

    for (Current = NetBuffer->MdlChain; Current != NULL; Current = Current->Next)
    {
        if (Current == Mdl)
        {
            ULONG ByteChainPosition = ChainPosition + MdlOffset;
            if (ByteChainPosition < NET_BUFFER_DATA_OFFSET(NetBuffer))
            {
                return FALSE;
            }
            *Offset = ByteChainPosition - NET_BUFFER_DATA_OFFSET(NetBuffer);
            return TRUE;
        }
        ChainPosition += Current->ByteCount;
    }
    return FALSE;
}

/*
 * Clones the whole NET_BUFFER_LIST chain of the stream and trims it to the
 * [dataOffset, dataOffset + dataLength) window so the clone can be passed to
 * FwpsStreamInjectAsync0. The start byte is located through the documented
 * (netBufferList, netBuffer, mdl, mdlOffset) tuple.
 *
 * Black-box note (Windows 11 10.0.26300): a fully zeroed dataOffset makes
 * Windows return STATUS_FWP_NULL_POINTER; the individual fields are the
 * documented byte locator, so all three pointers are validated here.
 */
NTSTATUS
NTAPI
FwpsCloneStreamData0(
    _Inout_ FWPS_STREAM_DATA0 *calloutStreamData,
    _In_opt_ NDIS_HANDLE netBufferListPoolHandle,
    _In_opt_ NDIS_HANDLE netBufferPoolHandle,
    _In_ ULONG allocateCloneFlags,
    _Outptr_ NET_BUFFER_LIST **netBufferListChain)
{
    PNET_BUFFER_LIST SourceNetBufferList;
    PNET_BUFFER_LIST CloneChain = NULL;
    PNET_BUFFER_LIST CloneChainEnd = NULL;
    SIZE_T BytesLeft;
    BOOLEAN FoundStart;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (calloutStreamData == NULL || netBufferListChain == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }

    *netBufferListChain = NULL;
    if (allocateCloneFlags != 0)
    {
        return STATUS_FWP_INVALID_PARAMETER;
    }
    if (calloutStreamData->netBufferListChain == NULL ||
        calloutStreamData->dataOffset.netBufferList == NULL ||
        calloutStreamData->dataOffset.netBuffer == NULL ||
        calloutStreamData->dataOffset.mdl == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }

    BytesLeft = calloutStreamData->dataLength;
    FoundStart = FALSE;

    for (SourceNetBufferList = calloutStreamData->netBufferListChain;
         SourceNetBufferList != NULL;
         SourceNetBufferList = NET_BUFFER_LIST_NEXT_NBL(SourceNetBufferList))
    {
        PNET_BUFFER_LIST CloneNetBufferList;
        PNET_BUFFER SourceNetBuffer;
        PNET_BUFFER CloneNetBuffer;

        CloneNetBufferList = NdisAllocateCloneNetBufferList(SourceNetBufferList,
                                                            netBufferListPoolHandle,
                                                            netBufferPoolHandle,
                                                            0);
        if (CloneNetBufferList == NULL)
        {
            WfpFreeCloneChain(CloneChain, 0);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        CloneNetBufferList->Next = NULL;
        if (CloneChainEnd != NULL)
        {
            CloneChainEnd->Next = CloneNetBufferList;
        }
        else
        {
            CloneChain = CloneNetBufferList;
        }
        CloneChainEnd = CloneNetBufferList;

        SourceNetBuffer = NET_BUFFER_LIST_FIRST_NB(SourceNetBufferList);
        CloneNetBuffer = NET_BUFFER_LIST_FIRST_NB(CloneNetBufferList);
        while (SourceNetBuffer != NULL && CloneNetBuffer != NULL)
        {
            if (!FoundStart)
            {
                if (SourceNetBufferList == calloutStreamData->dataOffset.netBufferList &&
                    SourceNetBuffer == calloutStreamData->dataOffset.netBuffer)
                {
                    ULONG ByteOffset;
                    ULONG Advance;

                    if (!WfpStreamByteOffsetInNetBuffer(CloneNetBuffer,
                                                        calloutStreamData->dataOffset.mdl,
                                                        calloutStreamData->dataOffset.mdlOffset,
                                                        &ByteOffset))
                    {
                        WfpFreeCloneChain(CloneChain, 0);
                        return STATUS_FWP_INVALID_PARAMETER;
                    }
                    Advance = min(ByteOffset, NET_BUFFER_DATA_LENGTH(CloneNetBuffer));
                    NdisAdvanceNetBufferDataStart(CloneNetBuffer, Advance, FALSE, NULL);
                    FoundStart = TRUE;
                }
                else
                {
                    CloneNetBuffer->DataLength = 0;
                }
            }

            if (FoundStart)
            {
                if (BytesLeft == 0)
                {
                    CloneNetBuffer->DataLength = 0;
                }
                else if (NET_BUFFER_DATA_LENGTH(CloneNetBuffer) > BytesLeft)
                {
                    CloneNetBuffer->DataLength = (ULONG)BytesLeft;
                    BytesLeft = 0;
                }
                else
                {
                    BytesLeft -= NET_BUFFER_DATA_LENGTH(CloneNetBuffer);
                }
            }

            SourceNetBuffer = NET_BUFFER_NEXT_NB(SourceNetBuffer);
            CloneNetBuffer = NET_BUFFER_NEXT_NB(CloneNetBuffer);
        }
    }

    if (!FoundStart)
    {
        WfpFreeCloneChain(CloneChain, 0);
        return STATUS_FWP_INVALID_PARAMETER;
    }

    *netBufferListChain = CloneChain;
    return STATUS_SUCCESS;
}

VOID
NTAPI
FwpsDiscardClonedStreamData0(
    _Inout_ NET_BUFFER_LIST *netBufferListChain,
    _In_ UINT32 allocateCloneFlags,
    _In_ BOOLEAN dispatchLevel)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(dispatchLevel == FALSE || KeGetCurrentIrql() == DISPATCH_LEVEL);

    UNREFERENCED_PARAMETER(dispatchLevel);
    WfpFreeCloneChain(netBufferListChain, allocateCloneFlags);
}

/*
 * Behavior pinned black-box on Windows 11 10.0.26300 (kernel probe, real
 * NET_BUFFER_LIST chains):
 * - NULL packet list or output pointer: STATUS_FWP_NULL_POINTER.
 * - Both direction bits set (queryFlags & INVALID_MASK) == INVALID_MASK:
 *   STATUS_FWP_INVALID_FLAGS. Every other flag combination is accepted,
 *   including no direction bit and any of the high bits set by the
 *   documented FWPS_PACKET_LIST_INFORMATION_QUERY_ALL_INBOUND/OUTBOUND
 *   macros (0xfffffffd/0xfffffffe).
 * - QUERY_IPSEC with no IPsec state on the packet: ipsecInformation is
 *   zeroed. The field is left untouched when QUERY_IPSEC is not set.
 * - QUERY_FWP on a packet that carries no WFP injection metadata:
 *   fwpInformation is NOT written at all (input pattern preserved).
 */
NTSTATUS
NTAPI
FwpsGetPacketListSecurityInformation0(
    _In_ NET_BUFFER_LIST *packetList,
    _In_ UINT32 queryFlags,
    _Inout_ FWPS_PACKET_LIST_INFORMATION0 *packetInformation)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (packetList == NULL || packetInformation == NULL)
    {
        return STATUS_FWP_NULL_POINTER;
    }

    if ((queryFlags & FWPS_PACKET_LIST_INFORMATION_QUERY_INVALID_MASK) ==
        FWPS_PACKET_LIST_INFORMATION_QUERY_INVALID_MASK)
    {
        return STATUS_FWP_INVALID_FLAGS;
    }

    if (queryFlags & FWPS_PACKET_LIST_INFORMATION_QUERY_IPSEC)
    {
        /* LiberNT has no IPsec datapath state to report: Windows reports
         * absence of IPsec information as zeroes, not as an error. */
        RtlZeroMemory(&packetInformation->ipsecInformation,
                      sizeof(packetInformation->ipsecInformation));
    }

    if (queryFlags & FWPS_PACKET_LIST_INFORMATION_QUERY_FWP)
    {
        /* Windows leaves fwpInformation untouched for packets that carry
         * no WFP injection metadata; only packets the WFP datapath tracks
         * get their reinjection state reported. */
        if (WfpPacketIsInjected(packetList))
        {
            packetInformation->fwpInformation.isReinjected = 1;
        }
    }
    return STATUS_SUCCESS;
}
