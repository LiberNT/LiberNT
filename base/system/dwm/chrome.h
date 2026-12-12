/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Independent GPU non-client window chrome and analytical border
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#pragma once

#include <windows.h>
#include <libernt/dwmframe.h>

#ifdef __cplusplus
extern "C" {
#endif

void DwmChromeResetResources(void);
BOOL DwmChromeRenderExtendedButtons(const DWM_WIN *Window, LONG OriginX, LONG OriginY);
BOOL DwmChromeRenderWindow(const DWM_WIN *Window, LONG OriginX, LONG OriginY);

#ifdef __cplusplus
}
#endif
