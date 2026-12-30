/*
 * PROJECT:     LiberNT network debugger
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which board a cable debugger input packet is for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define KDNET_INPUT_TAG         "LNKD"
#define KDNET_INPUT_TAG_SIZE    4
#define KDNET_INPUT_MAC_SIZE    6
#define KDNET_INPUT_HEADER_SIZE (KDNET_INPUT_TAG_SIZE + KDNET_INPUT_MAC_SIZE)

BOOLEAN
KdNetInputForThisNic(
    _In_reads_(KDNET_INPUT_MAC_SIZE) const UCHAR *FrameDestination,
    _In_reads_(KDNET_INPUT_MAC_SIZE) const UCHAR *Self,
    _In_reads_bytes_(Length) const UCHAR *Payload,
    _In_ ULONG Length,
    _Out_ const UCHAR **Data,
    _Out_ PULONG DataLength);
