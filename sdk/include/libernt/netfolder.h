/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A network folder is reachable before a window shows it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define LNT_CONNECT_NETWORK_FOLDER_ENTRY "LntConnectNetworkFolder"

/* Asks for an account where the server wants one and tells the user of any other error. A path that is not on the
 * network is none of its business: NO_ERROR. ERROR_CANCELLED when the user gave up. */
EXTERN_C DWORD WINAPI LntConnectNetworkFolder(HWND Owner, PCWSTR Path);
typedef DWORD (WINAPI *PLNT_CONNECT_NETWORK_FOLDER)(HWND Owner, PCWSTR Path);
