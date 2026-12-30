/*
 * PROJECT:     LiberNT package manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hides the system scroll bar of a control behind its window region
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "scrollclip.hpp"

namespace lntget
{

bool ClipWindow(HWND window, int width, int height)
{
    HRGN region = CreateRectRgn(0, 0, width, height);
    if (!region)
        return false;
    if (SetWindowRgn(window, region, TRUE))
        return true;
    DeleteObject(region);
    return false;
}

bool PlaceWithoutScrollBar(HWND target, HWND replacement, const RECT &rect)
{
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (replacement && ClipWindow(target, width, height))
    {
        MoveWindow(target, rect.left, rect.top, width + GetSystemMetrics(SM_CXVSCROLL), height, TRUE);
        return true;
    }
    SetWindowRgn(target, nullptr, TRUE);
    MoveWindow(target, rect.left, rect.top, width, height, TRUE);
    return false;
}

} // namespace lntget
