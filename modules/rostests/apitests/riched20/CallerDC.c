/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that rich edit leaves the device contexts of its callers to them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <richedit.h>

START_TEST(CallerDC)
{
    HMODULE Module;
    HWND Edit;
    HDC Dc;

    Module = LoadLibraryW(L"riched20.dll");
    ok(Module != NULL, "LoadLibraryW failed: %lu\n", GetLastError());
    if (Module == NULL)
        return;

    Edit = CreateWindowExW(0, L"RichEdit20W", NULL, WS_POPUP | WS_VISIBLE, 0, 0, 200, 100,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Edit != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (Edit != NULL)
    {
        ok(SendMessageW(Edit, WM_SETTEXT, 0, (LPARAM)L"caller device context") == TRUE, "WM_SETTEXT failed\n");

        Dc = GetDC(Edit);
        ok(Dc != NULL, "GetDC failed\n");
        SendMessageW(Edit, WM_PRINTCLIENT, (WPARAM)Dc, PRF_CLIENT);
        ok_int(ReleaseDC(Edit, Dc), 1);

        DestroyWindow(Edit);
    }

    FreeLibrary(Module);
}
