/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that version 6 buttons get no input context, so the IME leaves their access keys alone
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <imm.h>

static void TestContext(LPCWSTR ClassName, DWORD Style, BOOL Expected, PCSTR Name)
{
    HWND hwnd = CreateWindowExW(0, ClassName, L"&No", WS_POPUP | Style, 0, 0, 100, 20, NULL, NULL, NULL, NULL);
    HIMC Context;
    ok(hwnd != NULL, "%s: CreateWindowExW failed: %lu\n", Name, GetLastError());
    if (!hwnd)
        return;
    Context = ImmGetContext(hwnd);
    ok((Context != NULL) == Expected, "%s: the input context is %p\n", Name, Context);
    if (Context)
        ImmReleaseContext(hwnd, Context);
    DestroyWindow(hwnd);
}

/* Windows 11 gives no input context to buttons, with or without version 6, so typing N in a Yes/No box with the IME on answers No */
START_TEST(ButtonImeContext)
{
    TestContext(WC_BUTTONW, BS_PUSHBUTTON, FALSE, "push button");
    TestContext(WC_BUTTONW, BS_DEFPUSHBUTTON, FALSE, "default push button");
    TestContext(WC_BUTTONW, BS_AUTOCHECKBOX, FALSE, "check box");
    TestContext(WC_EDITW, 0, TRUE, "edit");
    TestContext(WC_STATICW, 0, TRUE, "static");
}
