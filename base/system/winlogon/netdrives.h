/*
 * PROJECT:     LiberNT Winlogon
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network drives of the user come back in the background
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

typedef struct _NETWORK_DRIVES
{
    struct _NETWORK_RESTORE *Restore;
    HANDLE Thread;
} NETWORK_DRIVES, *PNETWORK_DRIVES;

/* Never waits: neither for the network service nor for a server */
BOOL NetworkDrivesStart(_Out_ PNETWORK_DRIVES Drives, _In_ HANDLE Token);
/* Waits for a server that does not answer only up to a limit */
VOID NetworkDrivesStop(_Inout_ PNETWORK_DRIVES Drives);
VOID NetworkDrivesClose(_Inout_ PNETWORK_DRIVES Drives, _In_ LPTHREAD_START_ROUTINE EndPrograms,
                        _In_opt_ LPSECURITY_ATTRIBUTES Security, _In_opt_ HANDLE Token);
