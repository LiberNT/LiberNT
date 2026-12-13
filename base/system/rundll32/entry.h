/*
 * PROJECT:     LiberNT rundll32
 * LICENSE:     See COPYING in the top-level directory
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
