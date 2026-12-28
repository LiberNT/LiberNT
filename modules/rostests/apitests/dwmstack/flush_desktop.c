/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DwmFlush does not wait for a window of a desktop that is not shown
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#define GUARD_TIME 60000

typedef struct _HIDDEN_WINDOW
{
    HDESK Desktop;
    HANDLE Drawn, Finish;
    BOOL Ready;
} HIDDEN_WINDOW;

static HIDDEN_WINDOW Hidden;

static BOOL
Paint(HWND Window, int Color)
{
    RECT Client;
    HDC Dc = GetDC(Window);
    BOOL Painted;

    if (!Dc)
        return FALSE;
    Painted = GetClientRect(Window, &Client) && !IsRectEmpty(&Client) && FillRect(Dc, &Client, GetStockObject(Color));
    ReleaseDC(Window, Dc);
    return GdiFlush() && Painted;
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
    HWND Window = SetThreadDesktop(Hidden.Desktop) ? CreateShownWindow() : NULL;

    if (Window)
        Hidden.Ready = Paint(Window, WHITE_BRUSH) && IsWindowVisible(Window);
    SetEvent(Hidden.Drawn);
    WaitForSingleObject(Hidden.Finish, INFINITE);
    if (Window)
        DestroyWindow(Window);
    return 0;
}

/* Returns whether the thread is done with the fixture */
static BOOL
CheckFlush(HWND Window)
{
    HANDLE Waits[2] = { Hidden.Drawn, CreateThread(NULL, 0, HiddenThread, NULL, 0, NULL) };
    DWORD Wait;
    BOOL Painted;
    HRESULT Result;

    ok(Waits[1] != NULL, "The thread could not be started, error %lu\n", GetLastError());
    if (!Waits[1])
        return TRUE;
    Wait = WaitForMultipleObjects(2, Waits, FALSE, GUARD_TIME);
    ok(Wait == WAIT_OBJECT_0 && Hidden.Ready, "The other desktop has no drawn window, wait %lu\n", Wait);
    if (Wait == WAIT_OBJECT_0 && Hidden.Ready)
    {
        Painted = Paint(Window, BLACK_BRUSH);
        ok(Painted, "The shown window could not be drawn\n");
        if (!Painted)
            goto Done;
        Result = DwmFlush();
        ok(Result == S_OK, "DwmFlush gave %#lx after a window of a hidden desktop drew\n", Result);
        Painted = Paint(Window, WHITE_BRUSH);
        ok(Painted, "The shown window could not be drawn again\n");
        if (!Painted)
            goto Done;
        Result = DwmFlush();
        ok(Result == S_OK, "The second DwmFlush gave %#lx\n", Result);
    }

Done:
    SetEvent(Hidden.Finish);
    Wait = WaitForSingleObject(Waits[1], GUARD_TIME);
    ok(Wait == WAIT_OBJECT_0, "The thread of the other desktop did not end, wait %lu\n", Wait);
    CloseHandle(Waits[1]);
    return Wait == WAIT_OBJECT_0;
}

START_TEST(flush_desktop)
{
    BOOL Composed = FALSE, Ended = TRUE;
    WCHAR Name[32];
    HWND Window;

    if (DwmIsCompositionEnabled(&Composed) != S_OK || !Composed)
    {
        skip("The desktop is not composed\n");
        return;
    }
    wsprintfW(Name, L"FlushDesktop%lu", GetCurrentProcessId());
    Hidden.Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
    Hidden.Drawn = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hidden.Finish = CreateEventW(NULL, TRUE, FALSE, NULL);
    Window = CreateShownWindow();
    ok(Hidden.Desktop && Hidden.Drawn && Hidden.Finish && Window, "The test could not be set up, error %lu\n",
       GetLastError());
    if (Hidden.Desktop && Hidden.Drawn && Hidden.Finish && Window)
    {
        ok(DwmFlush() == S_OK, "The first DwmFlush failed\n");
        Ended = CheckFlush(Window);
    }
    if (Window)
        DestroyWindow(Window);
    /* A thread that did not end still uses the rest */
    if (!Ended)
        return;
    if (Hidden.Finish)
        CloseHandle(Hidden.Finish);
    if (Hidden.Drawn)
        CloseHandle(Hidden.Drawn);
    if (Hidden.Desktop)
        CloseDesktop(Hidden.Desktop);
}
