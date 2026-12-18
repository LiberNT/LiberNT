/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that allocating and freeing a console does not leak handles
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

static BOOL AllocFreeConsole(void)
{
    BOOL Ret = AllocConsole();

    FreeConsole();
    return Ret;
}

START_TEST(ConsoleAllocHandles)
{
    DWORD Before = 0, After = 0;
    int i;

    FreeConsole();
    ok(AllocFreeConsole(), "AllocConsole failed, error %lu\n", GetLastError());
    ok(GetProcessHandleCount(GetCurrentProcess(), &Before), "GetProcessHandleCount failed, error %lu\n", GetLastError());
    for (i = 0; i < 8; i++)
        ok(AllocFreeConsole(), "AllocConsole %d failed, error %lu\n", i, GetLastError());
    ok(GetProcessHandleCount(GetCurrentProcess(), &After), "GetProcessHandleCount failed, error %lu\n", GetLastError());
    ok(After <= Before, "Handle count grew from %lu to %lu over 8 consoles\n", Before, After);
    AttachConsole(ATTACH_PARENT_PROCESS);
}
