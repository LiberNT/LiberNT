/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Modal dialogs whose owner is destroyed while they wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WM_MARKER (WM_APP + 1)

typedef struct _CASE
{
    const char *Name;
    BOOL InsideIdle;
} CASE;

typedef struct _RUN
{
    const CASE *Case;
    HWND Owner;
    HANDLE Idle;
    HANDLE Posted;
    INT_PTR Result;
    BOOL OwnerAlive;
    BOOL MarkerLeft;
} RUN;

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    RUN *Run = (RUN *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Message == WM_ENTERIDLE && Run && wParam == MSGF_DIALOGBOX)
    {
        if (Run->Case->InsideIdle)
        {
            SetWindowLongPtrW(Window, GWLP_USERDATA, 0);
            DestroyWindow(Window);
            PostThreadMessageW(GetCurrentThreadId(), WM_MARKER, 0, 0);
            SetEvent(Run->Posted);
        }
        SetEvent(Run->Idle);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static INT_PTR CALLBACK
DialogProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return Message == WM_INITDIALOG;
}

static DWORD WINAPI
ModalThread(PVOID Param)
{
    struct
    {
        DLGTEMPLATE Header;
        WORD Menu, Class, Title;
    } Template = { { WS_POPUP | WS_CAPTION | WS_VISIBLE, 0, 0, 10, 10, 60, 40 }, 0, 0, 0 };
    RUN *Run = Param;
    MSG Message;

    Run->Owner = CreateWindowExW(0, L"DialogOwnerDestroyed", L"Owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 300,
                                 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetWindowLongPtrW(Run->Owner, GWLP_USERDATA, (LONG_PTR)Run);
    Run->Result = DialogBoxIndirectParamW(GetModuleHandleW(NULL), &Template.Header, Run->Owner, DialogProc, 0);
    Run->OwnerAlive = IsWindow(Run->Owner);
    WaitForSingleObject(Run->Posted, INFINITE);
    Run->MarkerLeft = PeekMessageW(&Message, NULL, WM_MARKER, WM_MARKER, PM_REMOVE);
    return 0;
}

START_TEST(DialogOwnerDestroyed)
{
    static const CASE Cases[] =
    {
        { "closed by another thread", FALSE },
        { "closed while the dialog goes idle", TRUE },
    };
    WNDCLASSW Class = { 0 };
    ULONG i;

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DialogOwnerDestroyed";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    for (i = 0; i < _countof(Cases); i++)
    {
        RUN Run = { &Cases[i] };
        DWORD ThreadId;
        HANDLE Thread;

        Run.Result = -2;
        Run.Idle = CreateEventW(NULL, TRUE, FALSE, NULL);
        Run.Posted = CreateEventW(NULL, TRUE, FALSE, NULL);
        Thread = CreateThread(NULL, 0, ModalThread, &Run, 0, &ThreadId);
        WaitForSingleObject(Run.Idle, INFINITE);
        if (!Cases[i].InsideIdle)
        {
            SendMessageW(Run.Owner, WM_CLOSE, 0, 0);
            PostThreadMessageW(ThreadId, WM_MARKER, 0, 0);
            SetEvent(Run.Posted);
        }
        WaitForSingleObject(Thread, INFINITE);
        ok(Run.Result == 0, "%s: returned %Id\n", Cases[i].Name, Run.Result);
        ok(!Run.OwnerAlive, "%s: the owner is still there\n", Cases[i].Name);
        ok(Run.MarkerLeft, "%s: it waited for one more message\n", Cases[i].Name);
        CloseHandle(Thread);
        CloseHandle(Run.Idle);
        CloseHandle(Run.Posted);
    }
    UnregisterClassW(L"DialogOwnerDestroyed", GetModuleHandleW(NULL));
}
