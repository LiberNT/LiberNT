/*
 * PROJECT:     LiberNT device installation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device text queries shared by CfgMgr32 and SetupAPI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

LSTATUS LntQueryDeviceText(HKEY Key, PCWSTR Name, BOOL Ansi, DWORD *Type, void *Buffer, DWORD *Size);
