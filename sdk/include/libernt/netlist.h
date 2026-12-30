/*
 * PROJECT:     LiberNT Network List Service
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Network profiles shared by the Network List Service and the network list manager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define NETLIST_PROFILES_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\NetworkList\\Profiles"
#define NETLIST_DEFAULT_NAME L"Network"

#define NETLIST_CREATED L"DateCreated"
#define NETLIST_LAST_CONNECTED L"DateLastConnected"

DEFINE_GUID(CLSID_NetworkListService, 0xa47979d2, 0xc419, 0x11d9, 0xa5, 0xb4, 0x00, 0x11, 0x85, 0xad, 0x2b, 0x89);
