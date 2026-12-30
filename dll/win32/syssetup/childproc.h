/*
 * PROJECT:     LiberNT System Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start a helper process on the drive letters of the installed system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

DWORD
StartProcessOnDosDevices(
    _In_ PCWSTR Application,
    _Inout_ PWSTR CommandLine,
    _In_opt_ HANDLE DosDevices,
    _Out_ PHANDLE Process);
