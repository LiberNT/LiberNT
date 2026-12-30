/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Boot start drivers of a control set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

ULONG
OslFindControlSet(
    _In_ PRG_HIVE Hive);

BOOLEAN
OslListBootDrivers(
    _In_ PRG_HIVE Hive,
    _In_ ULONG ControlSet,
    _In_ ULONG BootFlags,
    _In_opt_ PCWSTR FileSystem,
    _Inout_ PLIST_ENTRY Head);
