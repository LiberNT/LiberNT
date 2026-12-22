/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether a server answers and the size of its shares, without waiting for it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _NET_REACH
{
    NetReachUnknown,
    NetReachOnline,
    NetReachOffline
} NET_REACH;

typedef struct _NET_STATE
{
    ULONGLONG TotalBytes;
    ULONGLONG FreeBytes;
    NET_REACH Reach;
} NET_STATE, *PNET_STATE;

/* Name is \\server or \\server\share. FALSE until there is an answer: views are told with SHCNE_FREESPACE, for no drive */
BOOL NetGetState(_In_ PCWSTR Name, _Out_ PNET_STATE State);

#ifdef __cplusplus
}
#endif
