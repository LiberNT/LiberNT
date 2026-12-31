/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resize a socket send window after its transport request releases the backing pages
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "afd.h"
#include "window.h"

/* Limit the two-window allocation to twice the largest connected stream
 * request verified by afd_apitest tcpbuffers on Windows 11. */
#define AFD_MAX_STREAM_SEND_WINDOW (1024UL * 1024)

/* Keep only a bounded set of active socket buffers resident. Each allocation
 * carries its own charge so a resize can retire the old window only after
 * the transport has released it. The charge includes pool page rounding. */
#define AFD_RESIDENT_WINDOW_LIMIT (32 * 1024 * 1024)
static volatile LONG AfdResidentWindowBytes;

typedef union _AFD_WINDOW_HEADER
{
    struct
    {
        LONG Charge;
        AFD_RECEIVE_STATE Receive;
    };
    unsigned char Alignment[SYSTEM_CACHE_ALIGNMENT_SIZE];
} AFD_WINDOW_HEADER, *PAFD_WINDOW_HEADER;

static VOID
AfdReturnWindowCharge(LONG Charge)
{
    LONG Remaining;

    ASSERT(Charge > 0);
    Remaining = InterlockedAdd(&AfdResidentWindowBytes, -Charge);
    ASSERT(Remaining >= 0);
    ASSERT(Remaining <= AFD_RESIDENT_WINDOW_LIMIT - Charge);
}

PCHAR
AfdNewWindow(ULONG Size)
{
    PAFD_WINDOW_HEADER Header;
    SIZE_T Bytes;
    LONG Used, Previous, Charge;

    Bytes = sizeof(*Header) + Size;
    Charge = (LONG)ROUND_TO_PAGES(Bytes);
    Used = ReadAcquire(&AfdResidentWindowBytes);
    while (Used <= AFD_RESIDENT_WINDOW_LIMIT - Charge)
    {
        ASSERT(Used >= 0);
        Previous = InterlockedCompareExchange(&AfdResidentWindowBytes, Used + Charge, Used);
        if (Previous == Used)
        {
            Header = ExAllocatePoolWithTag(NonPagedPoolNx, Bytes, TAG_AFD_DATA_BUFFER);
            if (Header)
            {
                Header->Charge = Charge;
                Header->Receive = (AFD_RECEIVE_STATE){ 0 };
                return (PCHAR)(Header + 1);
            }
            AfdReturnWindowCharge(Charge);
            break;
        }
        Used = Previous;
    }

    Header = ExAllocatePoolWithTag(PagedPool, Bytes, TAG_AFD_DATA_BUFFER);
    if (!Header)
        return NULL;
    Header->Charge = 0;
    Header->Receive = (AFD_RECEIVE_STATE){ 0 };
    return (PCHAR)(Header + 1);
}

PCHAR
AfdAllocateWindow(ULONG Size)
{
    return Size && Size <= AFD_MAX_STREAM_SEND_WINDOW * 2 ? AfdNewWindow(Size) : NULL;
}

PAFD_RECEIVE_STATE
AfdWindowReceiveState(PCHAR Window)
{
    ASSERT(Window != NULL);
    return &((PAFD_WINDOW_HEADER)Window)[-1].Receive;
}

BOOLEAN
AfdWindowResident(PCHAR Window)
{
    ASSERT(Window != NULL);
    return ((PAFD_WINDOW_HEADER)Window)[-1].Charge != 0;
}

VOID
AfdFreeWindow(PCHAR Window)
{
    PAFD_WINDOW_HEADER Header;
    LONG Charge;

    ASSERT(Window != NULL);
    Header = (PAFD_WINDOW_HEADER)Window - 1;
    Charge = Header->Charge;
    ExFreePoolWithTag(Header, TAG_AFD_DATA_BUFFER);
    if (Charge)
        AfdReturnWindowCharge(Charge);
}

VOID
AfdApplySendWindow(PAFD_FCB FCB)
{
    if (!FCB->PendingSendWindow || FCB->SendIrp.InFlightRequest)
        return;

    /* The old window of a closed socket, which the transport has given back */
    if (!FCB->PendingSendWindowSize)
    {
        AfdFreeWindow(FCB->PendingSendWindow);
        FCB->PendingSendWindow = NULL;
        return;
    }
    if (FCB->Send.BytesUsed > FCB->PendingSendWindowSize * 2)
        return;
    ASSERT(FCB->PendingSendWindowSize <= AFD_MAX_STREAM_SEND_WINDOW);
    ASSERT(FCB->Send.Window || !FCB->Send.BytesUsed);
    if (FCB->Send.Window)
    {
        RtlCopyMemory(FCB->PendingSendWindow, FCB->Send.Window, FCB->Send.BytesUsed);
        AfdFreeWindow(FCB->Send.Window);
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
    if (!Size || Size > AFD_MAX_STREAM_SEND_WINDOW ||
        ((FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) && Size >= 0xffff) ||
        FCB->PendingSendWindowSize == Size)
        return STATUS_SUCCESS;
    if (Size != FCB->Send.Size)
    {
        Replacement = AfdAllocateWindow(Size * 2);
        if (!Replacement)
            return STATUS_NO_MEMORY;
    }
    if (FCB->PendingSendWindow)
        AfdFreeWindow(FCB->PendingSendWindow);
    FCB->PendingSendWindow = Replacement;
    FCB->PendingSendWindowSize = Replacement ? Size : 0;
    AfdApplySendWindow(FCB);
    return STATUS_SUCCESS;
}
