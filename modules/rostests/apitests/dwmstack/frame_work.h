/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counters of the work the compositor does for a frame
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <libernt/dwmprof.h>
#include "../../../../base/system/dwm/compinfo.h"

typedef HRESULT (WINAPI *PROFILE_START)(ULONG *);
typedef HRESULT (WINAPI *PROFILE_STOP)(ULONG, DPT_SNAPSHOT *, ULONG);

static inline BOOL
SoftwareCompositor(VOID)
{
    DWORD Software = 0, Size = sizeof(Software);

    return RegGetValueW(HKEY_CURRENT_USER, DWM_COMPOSITION_INFO_KEY, L"Software", RRF_RT_REG_DWORD, NULL, &Software,
                        &Size) == ERROR_SUCCESS && Software != 0;
}
