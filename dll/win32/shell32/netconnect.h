/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connections to the servers and shares that the shell opens
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <winnetwk.h>
#include <lmcons.h>
#include <lmerr.h>
#include <lmapibuf.h>
#include <lmshare.h>
#include <libernt/netfolder.h>

BOOL NetSplitName(PCWSTR Name, PWSTR Root, UINT RootChars, PCWSTR *Rest);
BOOL NetIsServerName(PCWSTR Root);
DWORD NetFindServer(PCWSTR Server);
DWORD NetListShares(HWND Owner, PCWSTR Server, PSHARE_INFO_1 *Shares, PDWORD Count);
/* what the error means to the user, or nothing */
void NetErrorText(DWORD Error, PWSTR Text, DWORD Chars);
void NetShowError(HWND Owner, PCWSTR Name, DWORD Error);
