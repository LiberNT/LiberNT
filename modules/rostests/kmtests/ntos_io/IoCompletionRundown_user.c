/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Loads the driver that completes requests to completion ports run down before them
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <kmt_test.h>
#include "IoCompletionRundown.h"

START_TEST(IoCompletionRundown)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IoCompletionRundown", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    Error = KmtSendToDriver(IO_COMPLETION_RUNDOWN_RUN);
    ok_eq_int(Error, ERROR_SUCCESS);

    KmtCloseDriver();
    KmtUnloadDriver();
}
