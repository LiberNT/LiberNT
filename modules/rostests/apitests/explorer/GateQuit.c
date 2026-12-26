/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window that ends after its thread was told to quit leaves that message alone
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <shlobj.h>
#include <libernt/foldergate.h>

static void WINAPI Reached(PVOID Context, PCIDLIST_ABSOLUTE Folder)
{
    ok(FALSE, "No folder was asked for\n");
}

START_TEST(GateQuit)
{
    PLNT_CREATE_FOLDER_GATE CreateGate;
    HWND Window, Gate;
    MSG Message;

    Window = CreateWindowExW(0, L"Static", NULL, WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed with error %lu\n", GetLastError());

    CoInitialize(NULL);
    CreateGate = (PLNT_CREATE_FOLDER_GATE)GetProcAddress(LoadLibraryW(L"explorerframe.dll"), LNT_CREATE_FOLDER_GATE_ENTRY);
    if (CreateGate)
    {
        Gate = CreateGate(Window, Reached, NULL);
        ok(Gate != NULL, "There is no gate\n");
        PostQuitMessage(7);
        ok(DestroyWindow(Gate), "DestroyWindow failed with error %lu\n", GetLastError());
        ok(PeekMessageW(&Message, NULL, WM_QUIT, WM_QUIT, PM_REMOVE), "The gate took WM_QUIT away\n");
        ok(Message.message == WM_QUIT, "Message 0x%x\n", Message.message);
        ok(Message.wParam == 7, "Exit code %Iu\n", Message.wParam);
    }
    else
    {
        skip("The gate belongs to LiberNT\n");
    }
    DestroyWindow(Window);
    CoUninitialize();
}
