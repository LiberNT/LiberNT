/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WSK datagram sockets, user-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#include "wskdatagram.h"

START_TEST(WskDatagram)
{
    DWORD Error = KmtLoadAndOpenDriver(L"WskDatagram", TRUE);

    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    Error = KmtSendToDriver(IOCTL_WSKDATAGRAM_RUN);
    ok_eq_int(Error, ERROR_SUCCESS);
    KmtCloseDriver();
    KmtUnloadDriver();
}
