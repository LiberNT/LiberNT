/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A WM_COPYDATA whose size does not fit is refused without copying anything
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "../win32nt.h"

#define SEND_TIMEOUT 5000

static HANDLE g_Ready;
static volatile LONG g_Copies;

static LRESULT CALLBACK ReceiverProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_COPYDATA)
        InterlockedIncrement(&g_Copies);
    return 7;
}

static DWORD WINAPI ReceiverThread(PVOID param)
{
    MSG message;
    HWND *window = (HWND *)param;

    *window = CreateWindowExW(0, L"SendMessageCopyDataSize", L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL,
                              GetModuleHandleW(NULL), NULL);
    SetEvent(g_Ready);
    while (GetMessageW(&message, NULL, 0, 0) > 0)
        DispatchMessageW(&message);
    return 0;
}

/* Sends WM_COPYDATA to hwnd through the system call; returns the message result and how often it was delivered */
static ULONG_PTR SendCopyData(HWND hwnd, DWORD cbData, LONG *copies)
{
    COPYDATASTRUCT cds;
    DOSENDMESSAGE dsm;
    BYTE data[16];
    LONG before = g_Copies;
    ULONG_PTR result;

    ZeroMemory(data, sizeof(data));
    cds.dwData = 0x1234;
    cds.cbData = cbData;
    cds.lpData = data;
    dsm.uFlags = SMTO_NORMAL;
    dsm.uTimeout = SEND_TIMEOUT;
    dsm.Result = 0;
    SetLastError(0xdeadbeef);
    result = NtUserMessageCall(hwnd, WM_COPYDATA, 0, (LPARAM)&cds, (ULONG_PTR)&dsm, FNID_SENDMESSAGEWTOOPTION, FALSE);
    *copies = g_Copies - before;
    return result;
}

static void TestSizes(HWND hwnd)
{
    LONG copies;
    DWORD error;

    ok(SendCopyData(hwnd, 16, &copies) == 7 && copies == 1, "%p: a small copy is delivered: %ld\n", hwnd, copies);

    SendCopyData(hwnd, 0xFFFFFFF5, &copies);
    error = GetLastError();
    ok(copies == 0 && error == ERROR_INVALID_PARAMETER, "%p: a size of 0xFFFFFFF5 is refused: %ld %lu\n", hwnd, copies,
       error);

    SendCopyData(hwnd, 0xFFFFFFFF, &copies);
    error = GetLastError();
    ok(copies == 0 && error == ERROR_INVALID_PARAMETER, "%p: a size of 0xFFFFFFFF is refused: %ld %lu\n", hwnd, copies,
       error);

    ok(SendCopyData(hwnd, 16, &copies) == 7 && copies == 1, "%p: the next copy is delivered: %ld\n", hwnd, copies);
}

START_TEST(SendMessageCopyDataSize)
{
    WNDCLASSW wc = { 0 };
    HANDLE thread;
    HWND own, shared;
    DWORD tid;

    wc.lpfnWndProc = ReceiverProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SendMessageCopyDataSize";
    ok(RegisterClassW(&wc) != 0, "RegisterClass failed: %lu\n", GetLastError());
    g_Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    thread = CreateThread(NULL, 0, ReceiverThread, &shared, 0, &tid);
    ok(thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!thread)
        return;
    ok(WaitForSingleObject(g_Ready, INFINITE) == WAIT_OBJECT_0 && IsWindow(shared),
       "the receiver window exists\n");

    TestSizes(shared);

    own = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL,
                          GetModuleHandleW(NULL), NULL);
    ok(IsWindow(own), "the window of this thread exists: %lu\n", GetLastError());
    TestSizes(own);

    PostThreadMessageW(tid, WM_QUIT, 0, 0);
    ok(WaitForSingleObject(thread, SEND_TIMEOUT) == WAIT_OBJECT_0, "the receiver thread exits\n");
    CloseHandle(thread);
    CloseHandle(g_Ready);
}
