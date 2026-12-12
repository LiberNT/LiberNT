/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SetProcessWindowStation must reject a NULL window-station handle
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "precomp.h"

START_TEST(WindowStationNull)
{
    HWINSTA OriginalWinSta;
    HWINSTA CurrentWinSta;
    HKL Layout;
    HKL PreviousLayout;
    DWORD Error;
    BOOL Ret;

    OriginalWinSta = GetProcessWindowStation();
    ok(OriginalWinSta != NULL, "GetProcessWindowStation returned %p, error %lu\n",
       OriginalWinSta, GetLastError());
    if (!OriginalWinSta)
    {
        skip("no original process window station\n");
        return;
    }

    Layout = GetKeyboardLayout(0);
    ok(Layout != NULL, "GetKeyboardLayout returned %p\n", Layout);

    SetLastError(ERROR_SUCCESS);
    PreviousLayout = ActivateKeyboardLayout(Layout, KLF_REORDER);
    Error = GetLastError();
    trace("baseline ActivateKeyboardLayout returned %p, error %lu\n", PreviousLayout, Error);

    SetLastError(ERROR_SUCCESS);
    Ret = SetProcessWindowStation((HWINSTA)(ULONG_PTR)1);
    Error = GetLastError();
    ok(!Ret, "SetProcessWindowStation((HWINSTA)1) returned %d\n", Ret);
    ok(Error == ERROR_INVALID_HANDLE, "invalid-handle error is %lu\n", Error);
    CurrentWinSta = GetProcessWindowStation();
    ok(CurrentWinSta == OriginalWinSta,
       "invalid handle changed the window station from %p to %p\n", OriginalWinSta, CurrentWinSta);

    SetLastError(ERROR_SUCCESS);
    Ret = SetProcessWindowStation(NULL);
    Error = GetLastError();
    ok(!Ret, "SetProcessWindowStation(NULL) returned %d\n", Ret);
    ok(Error == ERROR_INVALID_HANDLE, "NULL-handle error is %lu\n", Error);

    CurrentWinSta = GetProcessWindowStation();
    ok(CurrentWinSta == OriginalWinSta,
       "NULL changed the window station from %p to %p\n", OriginalWinSta, CurrentWinSta);

    if (Ret)
    {
        SetLastError(ERROR_SUCCESS);
        PreviousLayout = ActivateKeyboardLayout(Layout, KLF_REORDER);
        Error = GetLastError();
        trace("ActivateKeyboardLayout after NULL window station returned %p, error %lu\n",
              PreviousLayout, Error);

        ok(SetProcessWindowStation(OriginalWinSta),
           "failed to restore the original window station, error %lu\n", GetLastError());
    }
}
