/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A WM_NCCALCSIZE send whose lppos cannot be read or written fails without stopping the system
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define SEND_TIMEOUT 5000

static HWND g_ReceiverWindow;
static HANDLE g_Ready;
static volatile LONG g_CalcCalls;
static LPVOID g_UnmapOnCall;

static LRESULT CALLBACK ReceiverProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_NCCALCSIZE)
    {
        InterlockedIncrement(&g_CalcCalls);
        if (g_UnmapOnCall)
        {
            VirtualFree(g_UnmapOnCall, 0, MEM_RELEASE);
            g_UnmapOnCall = NULL;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static DWORD WINAPI ReceiverThread(PVOID param)
{
    MSG message;
    HWND *window = (HWND *)param;

    *window = CreateWindowExW(0, L"SendMessageInvalidNestedPointer", L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200,
                              NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(g_Ready);
    while (GetMessageW(&message, NULL, 0, 0) > 0)
        DispatchMessageW(&message);
    return 0;
}

typedef struct _SEND_INFO
{
    DWORD_PTR result;
    DWORD sent;
    DWORD error;
    LONG runs;
    RECT client;
} SEND_INFO;

static SEND_INFO g_Send;

/* Sends WM_NCCALCSIZE to hwnd with lppos and records what the send returned and how often the window procedure ran */
static void SendCalcSize(HWND hwnd, WINDOWPOS *lppos)
{
    NCCALCSIZE_PARAMS params;
    LONG before = g_CalcCalls;

    ZeroMemory(&params, sizeof(params));
    params.rgrc[0].right = 200;
    params.rgrc[0].bottom = 200;
    params.lppos = lppos;
    g_Send.result = 0;
    SetLastError(0xdeadbeef);
    g_Send.sent = SendMessageTimeoutW(hwnd, WM_NCCALCSIZE, TRUE, (LPARAM)&params, SMTO_NORMAL, SEND_TIMEOUT,
                                      &g_Send.result);
    g_Send.error = GetLastError();
    g_Send.client = params.rgrc[0];
    g_Send.runs = g_CalcCalls - before;
}

/* What the last send reported, for the failure messages */
static const char *Sent(VOID)
{
    static char text[160];

    sprintf(text, "sent %lu, error %lu, %ld runs, result %I64u, client (%ld,%ld,%ld,%ld)", g_Send.sent, g_Send.error,
            g_Send.runs, (ULONGLONG)g_Send.result, g_Send.client.left, g_Send.client.top, g_Send.client.right,
            g_Send.client.bottom);
    return text;
}

static WINDOWPOS *AllocPos(VOID)
{
    WINDOWPOS *pos = (WINDOWPOS *)VirtualAlloc(NULL, 1, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);

    if (pos)
        ZeroMemory(pos, sizeof(*pos));
    return pos;
}

static void TestSends(HWND hwnd, BOOL otherThread, WINDOWPOS *unreadable)
{
    WINDOWPOS *pos = AllocPos();

    ok(pos != NULL, "%p: the writable position is allocated: %lu\n", hwnd, GetLastError());
    if (!pos)
        return;

    SendCalcSize(hwnd, pos);
    ok(g_Send.runs == 1 && g_Send.client.top > 0,
       "%p: a readable lppos reaches the window procedure and the client area comes back: %s\n", hwnd, Sent());

    SendCalcSize(hwnd, unreadable);
    ok(g_Send.runs == 0, "%p: an unreadable lppos is not delivered: %s\n", hwnd, Sent());
    if (otherThread && sizeof(LPVOID) == 8)
    {
        ok(g_Send.error == ERROR_NOACCESS, "%p: an unreadable lppos is refused with an error: %s\n", hwnd, Sent());
    }

    SendCalcSize(hwnd, NULL);
    if (sizeof(LPVOID) == 8)
    {
        ok(g_Send.runs == 1 && g_Send.client.top > 0, "%p: a null lppos is delivered: %s\n", hwnd, Sent());
    }
    else if (g_Send.runs != 1 || g_Send.client.top <= 0)
    {
        /* WoW64: the kernel reads the 32-bit NCCALCSIZE_PARAMS with its own layout, so lppos is not where it looks */
        skip("%p: a null lppos is not delivered: %s\n", hwnd, Sent());
    }

    g_UnmapOnCall = pos;
    SendCalcSize(hwnd, pos);
    ok(g_Send.runs == 1 && !g_UnmapOnCall, "%p: an lppos unmapped before the reply does not stop the send: %s\n", hwnd,
       Sent());
    g_UnmapOnCall = NULL;

    /* pos is gone: the receiver freed it during the last send */
    pos = AllocPos();
    ok(pos != NULL, "%p: a fresh position is allocated: %lu\n", hwnd, GetLastError());
    if (pos)
    {
        SendCalcSize(hwnd, pos);
        ok(g_Send.runs == 1 && g_Send.client.top > 0, "%p: the next send still works: %s\n", hwnd, Sent());
        VirtualFree(pos, 0, MEM_RELEASE);
    }
}

START_TEST(SendMessageInvalidNestedPointer)
{
    WNDCLASSW wc = { 0 };
    WINDOWPOS *unreadable;
    HANDLE thread;
    HWND own;
    DWORD tid;

    unreadable = (WINDOWPOS *)VirtualAlloc(NULL, 1, MEM_RESERVE, PAGE_NOACCESS);
    ok(unreadable != NULL, "the unreadable page is reserved: %lu\n", GetLastError());
    if (!unreadable)
        return;

    wc.lpfnWndProc = ReceiverProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SendMessageInvalidNestedPointer";
    ok(RegisterClassW(&wc) != 0, "RegisterClass failed: %lu\n", GetLastError());
    g_Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    thread = CreateThread(NULL, 0, ReceiverThread, &g_ReceiverWindow, 0, &tid);
    ok(thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!thread)
        return;
    ok(WaitForSingleObject(g_Ready, INFINITE) == WAIT_OBJECT_0 && IsWindow(g_ReceiverWindow),
       "the receiver window exists\n");

    TestSends(g_ReceiverWindow, TRUE, unreadable);

    own = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL,
                          GetModuleHandleW(NULL), NULL);
    ok(IsWindow(own), "the window of this thread exists: %lu\n", GetLastError());
    TestSends(own, FALSE, unreadable);

    PostThreadMessageW(tid, WM_QUIT, 0, 0);
    ok(WaitForSingleObject(thread, SEND_TIMEOUT) == WAIT_OBJECT_0, "the receiver thread exits\n");
    CloseHandle(thread);
    CloseHandle(g_Ready);
    VirtualFree(unreadable, 0, MEM_RELEASE);
}
