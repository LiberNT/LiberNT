/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The screen rectangle the window manager lays windows out on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

VOID W32kGetScreenRect(_Out_ PRECT Rect);
VOID W32kGetDesktopRect(_Out_ PRECT Rect);
