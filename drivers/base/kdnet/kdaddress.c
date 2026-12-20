/*
 * PROJECT:     LiberNT network debugger
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which board a cable debugger input packet is for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "kdaddress.h"

static const UCHAR KdpEveryNic[KDNET_INPUT_MAC_SIZE] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

/*
 * Input carries the tag and the MAC of the debugger port it is for, all ones for every board.
 * Input without the tag is taken only from a frame sent to this port's own MAC.
 */
BOOLEAN
KdNetInputForThisNic(
    _In_reads_(KDNET_INPUT_MAC_SIZE) const UCHAR *FrameDestination,
    _In_reads_(KDNET_INPUT_MAC_SIZE) const UCHAR *Self,
    _In_reads_bytes_(Length) const UCHAR *Payload,
    _In_ ULONG Length,
    _Out_ const UCHAR **Data,
    _Out_ PULONG DataLength)
{
    const UCHAR *Target;

    ASSERT(FrameDestination != NULL);
    ASSERT(Self != NULL);
    ASSERT(Payload != NULL || Length == 0);

    *Data = NULL;
    *DataLength = 0;

    if (Length >= KDNET_INPUT_TAG_SIZE && RtlEqualMemory(Payload, KDNET_INPUT_TAG, KDNET_INPUT_TAG_SIZE))
    {
        if (Length < KDNET_INPUT_HEADER_SIZE)
            return FALSE;
        Target = Payload + KDNET_INPUT_TAG_SIZE;
        if (!RtlEqualMemory(Target, Self, KDNET_INPUT_MAC_SIZE) &&
            !RtlEqualMemory(Target, KdpEveryNic, KDNET_INPUT_MAC_SIZE))
        {
            return FALSE;
        }
        *Data = Payload + KDNET_INPUT_HEADER_SIZE;
        *DataLength = Length - KDNET_INPUT_HEADER_SIZE;
        return TRUE;
    }

    if (!RtlEqualMemory(FrameDestination, Self, KDNET_INPUT_MAC_SIZE))
        return FALSE;
    *Data = Payload;
    *DataLength = Length;
    return TRUE;
}
