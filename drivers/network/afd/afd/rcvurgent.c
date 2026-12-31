/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Urgent bytes that are received apart from the ordinary data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "receive.h"

VOID
AfdAddUrgentData(PAFD_FCB FCB, const VOID *Data, ULONG_PTR Length)
{
    ULONG_PTR Room = sizeof(FCB->OobData) - FCB->OobLength;

    if (FCB->ReceiveShutdown && IsListEmpty(&FCB->PendingIrpList[FUNCTION_RECV_OOB]))
        return;

    /* FIXME: urgent bytes beyond the room for them are lost, the connection should be aborted */
    Length = min(Length, Room);
    RtlCopyMemory(FCB->OobData + FCB->OobLength, Data, Length);
    FCB->OobLength += (UINT)Length;
    FCB->EventSelectDisabled &= ~AFD_EVENT_OOB_RECEIVE;
}

BOOLEAN
AfdGiveUrgentData(PAFD_FCB FCB, PIRP Irp, PNTSTATUS Status)
{
    PAFD_RECV_INFO Request = GetLockedData(Irp, IoGetCurrentIrpStackLocation(Irp));
    PAFD_MAPBUF Map = (PAFD_MAPBUF)(Request->BufferArray + Request->BufferCount);
    UINT Copied;

    if (!FCB->OobLength)
    {
        *Status = FCB->LastReceiveStatus;
        return AfdStreamEnded(FCB);
    }
    if (!AfdMapBuffers(Map, Request->BufferCount))
    {
        *Status = STATUS_INSUFFICIENT_RESOURCES;
        return TRUE;
    }

    Copied = AfdCopyToBuffers(Request->BufferArray, Map, Request->BufferCount, 0, FCB->OobData, FCB->OobLength);
    if (!(Request->TdiFlags & TDI_RECEIVE_PEEK) && Copied)
    {
        FCB->OobLength -= Copied;
        RtlMoveMemory(FCB->OobData, FCB->OobData + Copied, FCB->OobLength);

        /* There is room for the next urgent byte again */
        AfdWindowReceiveState(FCB->Recv.Window)->MoreBehind = FALSE;
    }
    Irp->IoStatus.Information = Copied;
    *Status = STATUS_RECEIVE_EXPEDITED;
    return TRUE;
}
