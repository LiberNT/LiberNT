/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The state bits of a window belong to win32k
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"
#include <versionhelpers.h>

START_TEST(WindowStateCall)
{
    static const UINT Bits[] = { MAKELONG(5, 0), MAKELONG(18, 0), MAKELONG(5, 1) };
    ROS_WINDOWINFO Before, After;
    HWND Window;
    UINT i;

    if (!IsReactOS())
    {
        skip("Windows has no such routine\n");
        return;
    }
    Window = CreateWindowExW(0, L"Static", L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    ok(NtUserCallHwndParam(Window, (DWORD_PTR)&Before, HWNDPARAM_ROUTINE_ROS_GETWINDOWINFO) != 0, "no information\n");
    for (i = 0; i < _countof(Bits); i++)
    {
        NtUserCallHwndParam(Window, Bits[i], HWNDPARAM_ROUTINE_SETWINDOWSTATE);
        NtUserCallHwndParam(Window, (DWORD_PTR)&After, HWNDPARAM_ROUTINE_ROS_GETWINDOWINFO);
        ok(After.state == Before.state, "bit %x: state %lx, was %lx\n", Bits[i], After.state, Before.state);
        ok(After.state2 == Before.state2, "bit %x: state2 %lx, was %lx\n", Bits[i], After.state2, Before.state2);
        NtUserCallHwndParam(Window, Bits[i], HWNDPARAM_ROUTINE_CLEARWINDOWSTATE);
    }
    NtUserCallHwndParam(Window, MAKELONG(10, 1), HWNDPARAM_ROUTINE_CLEARWINDOWSTATE);
    NtUserCallHwndParam(Window, (DWORD_PTR)&After, HWNDPARAM_ROUTINE_ROS_GETWINDOWINFO);
    ok(After.state2 == Before.state2, "state2 %lx, was %lx\n", After.state2, Before.state2);
    DestroyWindow(Window);
}
