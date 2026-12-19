/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Alpha-channel synthesis from icon masks for tray icons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static __inline BOOL
TrayIconBufferHasAlpha(
    _In_reads_(PixelCount) const ULONG *Pixels,
    _In_ SIZE_T PixelCount)
{
    SIZE_T i;

    for (i = 0; i < PixelCount; i++)
    {
        if (Pixels[i] & 0xFF000000)
            return TRUE;
    }
    return FALSE;
}

static __inline BOOL
TrayIconApplyMaskToAlpha(
    _Inout_updates_(PixelCount) ULONG *ColorPixels,
    _In_reads_(PixelCount) const ULONG *MaskPixels,
    _In_ SIZE_T PixelCount)
{
    SIZE_T i;

    if (!ColorPixels || !MaskPixels)
        return FALSE;
    if (TrayIconBufferHasAlpha(ColorPixels, PixelCount))
        return TRUE;

    for (i = 0; i < PixelCount; i++)
    {
        if ((MaskPixels[i] & 0x00FFFFFF) && (ColorPixels[i] & 0x00FFFFFF))
            return FALSE;
    }

    for (i = 0; i < PixelCount; i++)
    {
        if ((MaskPixels[i] & 0x00FFFFFF) == 0)
            ColorPixels[i] |= 0xFF000000;
        else
            ColorPixels[i] = 0;
    }
    return TRUE;
}
