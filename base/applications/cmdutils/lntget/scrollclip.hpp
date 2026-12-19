/*
 * PROJECT:     LiberNT package manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hides the system scroll bar of a control behind its window region
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>

namespace lntget
{

bool ClipWindow(HWND window, int width, int height);
bool PlaceWithoutScrollBar(HWND target, HWND replacement, const RECT &rect);

} // namespace lntget
