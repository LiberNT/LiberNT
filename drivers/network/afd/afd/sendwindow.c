/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resize a socket send window after its transport request releases the backing pages
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "afd.h"

VOID
AfdApplySendWindow(PAFD_FCB FCB)
{
    if (!FCB->PendingSendWindow || FCB->SendIrp.InFlightRequest ||
        FCB->Send.BytesUsed > FCB->PendingSendWindowSize * 2)
        return;
    if (FCB->Send.Window)
    {
        RtlCopyMemory(FCB->PendingSendWindow, FCB->Send.Window, FCB->Send.BytesUsed);
        ExFreePoolWithTag(FCB->Send.Window, TAG_AFD_DATA_BUFFER);
    }
    FCB->Send.Size = FCB->PendingSendWindowSize;
    FCB->Send.Window = FCB->PendingSendWindow;
    FCB->PendingSendWindow = NULL;
    FCB->PendingSendWindowSize = 0;
}

NTSTATUS
AfdSetSendWindowSize(PAFD_FCB FCB, ULONG Size)
{
    PCHAR Replacement = NULL;
    if (!Size || Size >= 0xffff || FCB->PendingSendWindowSize == Size)
        return STATUS_SUCCESS;
    if (Size != FCB->Send.Size)
    {
        Replacement = ExAllocatePoolWithTag(PagedPool, Size * 2, TAG_AFD_DATA_BUFFER);
        if (!Replacement)
            return STATUS_NO_MEMORY;
    }
    if (FCB->PendingSendWindow)
        ExFreePoolWithTag(FCB->PendingSendWindow, TAG_AFD_DATA_BUFFER);
    FCB->PendingSendWindow = Replacement;
    FCB->PendingSendWindowSize = Replacement ? Size : 0;
    AfdApplySendWindow(FCB);
    return STATUS_SUCCESS;
}
