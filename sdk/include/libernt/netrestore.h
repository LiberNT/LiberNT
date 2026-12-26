/*
 * PROJECT:     LiberNT Multiple Provider Router
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The drives of the caller's profile come back at sign-in
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define LNT_RESTORE_CONNECTIONS_ENTRY "LntRestoreConnections"
/* running means that it takes requests */
#define LNT_NETWORK_SERVICE_NAME L"smbc"

/* Asks no server where the provider can defer that to the first use; the first error, after all drives were tried */
DWORD WINAPI LntRestoreConnections(VOID);
typedef DWORD (WINAPI *PLNT_RESTORE_CONNECTIONS)(VOID);
