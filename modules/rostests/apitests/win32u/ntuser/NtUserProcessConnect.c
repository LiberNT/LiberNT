/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     LGPL-2.0-or-later (https://spdx.org/licenses/LGPL-2.0-or-later)
 * PURPOSE:     Test for NtUserProcessConnect
 * COPYRIGHT:   Copyright 2008-2020 Timo Kreuzer
 *              Copyright 2021 Hermes Belusca-Maito
 */

#include "../win32nt.h"
#include <versionhelpers.h>

START_TEST(NtUserProcessConnect)
{
    ULONG Info[4] = { MAKELONG(0, 5) };
    ULONG Index;

    if (!IsReactOS())
    {
        skip("The parameter block is private to each system\n");
        return;
    }
    ok_ntstatus(NtUserProcessConnect(GetCurrentProcess(), Info, sizeof(Info)), STATUS_REVISION_MISMATCH);
    ok_ntstatus(NtUserProcessConnect(GetCurrentProcess(), Info, sizeof(Info) - 1), STATUS_INFO_LENGTH_MISMATCH);
    ok_ntstatus(NtUserProcessConnect(NULL, Info, sizeof(Info)), STATUS_INVALID_HANDLE);
    ok(Info[0] == MAKELONG(0, 5), "the version changed to %lx\n", Info[0]);
    for (Index = 1; Index < _countof(Info); Index++)
        ok(Info[Index] == 0, "value %lu changed to %lx\n", Index, Info[Index]);
}
