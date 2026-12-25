/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Browse for Folder ends after its thread was told to quit and leaves that message alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>

static UINT s_Shown;

static int CALLBACK
QuitAtOnce(HWND Dialog, UINT Message, LPARAM lParam, LPARAM Data)
{
    if (Message == BFFM_INITIALIZED && s_Shown++ == 0)
    {
        PostQuitMessage(7);
        ok(EndDialog(Dialog, 0), "error %lu\n", GetLastError());
    }
    return 0;
}

START_TEST(BrowseQuit)
{
    static const UINT Flags[] = { 0, BIF_RETURNONLYFSDIRS, BIF_NEWDIALOGSTYLE };
    CCoInit Init;
    MSG Message;
    UINT i;

    for (i = 0; i < _countof(Flags); i++)
    {
        BROWSEINFOW Info = { 0 };

        Info.ulFlags = Flags[i];
        Info.lpfn = QuitAtOnce;
        s_Shown = 0;
        CComHeapPtr<ITEMIDLIST_ABSOLUTE> Folder(SHBrowseForFolderW(&Info));
        ok(s_Shown == 1, "flags 0x%x: shown %u times\n", Flags[i], s_Shown);
        Message.message = WM_NULL;
        ok(PeekMessageW(&Message, NULL, WM_QUIT, WM_QUIT, PM_REMOVE) && Message.message == WM_QUIT && Message.wParam == 7,
           "flags 0x%x: the dialog took WM_QUIT away\n", Flags[i]);
    }
}
