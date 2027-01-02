/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the messages that carry a pointer
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#ifndef WM_DPICHANGED_BEFOREPARENT
#define WM_DPICHANGED_BEFOREPARENT 0x02E2
#endif
#ifndef WM_DPICHANGED_AFTERPARENT
#define WM_DPICHANGED_AFTERPARENT 0x02E3
#endif
#ifndef WM_GETDPISCALEDSIZE
#define WM_GETDPISCALEDSIZE 0x02E4
#endif

/* A bit for each message below WM_USER that only SendMessage and SendMessageTimeout take */
static const ULONG SyncOnly[32] =
{
    0x0c107002, 0x13023890, 0x060806c0, 0x30010000, 0x003f18aa, 0x001d0000, 0x00000814, 0x00000e08,
    0x14010500, 0x01fc0010, 0x01043709, 0x00000010, 0x01469603, 0x00043c04, 0x00000000, 0x00000800,
    0x00590000, 0x0000ee01, 0x00002000, 0x00000000, 0x0000010a, 0x00000000, 0x00000000, 0x0400007f,
    0x00101a00, 0x80001000, 0x00000012, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
};

/* The system keeps these to itself, whoever posts them */
static BOOL
IsSystemOnly(UINT Id)
{
    return Id == 0x003C || Id == 0x02E6 || Id == 0x02ED || Id == 0x02EE || Id == 0x02FB || (Id >= 0x032C && Id <= 0x032F) ||
           (Id >= 0x0341 && Id <= 0x0349);
}

static LPARAM Sent;
static LPARAM Got;
static RECT Seen;
static UINT Calls;

static LRESULT CALLBACK
DataProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message >= WM_DPICHANGED && Message <= WM_GETDPISCALEDSIZE && LParam != 0)
    {
        Calls++;
        Got = LParam;
        Seen = *(RECT *)LParam;
        ((RECT *)LParam)->left = 91;
        ((RECT *)LParam)->top = 92;
        if (Message == WM_DPICHANGED || LParam == Sent)
            ((RECT *)LParam)->right = 93;
        return 55;
    }
    if (Message == WM_NCCALCSIZE && WParam)
    {
        Calls++;
        return 55;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI
DataThread(PVOID Parameter)
{
    HWND *Window = Parameter;
    MSG Message;

    Window[0] = CreateWindowExW(0, L"PointerMessages", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    SetEvent(Window[1]);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

START_TEST(PointerMessages)
{
    WNDCLASSW Class = { 0 };
    NCCALCSIZE_PARAMS Calc;
    HANDLE Thread;
    HWND Window[2];
    DWORD ThreadId;
    DWORD_PTR Reply;
    LRESULT Result;
    BOOL Posted;
    BOOL Copied;
    RECT Rect;
    MSG Message;
    UINT Id;

    for (Id = 0; Id < 32 * ARRAYSIZE(SyncOnly); Id++)
    {
        SetLastError(0xdead);
        Posted = PostThreadMessageW(GetCurrentThreadId(), Id, 0, 1);
        if (SyncOnly[Id / 32] & (1u << (Id % 32)))
            ok(!Posted && GetLastError() == ERROR_MESSAGE_SYNC_ONLY, "0x%x: %d, error %lu\n", Id, Posted, GetLastError());
        else if (Id == 0x0119 || (Id >= 0x0240 && Id <= 0x0257 && Id != 0x024D))
            ok(!Posted && GetLastError() == ERROR_INVALID_MESSAGE, "0x%x: %d, error %lu\n", Id, Posted, GetLastError());
        else
            ok(Posted && GetLastError() == 0xdead, "0x%x: %d, error %lu\n", Id, Posted, GetLastError());
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            ;
    }

    Class.lpfnWndProc = DataProc;
    Class.lpszClassName = L"PointerMessages";
    RegisterClassW(&Class);
    Window[0] = CreateWindowExW(0, L"PointerMessages", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    for (Id = 0; Id < 0x03E0; Id++)
    {
        DWORD Error = 0xdead;

        if (Id == 0x0119 || Id == 0x0240)
            Error = ERROR_INVALID_PARAMETER;
        else if (Id == 0x011B || (Id > 0x0240 && Id <= 0x0257 && Id != 0x024D))
            Error = ERROR_INVALID_MESSAGE;
        else if (IsSystemOnly(Id))
            Error = ERROR_ACCESS_DENIED;
        else if (SyncOnly[Id / 32] & (1u << (Id % 32)))
            Error = ERROR_MESSAGE_SYNC_ONLY;
        SetLastError(0xdead);
        Posted = PostMessageW(Window[0], Id, 0, 0);
        ok(Posted == (Error == 0xdead) && GetLastError() == Error, "0x%x to a window: %d, error %lu\n", Id, Posted, GetLastError());
        while (PeekMessageW(&Message, NULL, WM_NULL + 1, WM_PAINT - 1, PM_REMOVE) || PeekMessageW(&Message, NULL, WM_PAINT + 1, 0xFFFF, PM_REMOVE))
            ;
    }
    DestroyWindow(Window[0]);
    Window[1] = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, DataThread, Window, 0, &ThreadId);
    WaitForSingleObject(Window[1], INFINITE);
    for (Id = WM_DPICHANGED; Id <= WM_GETDPISCALEDSIZE; Id++)
    {
        SetRect(&Rect, 1, 2, 3, 4);
        Calls = 0;
        Got = 0;
        Sent = (LPARAM)&Rect;
        SetLastError(0xdead);
        Result = SendMessageW(Window[0], Id, 0, (LPARAM)&Rect);
        Copied = Id == WM_DPICHANGED || Id == WM_GETDPISCALEDSIZE;
        ok(Result == 55 && Calls == 1, "0x%x: %Id, %u calls, error %lu\n", Id, (ptrdiff_t)Result, Calls, GetLastError());
        ok((Got != Sent) == Copied, "0x%x: got %p, sent %p\n", Id, (PVOID)Got, (PVOID)Sent);
        ok(Seen.left == 1 && Seen.top == 2, "0x%x: seen %s\n", Id, wine_dbgstr_rect(&Seen));
        ok(Id == WM_GETDPISCALEDSIZE || (Seen.right == 3 && Seen.bottom == 4), "0x%x: seen %s\n", Id, wine_dbgstr_rect(&Seen));
        ok(Rect.left == 91 && Rect.top == 92 && Rect.bottom == 4, "0x%x: back %s\n", Id, wine_dbgstr_rect(&Rect));
        ok(Rect.right == (Id == WM_GETDPISCALEDSIZE ? 3 : 93), "0x%x: back %s\n", Id, wine_dbgstr_rect(&Rect));
        if (!Copied)
            continue;
        Calls = 0;
        Result = SendMessageW(Window[0], Id, 0, 16);
        ok(Result == 0 && Calls == 0, "0x%x without data: %Id, %u calls\n", Id, (ptrdiff_t)Result, Calls);
    }
    ZeroMemory(&Calc, sizeof(Calc));
    Calls = 0;
    Result = SendMessageTimeoutW(Window[0], WM_NCCALCSIZE, TRUE, (LPARAM)&Calc, SMTO_NORMAL, 5000, &Reply);
    ok(Result == 0 && Calls == 0, "No position: %Id, %u calls\n", (ptrdiff_t)Result, Calls);
    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Window[1]);
}
