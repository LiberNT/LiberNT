/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs the test driver of bdasup.sys, which is a driver of its own because it cannot be loaded without that library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "KsBda.h"

START_TEST(KsBda)
{
    const DWORD Error = KmtLoadAndOpenDriver(L"KsBda", TRUE);

    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    KmtSendToDriver(IOCTL_BDA_TEST);
    KmtCloseDriver();
    KmtUnloadDriver();
}
