/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Commit of reserved section views mapped in session space, user-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define IOCTL_TEST_SESSION_VIEW 1
#define IOCTL_TEST_SESSION_VIEW_COMMITTED 2

static
VOID
RunSessionViewTest(
    _In_ ULONG ControlCode)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"MmSessionView", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    Error = KmtSendToDriver(ControlCode);
    ok_eq_int(Error, ERROR_SUCCESS);
    KmtCloseDriver();
    KmtUnloadDriver();
}

START_TEST(MmSessionView)
{
    RunSessionViewTest(IOCTL_TEST_SESSION_VIEW);
}

START_TEST(MmSessionViewCommitted)
{
    RunSessionViewTest(IOCTL_TEST_SESSION_VIEW_COMMITTED);
}
