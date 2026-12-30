/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for ImmDisableLegacyIME
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(ImmDisableLegacyIME)
{
    BOOL (WINAPI *pImmDisableLegacyIME)(void);
    HWND Window;

    pImmDisableLegacyIME = (void *)GetProcAddress(GetModuleHandleW(L"imm32.dll"), "ImmDisableLegacyIME");
    ok(pImmDisableLegacyIME != NULL, "ImmDisableLegacyIME is missing\n");
    if (!pImmDisableLegacyIME)
        return;

    SetLastError(0xbeef);
    ok_int(pImmDisableLegacyIME(), TRUE);
    ok_int(pImmDisableLegacyIME(), TRUE);
    ok_long(GetLastError(), 0xbeef);

    Window = CreateWindowExW(0, L"EDIT", L"x", 0, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "error %lu\n", GetLastError());
    SetFocus(Window);
    SetLastError(0xbeef);
    ok_int(pImmDisableLegacyIME(), TRUE);
    ok_long(GetLastError(), 0xbeef);
    DestroyWindow(Window);
}
