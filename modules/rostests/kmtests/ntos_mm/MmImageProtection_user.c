/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise normal demand start and unload of the image protection fixture
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include <kmt_test.h>

START_TEST(MmImageProtection)
{
    DWORD Error = KmtLoadDriver(L"MmImageProtection", TRUE);

    ok_eq_ulong(Error, ERROR_SUCCESS);
    if (Error == ERROR_SUCCESS)
        KmtUnloadDriver();
}
