/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for SendMessageTimeout
 * PROGRAMMERS:     Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

static DWORD dwThread1;
static DWORD dwThread2;
static HANDLE hThread1;
static HANDLE hThread2;
static HWND hWndThread1;
static HWND hWndThread2;

static
void
TestSendMessageTimeout(
    _In_ HWND hWnd,
    _In_ UINT Msg)
{
    LRESULT ret;
    DWORD_PTR result;

    ret = SendMessageTimeoutW(hWnd, Msg, 0, 0, SMTO_NORMAL, 0, NULL);
    ok(ret == 0, "ret = %Id\n", (ptrdiff_t)ret);

    result = 0x55555555;
    ret = SendMessageTimeoutW(hWnd, Msg, 0, 0, SMTO_NORMAL, 0, &result);
    ok(ret == 0, "ret = %Id\n", (ptrdiff_t)ret);
    ok(result == 0, "result = %Iu\n", (size_t)result);

    ret = SendMessageTimeoutA(hWnd, Msg, 0, 0, SMTO_NORMAL, 0, NULL);
    ok(ret == 0, "ret = %Id\n", (ptrdiff_t)ret);

    result = 0x55555555;
    ret = SendMessageTimeoutA(hWnd, Msg, 0, 0, SMTO_NORMAL, 0, &result);
    ok(ret == 0, "ret = %Id\n", (ptrdiff_t)ret);
    ok(result == 0, "result = %Iu\n", (size_t)result);
}

#define WM_SENDTOOTHERTHREAD (WM_USER + 14)

#define KILL_THREAD1_FLAG 0x40000000
#define KILL_THREAD2_FLAG 0x20000000
#define KILL_THREAD_FLAGS (KILL_THREAD1_FLAG | KILL_THREAD2_FLAG)

static
LRESULT
CALLBACK
WndProc(
    _In_ HWND hWnd,
    _In_ UINT message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (IsDWmMsg(message) || IseKeyMsg(message))
        return DefWindowProcW(hWnd, message, wParam, lParam);

    if (hWnd == hWndThread1)
    {
        RECORD_MESSAGE(1, message, SENT, wParam, lParam);
    }
    else if (hWnd == hWndThread2)
    {
        RECORD_MESSAGE(2, message, SENT, wParam, lParam);
    }
    else
    {
        RECORD_MESSAGE(3, message, SENT, wParam, lParam);
    }

    switch (message)
    {
    case WM_SENDTOOTHERTHREAD:
        if (GetCurrentThreadId() == dwThread1)
        {
            if ((wParam & KILL_THREAD2_FLAG) &&
                (wParam & ~KILL_THREAD_FLAGS) > 10)
            {
                TerminateThread(hThread2, 123);
            }
            if ((wParam & KILL_THREAD1_FLAG) &&
                (wParam & ~KILL_THREAD_FLAGS) > 10)
            {
                TerminateThread(hThread1, 456);
            }
            ok(lParam == dwThread2, "lParam = %Iu, expected %lu\n", (size_t)lParam, dwThread2);
            return SendMessage(hWndThread2, WM_SENDTOOTHERTHREAD, wParam + 1, GetCurrentThreadId());
        }
        else
        {
            ok(lParam == dwThread1, "lParam = %Iu, expected %lu\n", (size_t)lParam, dwThread1);
            return SendMessage(hWndThread1, WM_SENDTOOTHERTHREAD, wParam + 1, GetCurrentThreadId());
        }
    }

    return DefWindowProcW(hWnd, message, wParam, lParam);
}

static
DWORD
WINAPI
Thread1(
    _Inout_opt_ PVOID Parameter)
{
    MSG msg;

    hWndThread1 = CreateWindowExW(0, L"SendTest", NULL, 0,  10, 10, 20, 20,  NULL, NULL, 0, NULL);
    ok(hWndThread1 != NULL, "CreateWindow failed\n");

    while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
    {
        if (!(msg.message > WM_USER || IsDWmMsg(msg.message) || IseKeyMsg(msg.message)))
            RECORD_MESSAGE(1, msg.message, POST, 0, 0);
        DispatchMessageA(&msg);
    }

    ResumeThread(hThread2);

    while (MsgWaitForMultipleObjectsEx(1, &hThread2, FALSE, QS_ALLEVENTS, MWMO_ALERTABLE) != WAIT_OBJECT_0)
    {
        while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
        {
            if (!(msg.message > WM_USER || IsDWmMsg(msg.message) || IseKeyMsg(msg.message)))
                RECORD_MESSAGE(1, msg.message, POST, 0, 0);
            DispatchMessageA(&msg);
        }
    }

    DestroyWindow(hWndThread1);
    while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
    {
        if (!(msg.message > WM_USER || IsDWmMsg(msg.message) || IseKeyMsg(msg.message)))
            RECORD_MESSAGE(1, msg.message, POST, 0, 0);
        DispatchMessageA(&msg);
    }

    return 6;
}

static
DWORD
WINAPI
Thread2(
    _Inout_opt_ PVOID Parameter)
{
    MSG msg;
    LRESULT ret;
    WPARAM wParam;

    hWndThread2 = CreateWindowExW(0, L"SendTest", NULL, 0,  10, 10, 20, 20,  NULL, NULL, 0, NULL);
    ok(hWndThread2 != NULL, "CreateWindow failed\n");

    while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
    {
        if (!(msg.message > WM_USER || IsDWmMsg(msg.message) || IseKeyMsg(msg.message)))
            RECORD_MESSAGE(2, msg.message, POST, 0, 0);
        DispatchMessageA(&msg);
    }

    wParam = (WPARAM)Parameter;
    ret = SendMessage(hWndThread1, WM_SENDTOOTHERTHREAD, wParam, dwThread2);
    ok(ret == 0, "ret = %Id\n", (ptrdiff_t)ret);

    while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
    {
        if (!(msg.message > WM_USER || IsDWmMsg(msg.message) || IseKeyMsg(msg.message)))
            RECORD_MESSAGE(2, msg.message, POST, 0, 0);
        DispatchMessageA(&msg);
    }

    DestroyWindow(hWndThread2);
    while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
    {
        if (!(msg.message > WM_USER || IsDWmMsg(msg.message) || IseKeyMsg(msg.message)))
            RECORD_MESSAGE(2, msg.message, POST, 0, 0);
        DispatchMessageA(&msg);
    }

    return 7;
}

static
void
TestRecursiveInterThreadMessages(
    _In_ BOOL KillThread1,
    _In_ BOOL KillThread2)
{
    PVOID Parameter;
    HANDLE Handles[2];
    BOOL Ret;
    DWORD ExitCode;

    Parameter = UlongToPtr((KillThread1 ? KILL_THREAD1_FLAG : 0) |
                           (KillThread2 ? KILL_THREAD2_FLAG : 0));
    hThread1 = CreateThread(NULL, 0, Thread1, Parameter, CREATE_SUSPENDED, &dwThread1);
    hThread2 = CreateThread(NULL, 0, Thread2, Parameter, CREATE_SUSPENDED, &dwThread2);

    ResumeThread(hThread1);

    Handles[0] = hThread1;
    Handles[1] = hThread2;
    WaitForMultipleObjects(2, Handles, TRUE, INFINITE);

    Ret = GetExitCodeThread(hThread1, &ExitCode);
    ok(Ret == TRUE, "GetExitCodeThread failed with %lu\n", GetLastError());
    if (KillThread1)
        ok(ExitCode == 456, "Thread1 exit code is %lu\n", ExitCode);
    else
        ok(ExitCode == 6, "Thread1 exit code is %lu\n", ExitCode);

    Ret = GetExitCodeThread(hThread2, &ExitCode);
    ok(Ret == TRUE, "GetExitCodeThread failed with %lu\n", GetLastError());
    if (KillThread2)
        ok(ExitCode == 123, "Thread2 exit code is %lu\n", ExitCode);
    else
        ok(ExitCode == 7, "Thread2 exit code is %lu\n", ExitCode);

    CloseHandle(hThread2);
    CloseHandle(hThread1);

    //TRACE_CACHE();
}

#define WM_INFINITE_TEST (WM_USER + 20)

static HANDLE hInfiniteReady;
static HWND hWndInfinite;

static
LRESULT
CALLBACK
InfiniteWndProc(
    _In_ HWND hWnd,
    _In_ UINT message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (message == WM_INFINITE_TEST)
        return 0x1234 + wParam;
    return DefWindowProcW(hWnd, message, wParam, lParam);
}

static
DWORD
WINAPI
InfiniteReceiverThread(
    _Inout_opt_ PVOID Parameter)
{
    MSG msg;

    hWndInfinite = CreateWindowExW(0, L"SendInfiniteTest", NULL, 0, 10, 10, 20, 20, NULL, NULL, 0, NULL);
    ok(hWndInfinite != NULL, "CreateWindow failed\n");
    SetEvent(hInfiniteReady);

    while (GetMessageW(&msg, NULL, 0, 0) > 0)
        DispatchMessageW(&msg);

    DestroyWindow(hWndInfinite);
    return 0;
}

#define WM_NOTIFY_TEST (WM_USER + 21)

static BOOL bNotifyReceived;
static HWND hWndNotifyTarget;
static HANDLE hNotifySent;

static
LRESULT
CALLBACK
NotifyWndProc(
    _In_ HWND hWnd,
    _In_ UINT message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (message == WM_NOTIFY_TEST)
    {
        bNotifyReceived = TRUE;
        return 0;
    }
    return DefWindowProcW(hWnd, message, wParam, lParam);
}

static
DWORD
WINAPI
NotifySenderThread(
    _Inout_opt_ PVOID Parameter)
{
    SendNotifyMessageW(hWndNotifyTarget, WM_NOTIFY_TEST, 0, 0);
    SetEvent(hNotifySent);
    return 0;
}

static
void
TestBlockDoesNotDispatch(void)
{
    HANDLE hThread;
    DWORD_PTR result;
    LRESULT ret;
    MSG msg;

    RegisterSimpleClass(NotifyWndProc, L"SendNotifyTest");
    hWndNotifyTarget = CreateWindowExW(0, L"SendNotifyTest", NULL, 0, 10, 10, 20, 20, NULL, NULL, 0, NULL);
    ok(hWndNotifyTarget != NULL, "CreateWindow failed\n");
    hNotifySent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(hNotifySent != NULL, "CreateEvent failed with %lu\n", GetLastError());
    if (!hWndNotifyTarget || !hNotifySent)
        return;

    bNotifyReceived = FALSE;
    hThread = CreateThread(NULL, 0, NotifySenderThread, NULL, 0, NULL);
    ok(hThread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!hThread)
        return;
    WaitForSingleObject(hNotifySent, INFINITE);
    WaitForSingleObject(hThread, INFINITE);
    CloseHandle(hThread);
    ok(bNotifyReceived == FALSE, "notification dispatched before the send\n");

    result = 0x55555555;
    ret = SendMessageTimeoutW(hWndInfinite, WM_INFINITE_TEST, 4, 0, SMTO_BLOCK, 0x7fffffff, &result);
    ok(ret != 0, "SMTO_BLOCK: ret = %Id, error %lu\n", (ptrdiff_t)ret, GetLastError());
    ok(result == 0x1238, "SMTO_BLOCK: result = %Iu\n", (size_t)result);
    ok(bNotifyReceived == FALSE, "SMTO_BLOCK dispatched a pending sent message\n");

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
    ok(bNotifyReceived == TRUE, "pending sent message was not dispatched by PeekMessage\n");

    DestroyWindow(hWndNotifyTarget);
    CloseHandle(hNotifySent);
}

static
void
TestSuspendedReceiver(HANDLE hThread)
{
    static const UINT Flags[] = { SMTO_NORMAL, SMTO_BLOCK, SMTO_ABORTIFHUNG, SMTO_ERRORONEXIT };
    CONTEXT Context = { 0 };
    DWORD_PTR result;
    LRESULT ret;
    ULONG i;

    ok(SuspendThread(hThread) == 0, "SuspendThread failed with %lu\n", GetLastError());
    Context.ContextFlags = CONTEXT_CONTROL;
    ok(GetThreadContext(hThread, &Context), "GetThreadContext failed with %lu\n", GetLastError());
    for (i = 0; i < _countof(Flags); i++)
    {
        result = 0x55555555;
        SetLastError(0xdeadbeef);
        ret = SendMessageTimeoutW(hWndInfinite, WM_GETICON, ICON_SMALL, 0, Flags[i], 50, &result);
        ok(ret == 0, "suspended, flags %#x: ret = %Id\n", Flags[i], (ptrdiff_t)ret);
        ok(GetLastError() == ERROR_TIMEOUT, "suspended, flags %#x: error %lu\n", Flags[i], GetLastError());
        ok(result == 0, "suspended, flags %#x: result = %Iu\n", Flags[i], (size_t)result);
    }
    ok(ResumeThread(hThread) == 1, "ResumeThread failed with %lu\n", GetLastError());
    ret = SendMessageTimeoutW(hWndInfinite, WM_NULL, 0, 0, SMTO_NORMAL, INFINITE - 1, &result);
    ok(ret == 0 || ret == 1, "resumed: ret = %Id\n", (ptrdiff_t)ret);
}

static
void
TestInfiniteTimeout(void)
{
    HANDLE hThread;
    DWORD dwThread;
    DWORD_PTR result;
    LRESULT ret;

    RegisterSimpleClass(InfiniteWndProc, L"SendInfiniteTest");

    hInfiniteReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(hInfiniteReady != NULL, "CreateEvent failed with %lu\n", GetLastError());
    hThread = CreateThread(NULL, 0, InfiniteReceiverThread, NULL, 0, &dwThread);
    ok(hThread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!hThread || !hInfiniteReady)
        return;
    WaitForSingleObject(hInfiniteReady, INFINITE);

    result = 0x55555555;
    SetLastError(0xdeadbeef);
    ret = SendMessageTimeoutW(hWndInfinite, WM_INFINITE_TEST, 1, 0, SMTO_BLOCK, INFINITE, &result);
    ok(ret == 0, "SMTO_BLOCK INFINITE: ret = %Id\n", (ptrdiff_t)ret);
    ok(GetLastError() == ERROR_TIMEOUT, "SMTO_BLOCK INFINITE: error %lu\n", GetLastError());
    ok(result == 0, "SMTO_BLOCK INFINITE: result = %Iu\n", (size_t)result);

    result = 0x55555555;
    SetLastError(0xdeadbeef);
    ret = SendMessageTimeoutW(hWndInfinite, WM_INFINITE_TEST, 2, 0, SMTO_NORMAL, INFINITE, &result);
    ok(ret == 0, "SMTO_NORMAL INFINITE: ret = %Id\n", (ptrdiff_t)ret);
    ok(GetLastError() == ERROR_TIMEOUT, "SMTO_NORMAL INFINITE: error %lu\n", GetLastError());
    ok(result == 0, "SMTO_NORMAL INFINITE: result = %Iu\n", (size_t)result);

    result = 0x55555555;
    ret = SendMessageTimeoutW(hWndInfinite, WM_INFINITE_TEST, 3, 0, SMTO_BLOCK, 0x7fffffff, &result);
    ok(ret != 0, "SMTO_BLOCK 0x7fffffff: ret = %Id, error %lu\n", (ptrdiff_t)ret, GetLastError());
    ok(result == 0x1237, "SMTO_BLOCK 0x7fffffff: result = %Iu\n", (size_t)result);

    TestBlockDoesNotDispatch();
    TestSuspendedReceiver(hThread);

    PostThreadMessageW(dwThread, WM_QUIT, 0, 0);
    WaitForSingleObject(hThread, INFINITE);
    CloseHandle(hThread);
    CloseHandle(hInfiniteReady);
}

START_TEST(SendMessageTimeout)
{
    TestInfiniteTimeout();

    TestSendMessageTimeout(NULL, WM_USER);
    TestSendMessageTimeout(NULL, WM_PAINT);
    TestSendMessageTimeout(NULL, WM_GETICON);

    RegisterSimpleClass(WndProc, L"SendTest");

    TestRecursiveInterThreadMessages(FALSE, FALSE);
    TestRecursiveInterThreadMessages(FALSE, TRUE);
    TestRecursiveInterThreadMessages(TRUE, FALSE);
    TestRecursiveInterThreadMessages(TRUE, TRUE);
}
