/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     True-alpha caption buttons for DWM window chrome
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void CDECL
DwmInvalidateCaptionTheme(void);

BOOL
DwmFrameBeginCaptionTheme(BOOL SettingsChanged);

const ULONG *
DwmFrameButtonImage(const DWM_WIN *Window, ULONG Button);

VOID
DwmFrameInterior(const DWM_WIN *Window, RECTL *Interior);

ULONG
DwmFrameButtonSignature(const DWM_WIN *Window);

BOOL
DwmFrameButtonBounds(const DWM_WIN *Window, RECTL *Bounds);

ULONG *
DwmFrameButtonAtlas(const DWM_WIN *Window, RECTL *Bounds);

#ifdef __cplusplus
}
#endif
