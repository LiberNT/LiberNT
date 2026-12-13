/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DwmFlush does not wait for a window of a desktop that is not shown
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

typedef struct _HIDDEN_WINDOW
{
    HDESK Desktop;
    HANDLE Drawn, Finish;
    BOOL Ready;
} HIDDEN_WINDOW;

static VOID
Paint(HWND Window, int Color)
{
    RECT Client;
    HDC Dc = GetDC(Window);

    GetClientRect(Window, &Client);
    FillRect(Dc, &Client, GetStockObject(Color));
    ReleaseDC(Window, Dc);
    GdiFlush();
}

static HWND
CreateShownWindow(VOID)
{
    HWND Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 200, 200,
                                  100, 100, NULL, NULL, NULL, NULL);

    if (Window)
    {
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        UpdateWindow(Window);
    }
    return Window;
}

static DWORD WINAPI
HiddenThread(LPVOID Parameter)
{
    HIDDEN_WINDOW *Hidden = Parameter;
    HWND Window = SetThreadDesktop(Hidden->Desktop) ? CreateShownWindow() : NULL;

    if (Window)
    {
        Paint(Window, WHITE_BRUSH);
        Hidden->Ready = IsWindowVisible(Window);
    }
    SetEvent(Hidden->Drawn);
    WaitForSingleObject(Hidden->Finish, INFINITE);
    if (Window)
        DestroyWindow(Window);
    return 0;
}

static VOID
CheckFlush(HIDDEN_WINDOW *Hidden, HWND Window)
{
    HANDLE Thread = CreateThread(NULL, 0, HiddenThread, Hidden, 0, NULL);
    HRESULT Result;

    ok(Thread != NULL, "The thread could not be started, error %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(Hidden->Drawn, INFINITE);
    ok(Hidden->Ready, "The other desktop has no window\n");
    if (Hidden->Ready)
    {
        Paint(Window, BLACK_BRUSH);
        Result = DwmFlush();
        ok(Result == S_OK, "DwmFlush gave %#lx after a window of a hidden desktop drew\n", Result);
        Paint(Window, WHITE_BRUSH);
        Result = DwmFlush();
        ok(Result == S_OK, "The second DwmFlush gave %#lx\n", Result);
    }
    SetEvent(Hidden->Finish);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(flush_desktop)
{
    HIDDEN_WINDOW Hidden = { 0 };
    BOOL Composed = FALSE;
    HWND Window;

    if (DwmIsCompositionEnabled(&Composed) != S_OK || !Composed)
    {
        skip("The desktop is not composed\n");
        return;
    }
    Hidden.Desktop = CreateDesktopW(L"FlushDesktop", NULL, NULL, 0, GENERIC_ALL, NULL);
    Hidden.Drawn = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hidden.Finish = CreateEventW(NULL, TRUE, FALSE, NULL);
    Window = CreateShownWindow();
    ok(Hidden.Desktop && Hidden.Drawn && Hidden.Finish && Window, "The test could not be set up, error %lu\n",
       GetLastError());
    if (Hidden.Desktop && Hidden.Drawn && Hidden.Finish && Window)
    {
        ok(DwmFlush() == S_OK, "The first DwmFlush failed\n");
        CheckFlush(&Hidden, Window);
    }
    if (Window)
        DestroyWindow(Window);
    if (Hidden.Finish)
        CloseHandle(Hidden.Finish);
    if (Hidden.Drawn)
        CloseHandle(Hidden.Drawn);
    if (Hidden.Desktop)
        CloseDesktop(Hidden.Desktop);
}
