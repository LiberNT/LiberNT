/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call the LiberNT win event routine with parameters that cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"
#include <versionhelpers.h>

START_TEST(NotifyWinEventCall)
{
    LONG Good[4] = { EVENT_OBJECT_NAMECHANGE, OBJID_WINDOW, CHILDID_SELF, 0 };
    PVOID Reserved;

    if (!IsReactOS())
    {
        skip("Windows has no such routine\n");
        return;
    }
    ok(NtUserCallHwndParam(NULL, (DWORD_PTR)Good, HWNDPARAM_ROUTINE_ROS_NOTIFYWINEVENT) == 0, "good parameters\n");
    Reserved = VirtualAlloc(NULL, 0x1000, MEM_RESERVE, PAGE_NOACCESS);
    ok(NtUserCallHwndParam(NULL, (DWORD_PTR)Reserved, HWNDPARAM_ROUTINE_ROS_NOTIFYWINEVENT) == 0, "reserved memory\n");
    ok(NtUserCallHwndParam(NULL, 0, HWNDPARAM_ROUTINE_ROS_NOTIFYWINEVENT) == 0, "no parameters\n");
    VirtualFree(Reserved, 0, MEM_RELEASE);
}
