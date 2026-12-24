/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Act on a Remote Desktop client warning once it is painted, and read its banner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>

typedef void (*BANNER_ACTION)(HWND window);

BOOL BannerHooksStart(void);
void BannerHooksStop(void);
void BannerAfterPaint(HWND window, BANNER_ACTION action);
void BannerPixels(HWND window, int banner, COLORREF *icon, COLORREF *beside);
void ExpectBanner(COLORREF icon, COLORREF beside);
