/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the GDI engine in win32kbase.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _ENGINE_EXPORT_

#include "../w32kbasep.h"
#include <wingdi.h>
#include <winddi.h>
#include <pseh/pseh2.h>

#include "../../include/w32keng.h"

#define NDEBUG
#include <debug.h>

#define W32K_TAG_SURFACE 'bK3W'
#define W32K_TAG_ENGINE 'eK3W'

ULONG W32kQueryDisplayPdevs(_Out_writes_to_(Count, return) PW32K_PDEV *Pdevs, _In_ ULONG Count);
LONG W32kEngChangePdevMode(_Inout_ PW32K_PDEV Pdev, _In_ const DEVMODEW *Mode);

typedef struct _W32K_DISPLAY_PATH
{
    PW32K_PDEV Pdev;
    ULONG Flags;
    DEVMODEW Mode;
    WCHAR Device[32];
    LUID AdapterLuid;
    ULONG SourceId;
    ULONG TargetId;
} W32K_DISPLAY_PATH, *PW32K_DISPLAY_PATH;

ULONG W32kQueryDisplayPaths(_Out_writes_to_(Count, return) PW32K_DISPLAY_PATH Paths, _In_ ULONG Count);
BOOLEAN W32kPreferredDisplayMode(_In_ PW32K_PDEV Pdev, _Out_ PDEVMODEW Mode);
LONG W32kChangeDisplayMode(_In_ PCUNICODE_STRING Name, _In_opt_ const DEVMODEW *Requested, _In_ DWORD Flags);
