/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Graphics kernel hand-over of win32k, user-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define IOCTL_TEST_HANDOVER 1

START_TEST(DxgkWin32kHandOver)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"DxgkWin32kHandOver", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    Error = KmtSendToDriver(IOCTL_TEST_HANDOVER);
    ok_eq_int(Error, ERROR_SUCCESS);
    KmtCloseDriver();
    KmtUnloadDriver();
}
