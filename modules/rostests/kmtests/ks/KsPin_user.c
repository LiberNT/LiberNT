/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode part of the streaming pin lifetime tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include "KsPin.h"

static
VOID
RunPinTest(
    _In_ DWORD ControlCode)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"KsPin", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    KmtSendToDriver(ControlCode);
    KmtCloseDriver();
    KmtUnloadDriver();
}

START_TEST(KsPinInstances)
{
    RunPinTest(IOCTL_PIN_INSTANCES);
}

START_TEST(KsPinKeepsFilter)
{
    RunPinTest(IOCTL_PIN_KEEPS_FILTER);
}
