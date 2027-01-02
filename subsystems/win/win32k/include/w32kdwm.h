/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The compositor's private calls into win32k, carried by a private escape without a DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define W32K_DWM_ESCAPE 0x4B4D5744L

typedef enum _W32K_DWM_ROUTINE
{
    W32kDwmAttach = 1,
    W32kDwmGetFrame,
    W32kDwmIsEnabled,
    W32kDwmOpenSurface,
    W32kDwmDxSurface,
    W32kDwmSetBlur,
    W32kDwmSetGpuOutput,
    W32kDwmFlush,
    W32kDwmPresented,
    W32kDwmDComposition,
    W32kDwmChrome,
    W32kDwmCloak,
    W32kDwmUncloak,
    W32kDwmIsCloaked,
    W32kDwmRoutineMax
} W32K_DWM_ROUTINE;

typedef struct _W32K_DWM_CALL
{
    ULONG Routine;
    ULONG Reserved;
    ULONGLONG Param;
} W32K_DWM_CALL, *PW32K_DWM_CALL;

C_ASSERT(sizeof(W32K_DWM_CALL) == 16);
