/*
 * PROJECT:     LiberNT Disk Management
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Sidebar theme color selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static __inline VOID
DuComputeSidebarColors(
    _In_ BOOL Glass,
    _In_ COLORREF WindowColor,
    _In_ COLORREF TextColor,
    _Out_ COLORREF *BkColor,
    _Out_ COLORREF *OutTextColor)
{
    if (!BkColor || !OutTextColor)
        return;

    if (Glass)
    {
        *BkColor = RGB(0, 0, 0);
        *OutTextColor = (TextColor == RGB(0, 0, 0)) ? RGB(1, 1, 1) : TextColor;
    }
    else
    {
        *BkColor = WindowColor;
        *OutTextColor = TextColor;
    }
}
