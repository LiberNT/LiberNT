/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides how the Direct3D compositor lays out its outputs
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

static __inline BOOL
DwmGpuSameRect(const RECT *A, const RECT *B)
{
    return A->left == B->left && A->top == B->top && A->right == B->right && A->bottom == B->bottom;
}

/* Canvas[0] is the primary monitor's part of the canvas, then each other monitor in order. */
static __inline BOOL
DwmGpuLayoutKept(LONG Width, LONG Height, LONG NewWidth, LONG NewHeight, const RECT *Output, const WCHAR *OutputDevice,
                 const RECT *Extras, const WCHAR (*ExtraDevices)[CCHDEVICENAME], ULONG ExtraCount,
                 const RECT *Canvas, const WCHAR (*CanvasDevices)[CCHDEVICENAME], ULONG CanvasCount)
{
    ULONG Index;

    if (Width != NewWidth || Height != NewHeight || CanvasCount == 0 || CanvasCount - 1 != ExtraCount ||
        !DwmGpuSameRect(Output, &Canvas[0]) || lstrcmpiW(OutputDevice, CanvasDevices[0]) != 0)
        return FALSE;
    for (Index = 0; Index < ExtraCount; ++Index)
    {
        if (!DwmGpuSameRect(&Extras[Index], &Canvas[Index + 1]) ||
            lstrcmpiW(ExtraDevices[Index], CanvasDevices[Index + 1]) != 0)
            return FALSE;
    }
    return TRUE;
}

/* Duplicated displays are one monitor: an adapter scans the main display out only when the output it lists is that display. */
static __inline BOOL
DwmGpuScansOutMainDisplay(BOOL ScansOut, const WCHAR *OutputDevice, const WCHAR *MainDevice)
{
    return ScansOut && lstrcmpiW(OutputDevice, MainDevice) == 0;
}

/* A GPU with its own memory composes a main display it lists but does not scan out, and that display's adapter presents a copy */
static __inline BOOL
DwmGpuComposesForScanoutDevice(BOOL ScansOut, ULONGLONG DedicatedVideoMemory)
{
    return !ScansOut && DedicatedVideoMemory != 0;
}

/* A monitor of an adapter that cannot render, such as Basic Display, or that has no Direct3D driver is composed by the software renderer. */
static __inline BOOL
DwmGpuOutputNeedsSoftwareRenderer(BOOL AdapterTypeKnown, BOOL RenderSupported, BOOL HasDriver)
{
    return !HasDriver || (AdapterTypeKnown && !RenderSupported);
}

static __inline const char *
DwmGpuBackendName(BOOL Software, BOOL RenderSupported)
{
    if (Software)
        return "software";
    return RenderSupported ? "hardware" : "unknown";
}
