/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for imm32 ImmLockClientImc/ImmUnlockClientImc
 * COPYRIGHT:   Copyright 2021 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */

#include "precomp.h"

START_TEST(clientimc)
{
    CLIENTIMC *Client, *Again;
    HWND Window;
    HIMC Context;
    LONG Count;

    SetLastError(0xbeef);
    ok(ImmLockClientImc(NULL) == NULL, "no context was locked\n");
    ok(GetLastError() == 0xbeef, "error %lu\n", GetLastError());
    ok(ImmLockClientImc((HIMC)0x1234) == NULL, "a bad context was locked\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "error %lu\n", GetLastError());

    Window = CreateWindowW(L"EDIT", L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    Context = ImmCreateContext();
    ok(Context != NULL, "ImmCreateContext failed\n");
    Client = ImmLockClientImc(Context);
    ok(Client != NULL, "ImmLockClientImc failed\n");
    if (!Client)
        return;
    Count = Client->cLockObj;
    ok_long(Client->dwFlags & (CLIENTIMC_WIDE | CLIENTIMC_DESTROY), 0);
    Again = ImmLockClientImc(Context);
    ok(Again == Client, "another client context %p, expected %p\n", Again, Client);
    ok_long(Client->cLockObj, Count + 1);
    ImmUnlockClientImc(Again);
    ok_long(Client->cLockObj, Count);

    ok(ImmLockIMC(Context) != NULL, "ImmLockIMC failed\n");
    ImmUnlockIMC(Context);
    ok_long(Client->dwFlags & CLIENTIMC_WIDE, CLIENTIMC_WIDE);

    ok(ImmDestroyContext(Context), "ImmDestroyContext failed\n");
    ok_long(Client->dwFlags & CLIENTIMC_DESTROY, CLIENTIMC_DESTROY);
    ok(ImmLockClientImc(Context) == NULL, "a destroyed context was locked\n");
    ImmUnlockClientImc(Client);
    DestroyWindow(Window);
}
