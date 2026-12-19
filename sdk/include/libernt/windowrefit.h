/*
 * PROJECT:     LiberNT window manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The private call that has a maximized window placed again by the work area of its monitor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define ROS_REFIT_MAXIMIZED 0x1018

#ifdef __cplusplus
extern "C"
#endif
DWORD_PTR NTAPI NtUserCallHwnd(HWND hWnd, DWORD Routine);
