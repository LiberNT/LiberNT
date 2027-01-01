/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs the shell desktop window on a thread of its own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

struct DESKTOP_HOST
{
    IShellDesktopTray *Tray;
    HANDLE Ready;
    HANDLE Thread;
    DWORD ThreadId;
    BOOL Created;
};

static VOID
WaitAnswering(HANDLE Object, HANDLE Other)
{
    HANDLE Objects[2] = { Object, Other };
    DWORD Count = Other ? 2 : 1;
    DWORD Index, Wait;
    MSG Msg;

    /* The desktop thread calls the CLSID_ShellWindows object, which lives in this apartment */
    CoWaitForMultipleHandles(COWAIT_DEFAULT, INFINITE, Count, Objects, &Index);

    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(Count, Objects, FALSE, INFINITE, QS_SENDMESSAGE);
        if (Wait != WAIT_OBJECT_0 + Count)
            break;
        PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    ASSERT(Wait < WAIT_OBJECT_0 + Count);
}

static DWORD WINAPI
DesktopThread(PVOID Parameter)
{
    DESKTOP_HOST *Host = (DESKTOP_HOST *)Parameter;
    HANDLE Desktop = NULL;
    HRESULT hr;
    MSG Msg;

    PeekMessageW(&Msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    hr = OleInitialize(NULL);
    if (SUCCEEDED(hr))
        Desktop = SHCreateDesktop(Host->Tray);
    Host->Created = Desktop != NULL;
    SetEvent(Host->Ready);

    if (Desktop)
        SHDesktopMessageLoop(Desktop);
    if (SUCCEEDED(hr))
        OleUninitialize();
    return 0;
}

static VOID
FreeHost(DESKTOP_HOST *Host)
{
    if (Host->Thread)
        CloseHandle(Host->Thread);
    if (Host->Ready)
        CloseHandle(Host->Ready);
    if (Host->Tray)
        Host->Tray->Release();
    delete Host;
}

HANDLE
DesktopCreateWindow(ITrayWindow *Tray)
{
    DESKTOP_HOST *Host;

    ASSERT(Tray != NULL);
    Host = new DESKTOP_HOST();
    if (!Host)
        return NULL;
    if (FAILED(Tray->QueryInterface(IID_PPV_ARG(IShellDesktopTray, &Host->Tray))))
    {
        Host->Tray = NULL;
        FreeHost(Host);
        return NULL;
    }
    Host->Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Host->Ready)
        Host->Thread = CreateThread(NULL, 0, DesktopThread, Host, 0, &Host->ThreadId);
    if (!Host->Thread)
    {
        FreeHost(Host);
        return NULL;
    }

    WaitAnswering(Host->Ready, Host->Thread);
    if (!Host->Created)
    {
        WaitAnswering(Host->Thread, NULL);
        FreeHost(Host);
        return NULL;
    }
    return (HANDLE)Host;
}

VOID
DesktopDestroyShellWindow(HANDLE Desktop)
{
    DESKTOP_HOST *Host = (DESKTOP_HOST *)Desktop;

    if (!Host)
        return;
    ASSERT(Host->Created);
    ASSERT(Host->Thread != NULL);
    if (PostThreadMessageW(Host->ThreadId, WM_QUIT, 0, 0))
        WaitAnswering(Host->Thread, NULL);
    FreeHost(Host);
}
