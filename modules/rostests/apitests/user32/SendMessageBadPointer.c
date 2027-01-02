/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test messages sent through the kernel with a structure that cannot be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifndef WM_GETTITLEBARINFOEX
#define WM_GETTITLEBARINFOEX 0x33F
#endif

#define CLASSNAME L"SendMessageBadPointer"
#define ANSWER 77

typedef struct _BAD_MESSAGE
{
    UINT Msg;
    WPARAM wParam;
    BOOL Delivered;
    PCSTR Name;
    DWORD Error;
    BOOL OwnReturns;
} BAD_MESSAGE;

/* The ones that arrive only return data through the pointer */
static const BAD_MESSAGE s_Messages[] =
{
    { WM_CREATE, 0, FALSE, "WM_CREATE" },
    { WM_GETMINMAXINFO, 0, FALSE, "WM_GETMINMAXINFO" },
    { WM_GETTEXT, 10, FALSE, "WM_GETTEXT" },
    { WM_NCCALCSIZE, 0, FALSE, "WM_NCCALCSIZE" },
    { WM_NCCALCSIZE, 1, FALSE, "WM_NCCALCSIZE" },
    { WM_NCCREATE, 0, FALSE, "WM_NCCREATE" },
    { WM_SETTEXT, 0, FALSE, "WM_SETTEXT" },
    { WM_SETTINGCHANGE, 0, FALSE, "WM_SETTINGCHANGE" },
    { WM_STYLECHANGED, 0, FALSE, "WM_STYLECHANGED" },
    { WM_STYLECHANGING, 0, FALSE, "WM_STYLECHANGING" },
    { WM_COPYDATA, 0, FALSE, "WM_COPYDATA" },
    { WM_WINDOWPOSCHANGED, 0, FALSE, "WM_WINDOWPOSCHANGED" },
    { WM_WINDOWPOSCHANGING, 0, FALSE, "WM_WINDOWPOSCHANGING" },
    { WM_SIZING, 0, FALSE, "WM_SIZING" },
    { WM_MOVING, 0, FALSE, "WM_MOVING" },
    { WM_MEASUREITEM, 0, FALSE, "WM_MEASUREITEM" },
    { WM_DELETEITEM, 0, FALSE, "WM_DELETEITEM" },
    { WM_COMPAREITEM, 0, FALSE, "WM_COMPAREITEM" },
    { WM_DRAWITEM, 0, FALSE, "WM_DRAWITEM" },
    { WM_HELP, 0, FALSE, "WM_HELP" },
    { WM_GETTITLEBARINFOEX, 0, FALSE, "WM_GETTITLEBARINFOEX" },
    { WM_NEXTMENU, 0, FALSE, "WM_NEXTMENU" },
    { WM_GETDLGCODE, 0, FALSE, "WM_GETDLGCODE" },
    { WM_MDICREATE, 0, FALSE, "WM_MDICREATE" },
    { WM_MDIGETACTIVE, 0, TRUE, "WM_MDIGETACTIVE", ERROR_NOACCESS },
    { EM_GETSEL, 0, TRUE, "EM_GETSEL", ERROR_NOACCESS },
    { EM_GETRECT, 0, TRUE, "EM_GETRECT" },
    { EM_SETRECT, 0, FALSE, "EM_SETRECT" },
    { EM_SETRECTNP, 0, FALSE, "EM_SETRECTNP" },
    { EM_REPLACESEL, 0, FALSE, "EM_REPLACESEL" },
    { EM_SETTABSTOPS, 2, FALSE, "EM_SETTABSTOPS", 0, TRUE },
    { SBM_SETSCROLLINFO, 0, FALSE, "SBM_SETSCROLLINFO" },
    { SBM_GETSCROLLINFO, 0, FALSE, "SBM_GETSCROLLINFO" },
    { LB_SETTABSTOPS, 2, FALSE, "LB_SETTABSTOPS", 0, TRUE },
    { LB_GETITEMRECT, 0, FALSE, "LB_GETITEMRECT" },
    { CB_GETDROPPEDCONTROLRECT, 0, TRUE, "CB_GETDROPPEDCONTROLRECT" },
    { CB_GETEDITSEL, 0, TRUE, "CB_GETEDITSEL", ERROR_NOACCESS },
    { SBM_GETRANGE, 0, TRUE, "SBM_GETRANGE", ERROR_NOACCESS },
    { SBM_GETSCROLLBARINFO, 0, FALSE, "SBM_GETSCROLLBARINFO" },
    { CB_GETCOMBOBOXINFO, 0, FALSE, "CB_GETCOMBOBOXINFO" },
    { EM_GETLINE, 0, FALSE, "EM_GETLINE" },
    { LB_GETSELITEMS, 2, FALSE, "LB_GETSELITEMS" },
    { WM_ASKCBFORMATNAME, 10, FALSE, "WM_ASKCBFORMATNAME" },
    { WM_DEVICECHANGE, 0x8000, FALSE, "WM_DEVICECHANGE" },
};

static UINT s_Msg;
static volatile LONG s_Calls;
static HANDLE s_Ready;

static LRESULT CALLBACK SinkProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (s_Msg != 0 && Msg == s_Msg)
    {
        InterlockedIncrement(&s_Calls);
        return ANSWER;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static HWND CreateSink(VOID)
{
    return CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI SinkThread(PVOID Parameter)
{
    MSG Message;

    *(HWND *)Parameter = CreateSink();
    SetEvent(s_Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

static VOID TestMessages(HWND hWnd, BOOL Own)
{
    PCSTR Whose = Own ? "own" : "other";
    const LPARAM Bad = 0x10;
    DWORD_PTR Result;
    LRESULT Sent;
    DWORD Error;
    LONG Calls;
    ULONG i;

    for (i = 0; i < _countof(s_Messages); i++)
    {
        s_Msg = s_Messages[i].Msg;
        s_Calls = 0;
        Result = 99;
        SetLastError(0xdeadbeef);
        Sent = SendMessageTimeoutW(hWnd, s_Msg, s_Messages[i].wParam, Bad, SMTO_NORMAL, 5000, &Result);
        Error = GetLastError();
        Calls = s_Calls;
        s_Msg = 0;
        ok(Calls == s_Messages[i].Delivered, "%s, %s %Iu: %ld calls\n", Whose, s_Messages[i].Name,
           s_Messages[i].wParam, Calls);
        ok(Sent == (s_Messages[i].Delivered || (Own && s_Messages[i].OwnReturns)), "%s, %s %Iu: returned %Id\n", Whose, s_Messages[i].Name,
           s_Messages[i].wParam, (INT_PTR)Sent);
        ok(Result == (s_Messages[i].Delivered ? ANSWER : 0), "%s, %s %Iu: result %Iu\n", Whose, s_Messages[i].Name,
           s_Messages[i].wParam, (size_t)Result);
        ok(Error == (s_Messages[i].Error ? s_Messages[i].Error : 0xdeadbeef), "%s, %s %Iu: error %lu\n", Whose, s_Messages[i].Name, s_Messages[i].wParam, Error);
    }
}

static VOID TestCopyData(HWND hWnd, BOOL Own)
{
    PCSTR Whose = Own ? "own" : "other";
    SYSTEM_INFO Info;
    PBYTE Pages;
    ULONG i;

    GetSystemInfo(&Info);
    Pages = VirtualAlloc(NULL, 2 * Info.dwPageSize, MEM_RESERVE, PAGE_NOACCESS);
    ok(Pages != NULL && VirtualAlloc(Pages, Info.dwPageSize, MEM_COMMIT, PAGE_READWRITE) == Pages,
       "VirtualAlloc failed: %lu\n", GetLastError());
    if (Pages == NULL)
        return;
    {
        const struct
        {
            DWORD Size;
            PVOID Data;
            BOOL Readable;
        } Copies[] =
        {
            { 16, Pages, TRUE },
            { Info.dwPageSize, Pages, TRUE },
            { 0, NULL, TRUE },
            { 16, NULL, TRUE },
            { 0, (PVOID)0x10, TRUE },
            { 16, (PVOID)0x10, FALSE },
            { Info.dwPageSize + 1, Pages, FALSE },
            { 0xFFFFFFF4, Pages, FALSE },
            { 0xFFFFFFFF, Pages, FALSE },
            { 16, Pages, TRUE },
        };
        COPYDATASTRUCT Copy = { 1 };
        DWORD_PTR Result;
        LRESULT Sent;
        DWORD Error;

        for (i = 0; i < _countof(Copies); i++)
        {
            Copy.cbData = Copies[i].Size;
            Copy.lpData = Copies[i].Data;
            s_Msg = WM_COPYDATA;
            s_Calls = 0;
            Result = 99;
            SetLastError(0xdeadbeef);
            Sent = SendMessageTimeoutW(hWnd, WM_COPYDATA, 0, (LPARAM)&Copy, SMTO_NORMAL, 5000, &Result);
            Error = GetLastError();
            s_Msg = 0;
            ok(s_Calls == Copies[i].Readable, "%s, copy %lu: %ld calls\n", Whose, i, s_Calls);
            ok(Sent == (Own || Copies[i].Readable), "%s, copy %lu: returned %Id\n", Whose, i, (INT_PTR)Sent);
            ok(Result == (Copies[i].Readable ? ANSWER : 0), "%s, copy %lu: result %Iu\n", Whose, i, (size_t)Result);
            ok(Error == 0xdeadbeef, "%s, copy %lu: error %lu\n", Whose, i, Error);
        }

        /* The text buffer ends before the length says */
        s_Msg = WM_GETTEXT;
        s_Calls = 0;
        SetLastError(0xdeadbeef);
        Sent = SendMessageTimeoutW(hWnd, WM_GETTEXT, 64, (LPARAM)(Pages + Info.dwPageSize - 16), SMTO_NORMAL, 5000,
                                   &Result);
        Error = GetLastError();
        s_Msg = 0;
        ok(s_Calls == 0, "%s, short text buffer: %ld calls\n", Whose, s_Calls);
        ok(Sent == 0, "%s, short text buffer: returned %Id\n", Whose, (INT_PTR)Sent);
        ok(Error == 0xdeadbeef, "%s, short text buffer: error %lu\n", Whose, Error);
    }
    VirtualFree(Pages, 0, MEM_RELEASE);
}

START_TEST(SendMessageBadPointer)
{
    WNDCLASSW Class = { 0 };
    HANDLE Thread;
    HWND Own, Other = NULL;
    DWORD ThreadId;

    Class.lpfnWndProc = SinkProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    s_Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, SinkThread, &Other, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    WaitForSingleObject(s_Ready, INFINITE);
    Own = CreateSink();
    ok(IsWindow(Own) && IsWindow(Other), "The windows were not created\n");

    TestMessages(Own, TRUE);
    TestMessages(Other, FALSE);
    TestCopyData(Own, TRUE);
    TestCopyData(Other, FALSE);

    DestroyWindow(Own);
    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(s_Ready);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
