/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     NETIO interface table exports, user-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <kmt_test.h>

#include "iftable.h"

START_TEST(IfTable)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IfTable", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
    {
        return;
    }

    Error = KmtSendToDriver(IOCTL_IFTABLE_RUN);
    ok_eq_int(Error, ERROR_SUCCESS);

    KmtCloseDriver();
    KmtUnloadDriver();
}
