/*
 * PROJECT:     LiberNT 3D Text Screen Saver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Options, scene and their functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winnls.h>

#include "resource.h"

#define TEXT_LENGTH     20
#define MAXIMUM_SCREENS 16

#define MINIMUM_QUALITY 100
#define MAXIMUM_QUALITY 1000
#define MAXIMUM_SIZE    10
#define MAXIMUM_SPEED   20

typedef enum _SURFACE
{
    SurfaceSolid,
    SurfaceReflection,
    SurfaceTexture,
    SurfaceCount
} SURFACE;

typedef enum _MOTION
{
    MotionNone,
    MotionSpin,
    MotionSeesaw,
    MotionWobble,
    MotionTumble,
    MotionCount
} MOTION;

typedef struct _OPTIONS
{
    DWORD Surface;
    DWORD Specular;
    DWORD UseColor;
    DWORD UseTexture;
    DWORD UseReflection;
    DWORD Color;
    DWORD Quality;
    DWORD Size;
    DWORD Speed;
    DWORD Motion;
    DWORD ShowTime;
    DWORD DisableHardware;
    LOGFONTW Font;
    WCHAR Text[TEXT_LENGTH + 1];
    WCHAR Texture[MAX_PATH];
    WCHAR Reflection[MAX_PATH];
} OPTIONS;

VOID
LoadOptions(_In_ HINSTANCE Instance, _Out_ OPTIONS *Options);

VOID
EditOptions(_In_ HINSTANCE Instance, _In_opt_ HWND Owner);

VOID
GetRendererName(_In_ BOOL SoftwareOnly, _Out_writes_z_(Length) PWSTR Name, _In_ ULONG Length);

BOOL
StartScene(_In_ const OPTIONS *Options, _In_reads_(Count) const HWND *Windows, _In_ ULONG Count);

VOID
DrawScene(VOID);

VOID
StopScene(VOID);
