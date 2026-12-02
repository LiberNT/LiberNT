/*
 * PROJECT:     LiberNT rundll32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call a DLL entry point whatever stack cleanup it does
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <windef.h>

VOID
WINAPI
RunDll32CallEntryPoint(
    _In_ PVOID EntryPoint,
    _In_ HWND Window,
    _In_ HINSTANCE Instance,
    _In_ PVOID CommandLine,
    _In_ INT Show);
