/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the audio services have in common
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WIN32_NO_STATUS
#include <windows.h>
#include <winsvc.h>

/* Provided by each service; Start returns a Windows error code */
extern const WCHAR AudioServiceName[];
DWORD AudioServiceStart(VOID);
VOID AudioServiceStop(VOID);
VOID AudioServiceUpdate(VOID);
