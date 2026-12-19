/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Thread that owns the compositor's windows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <assert.h>
#include <windows.h>

#include "windowthread.h"

typedef struct _DWM_WINDOW_THREAD
{
    HANDLE Thread;
    HANDLE Request;
    HANDLE Done;
    DWORD Owner;
    DWM_WINDOW_CREATE Create;
    void *Context;
    HWND Window;
    BOOL Result;
    BOOL Stop;
} DWM_WINDOW_THREAD;

static DWM_WINDOW_THREAD g_WindowThread;

static DWORD WINAPI
DwmWindowThreadProc(LPVOID Parameter)
{
    DWM_WINDOW_THREAD *Windows = Parameter;
    MSG Message;
    DWORD Wait;

    PeekMessageW(&Message, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(1, &Windows->Request, FALSE, INFINITE, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0)
        {
            if (Windows->Stop)
                return 0;
            if (Windows->Create != NULL)
                Windows->Window = Windows->Create(Windows->Context);
            else
                Windows->Result = DestroyWindow(Windows->Window);
            SetEvent(Windows->Done);
        }
        else if (Wait != WAIT_OBJECT_0 + 1)
        {
            return GetLastError();
        }
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
}

static void
DwmWindowThreadClose(void)
{
    if (g_WindowThread.Thread != NULL)
        CloseHandle(g_WindowThread.Thread);
    if (g_WindowThread.Request != NULL)
        CloseHandle(g_WindowThread.Request);
    if (g_WindowThread.Done != NULL)
        CloseHandle(g_WindowThread.Done);
    ZeroMemory(&g_WindowThread, sizeof(g_WindowThread));
}

BOOL
DwmWindowThreadStart(void)
{
    assert(g_WindowThread.Thread == NULL);
    g_WindowThread.Owner = GetCurrentThreadId();
    g_WindowThread.Request = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_WindowThread.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (g_WindowThread.Request != NULL && g_WindowThread.Done != NULL)
        g_WindowThread.Thread = CreateThread(NULL, 0, DwmWindowThreadProc, &g_WindowThread, 0, NULL);
    if (g_WindowThread.Thread == NULL)
    {
        DwmWindowThreadClose();
        return FALSE;
    }
    return TRUE;
}

void
DwmWindowThreadStop(void)
{
    if (g_WindowThread.Thread == NULL)
        return;
    assert(g_WindowThread.Owner == GetCurrentThreadId());
    g_WindowThread.Stop = TRUE;
    SetEvent(g_WindowThread.Request);
    WaitForSingleObject(g_WindowThread.Thread, INFINITE);
    DwmWindowThreadClose();
}

static BOOL
DwmWindowThreadRequest(DWM_WINDOW_CREATE Create, void *Context, HWND Window)
{
    HANDLE Handles[2] = {g_WindowThread.Done, g_WindowThread.Thread};

    assert(g_WindowThread.Owner == GetCurrentThreadId());
    g_WindowThread.Create = Create;
    g_WindowThread.Context = Context;
    g_WindowThread.Window = Window;
    g_WindowThread.Result = FALSE;
    SetEvent(g_WindowThread.Request);
    return WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, INFINITE) == WAIT_OBJECT_0;
}

HWND
DwmWindowThreadCreate(DWM_WINDOW_CREATE Create, void *Context)
{
    assert(Create != NULL);
    if (g_WindowThread.Thread == NULL)
        return Create(Context);
    return DwmWindowThreadRequest(Create, Context, NULL) ? g_WindowThread.Window : NULL;
}

BOOL
DwmWindowThreadDestroy(HWND Window)
{
    if (g_WindowThread.Thread == NULL)
        return DestroyWindow(Window);
    return DwmWindowThreadRequest(NULL, NULL, Window) && g_WindowThread.Result;
}
