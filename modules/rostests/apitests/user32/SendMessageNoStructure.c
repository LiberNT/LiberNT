/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test messages sent through the kernel without the structure that they need
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifndef WM_KLUDGEMINRECT
#define WM_KLUDGEMINRECT 0x8B
#endif
#ifndef WM_COPYGLOBALDATA
#define WM_COPYGLOBALDATA 0x49
#endif
#ifndef WM_GETTITLEBARINFOEX
#define WM_GETTITLEBARINFOEX 0x33F
#endif

#define CLASSNAME L"SendMessageNoStructure"
#define CLASSNAMEA "SendMessageNoStructureA"

typedef struct _NULL_MESSAGE
{
    UINT Msg;
    WPARAM wParam;
    BOOL SameThread;
    BOOL OtherThread;
    PCSTR Name;
} NULL_MESSAGE;

static const NULL_MESSAGE s_Messages[] =
{
    { WM_CREATE, 0, TRUE, FALSE, "WM_CREATE" },
    { WM_GETMINMAXINFO, 0, FALSE, FALSE, "WM_GETMINMAXINFO" },
    { WM_KLUDGEMINRECT, 0, FALSE, FALSE, "WM_KLUDGEMINRECT" },
    { WM_GETTEXT, 0, TRUE, TRUE, "WM_GETTEXT" },
    { WM_GETTEXT, 10, FALSE, FALSE, "WM_GETTEXT" },
    { WM_NCCALCSIZE, 0, FALSE, FALSE, "WM_NCCALCSIZE" },
    { WM_NCCALCSIZE, 1, FALSE, FALSE, "WM_NCCALCSIZE" },
    { WM_NCCREATE, 0, FALSE, FALSE, "WM_NCCREATE" },
    { WM_SETTEXT, 0, TRUE, TRUE, "WM_SETTEXT" },
    { WM_STYLECHANGED, 0, FALSE, FALSE, "WM_STYLECHANGED" },
    { WM_STYLECHANGING, 0, FALSE, FALSE, "WM_STYLECHANGING" },
    { WM_SETTINGCHANGE, 0, TRUE, TRUE, "WM_SETTINGCHANGE" },
    { WM_COPYDATA, 0, FALSE, FALSE, "WM_COPYDATA" },
    { WM_COPYGLOBALDATA, 0, FALSE, FALSE, "WM_COPYGLOBALDATA" },
    { WM_COPYGLOBALDATA, 10, FALSE, FALSE, "WM_COPYGLOBALDATA" },
    { WM_WINDOWPOSCHANGED, 0, FALSE, FALSE, "WM_WINDOWPOSCHANGED" },
    { WM_WINDOWPOSCHANGING, 0, FALSE, FALSE, "WM_WINDOWPOSCHANGING" },
    { WM_SIZING, 0, FALSE, FALSE, "WM_SIZING" },
    { WM_MOVING, 0, FALSE, FALSE, "WM_MOVING" },
    { WM_MEASUREITEM, 0, FALSE, FALSE, "WM_MEASUREITEM" },
    { WM_DELETEITEM, 0, FALSE, FALSE, "WM_DELETEITEM" },
    { WM_COMPAREITEM, 0, FALSE, FALSE, "WM_COMPAREITEM" },
    { WM_DRAWITEM, 0, FALSE, FALSE, "WM_DRAWITEM" },
    { WM_HELP, 0, FALSE, FALSE, "WM_HELP" },
    { WM_GETTITLEBARINFOEX, 0, FALSE, FALSE, "WM_GETTITLEBARINFOEX" },
    { WM_NEXTMENU, 0, FALSE, FALSE, "WM_NEXTMENU" },
    { WM_MDIGETACTIVE, 0, TRUE, TRUE, "WM_MDIGETACTIVE" },
    { WM_DEVICECHANGE, 0, TRUE, TRUE, "WM_DEVICECHANGE" },
    { WM_DEVICECHANGE, 0x8000, FALSE, FALSE, "WM_DEVICECHANGE" },
    { WM_POWERBROADCAST, 0, TRUE, TRUE, "WM_POWERBROADCAST" },
    { WM_POWERBROADCAST, PBT_POWERSETTINGCHANGE, TRUE, TRUE, "WM_POWERBROADCAST" },
    { WM_GETDLGCODE, 0, TRUE, TRUE, "WM_GETDLGCODE" },
    { WM_ASKCBFORMATNAME, 0, FALSE, FALSE, "WM_ASKCBFORMATNAME" },
    { WM_ASKCBFORMATNAME, 10, FALSE, FALSE, "WM_ASKCBFORMATNAME" },
    { EM_GETSEL, 0, TRUE, TRUE, "EM_GETSEL" },
    { EM_GETRECT, 0, TRUE, TRUE, "EM_GETRECT" },
    { EM_SETRECT, 0, FALSE, FALSE, "EM_SETRECT" },
    { EM_SETRECTNP, 0, FALSE, FALSE, "EM_SETRECTNP" },
    { EM_SETTABSTOPS, 0, TRUE, TRUE, "EM_SETTABSTOPS" },
    { SBM_GETRANGE, 0, TRUE, TRUE, "SBM_GETRANGE" },
    { SBM_SETSCROLLINFO, 0, FALSE, FALSE, "SBM_SETSCROLLINFO" },
    { SBM_GETSCROLLINFO, 0, FALSE, FALSE, "SBM_GETSCROLLINFO" },
    { SBM_GETSCROLLBARINFO, 0, FALSE, FALSE, "SBM_GETSCROLLBARINFO" },
    { CB_GETEDITSEL, 0, TRUE, TRUE, "CB_GETEDITSEL" },
    { CB_GETDROPPEDCONTROLRECT, 0, TRUE, TRUE, "CB_GETDROPPEDCONTROLRECT" },
    { CB_GETCOMBOBOXINFO, 0, FALSE, FALSE, "CB_GETCOMBOBOXINFO" },
    { EM_GETLINE, 0, FALSE, FALSE, "EM_GETLINE" },
    { LB_GETSELITEMS, 0, TRUE, TRUE, "LB_GETSELITEMS" },
    { LB_GETSELITEMS, 2, FALSE, FALSE, "LB_GETSELITEMS" },
    { LB_SETTABSTOPS, 0, TRUE, TRUE, "LB_SETTABSTOPS" },
    { LB_GETITEMRECT, 0, FALSE, FALSE, "LB_GETITEMRECT" },
    { WM_MDICREATE, 0, FALSE, FALSE, "WM_MDICREATE" },
};

static UINT s_Msg;
static ULONG s_Calls;

static LRESULT CALLBACK SinkProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (s_Msg != 0 && Msg == s_Msg)
    {
        s_Calls++;
        return 77;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK SinkProcA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (s_Msg != 0 && Msg == s_Msg)
    {
        s_Calls++;
        return 77;
    }
    return DefWindowProcA(hWnd, Msg, wParam, lParam);
}

static DWORD WINAPI WindowThread(PVOID Parameter)
{
    HWND *Window = Parameter;
    MSG Msg;

    *Window = CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        if (Msg.hwnd == NULL && Msg.message == WM_APP)
            SetEvent((HANDLE)Window[1]);
        else
            DispatchMessageW(&Msg);
    }
    DestroyWindow(*Window);
    return 0;
}

static VOID TestDelivery(PCSTR Name, HWND hWnd, BOOL OtherThread)
{
    BOOL Expected;
    DWORD_PTR Reply;
    LRESULT Result;
    ULONG i;

    for (i = 0; i < _countof(s_Messages); i++)
    {
        Expected = OtherThread ? s_Messages[i].OtherThread : s_Messages[i].SameThread;
        s_Msg = s_Messages[i].Msg;
        s_Calls = 0;
        Reply = 0;
        Result = SendMessageTimeoutW(hWnd, s_Msg, s_Messages[i].wParam, 0, SMTO_NORMAL, 5000, &Reply);
        ok(Result == Expected, "%s: %s wParam 0x%Ix returned %Id\n", Name, s_Messages[i].Name, s_Messages[i].wParam, (ptrdiff_t)Result);
        ok(s_Calls == (ULONG)Expected, "%s: %s wParam 0x%Ix delivered %lu times\n", Name, s_Messages[i].Name,
           s_Messages[i].wParam, s_Calls);
        s_Msg = 0;
    }
    ok(IsWindow(hWnd), "%s: the window is gone\n", Name);
}

static VOID TestSystemWindow(PCSTR Name, HWND hWnd)
{
    LRESULT Result;
    ULONG i;

    for (i = 0; i < _countof(s_Messages); i++)
    {
        if (s_Messages[i].SameThread || s_Messages[i].Msg == LB_GETSELITEMS || s_Messages[i].Msg == LB_GETITEMRECT)
            continue;
        Result = SendMessageW(hWnd, s_Messages[i].Msg, s_Messages[i].wParam, 0);
        ok(Result == 0, "%s: %s wParam 0x%Ix returned %Id\n", Name, s_Messages[i].Name, s_Messages[i].wParam, (ptrdiff_t)Result);
        Result = SendMessageA(hWnd, s_Messages[i].Msg, s_Messages[i].wParam, 0);
        ok(Result == 0, "%s: ANSI %s wParam 0x%Ix returned %Id\n", Name, s_Messages[i].Name, s_Messages[i].wParam, (ptrdiff_t)Result);
    }
    Result = SendMessageW(hWnd, WM_CREATE, 0, 0);
    ok(Result == 0, "%s: WM_CREATE returned %Id\n", Name, (ptrdiff_t)Result);
    ok(IsWindow(hWnd), "%s: the window is gone\n", Name);
}

START_TEST(SendMessageNoStructure)
{
    WNDCLASSW Class = { 0 };
    WNDCLASSA ClassA = { 0 };
    HWND hWnd, hAnsi, hMenu, Other[2] = { NULL };
    HANDLE Thread;
    DWORD ThreadId;

    Class.lpfnWndProc = SinkProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    hWnd = CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    TestDelivery("same thread", hWnd, FALSE);

    ClassA.lpfnWndProc = SinkProcA;
    ClassA.hInstance = GetModuleHandleW(NULL);
    ClassA.lpszClassName = CLASSNAMEA;
    ok(RegisterClassA(&ClassA) != 0, "RegisterClassA failed: %lu\n", GetLastError());
    hAnsi = CreateWindowExA(0, CLASSNAMEA, "", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, ClassA.hInstance, NULL);
    ok(hAnsi != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    TestDelivery("ANSI window", hAnsi, FALSE);
    DestroyWindow(hAnsi);
    UnregisterClassA(CLASSNAMEA, ClassA.hInstance);

    Other[1] = (HWND)CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, WindowThread, Other, 0, &ThreadId);
    WaitForSingleObject((HANDLE)Other[1], 10000);
    TestDelivery("other thread", Other[0], TRUE);
    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "The window thread did not end\n");
    CloseHandle(Thread);
    CloseHandle((HANDLE)Other[1]);

    TestSystemWindow("desktop", GetDesktopWindow());
    hMenu = CreateWindowExW(0, L"#32768", L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(hMenu != NULL, "No menu window: %lu\n", GetLastError());
    TestSystemWindow("menu", hMenu);
    DestroyWindow(hMenu);

    DestroyWindow(hWnd);
    UnregisterClassW(CLASSNAME, Class.hInstance);
}
