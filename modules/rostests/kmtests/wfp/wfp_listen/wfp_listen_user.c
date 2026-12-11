/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WFP listen authorization of a WSK socket, user-mode part
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <kmt_test.h>

#include "wfp_listen.h"

static
VOID
RunWfpTest(DWORD Message)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"WfpListen", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
    {
        return;
    }

    Error = KmtSendToDriver(Message);
    ok_eq_int(Error, ERROR_SUCCESS);

    KmtCloseDriver();
    KmtUnloadDriver();
}

START_TEST(WfpListen)
{
    RunWfpTest(IOCTL_WFPLISTEN_RUN);
}

START_TEST(WfpEnumeration)
{
    RunWfpTest(IOCTL_WFPLISTEN_ENUM_CALLOUTS);
}
