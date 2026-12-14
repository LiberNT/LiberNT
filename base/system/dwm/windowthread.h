/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Thread that owns the compositor's windows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define DWM_DRAWING_THREAD_NAME L"DWM drawing"

#ifdef __cplusplus
extern "C" {
#endif

typedef HWND (*DWM_WINDOW_CREATE)(void *Context);

BOOL DwmWindowThreadStart(void);
void DwmWindowThreadStop(void);
HWND DwmWindowThreadCreate(DWM_WINDOW_CREATE Create, void *Context);
BOOL DwmWindowThreadDestroy(HWND Window);

#ifdef __cplusplus
}
#endif
