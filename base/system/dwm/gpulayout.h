/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides whether the Direct3D compositor's outputs still match the monitor layout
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
DwmGpuLayoutKept(LONG Width, LONG Height, LONG NewWidth, LONG NewHeight, const RECT *Output,
                 const RECT *Extras, ULONG ExtraCount, const RECT *Canvas, ULONG CanvasCount)
{
    ULONG Index;

    if (Width != NewWidth || Height != NewHeight || CanvasCount == 0 || CanvasCount - 1 != ExtraCount ||
        !DwmGpuSameRect(Output, &Canvas[0]))
        return FALSE;
    for (Index = 0; Index < ExtraCount; ++Index)
    {
        if (!DwmGpuSameRect(&Extras[Index], &Canvas[Index + 1]))
            return FALSE;
    }
    return TRUE;
}
