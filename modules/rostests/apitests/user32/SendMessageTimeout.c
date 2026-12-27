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


#define WM_FLAGS_TEST (WM_USER + 22)
#define WM_EXIT_TEST (WM_USER + 23)

static
LRESULT
CALLBACK
FlagsWndProc(
    _In_ HWND hWnd,
    _In_ UINT message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (message == WM_FLAGS_TEST)
        return 0x1234;
    return DefWindowProcW(hWnd, message, wParam, lParam);
}

typedef struct _EXIT_TEST_CASE
{
    HWND Window;
    HANDLE ReadyEvent;
    HANDLE EnteredEvent;
    HANDLE ReceiverThread;
    HANDLE SenderThread;
    DWORD ReceiverThreadId;
    DWORD SenderThreadId;
    UINT Flags;
    LRESULT Ret;
    DWORD Error;
    DWORD_PTR Result;
} EXIT_TEST_CASE;

static EXIT_TEST_CASE *ExitTestCase;

static
LRESULT
CALLBACK
ExitWndProc(
    _In_ HWND hWnd,
    _In_ UINT message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (message == WM_EXIT_TEST)
    {
        SetEvent(ExitTestCase->EnteredEvent);
        ExitThread(0);
    }
    return DefWindowProcW(hWnd, message, wParam, lParam);
}

static
DWORD
WINAPI
ExitReceiverThread(
    _Inout_opt_ PVOID Parameter)
{
    EXIT_TEST_CASE *TestCase = Parameter;
    MSG msg;

    TestCase->Window = CreateWindowExW(0, L"SendExitTest", NULL, 0, 10, 10, 20, 20, NULL, NULL, 0, NULL);
    ok(TestCase->Window != NULL, "CreateWindow failed\n");
    SetEvent(TestCase->ReadyEvent);

    while (GetMessageW(&msg, NULL, 0, 0) > 0)
        DispatchMessageW(&msg);

    if (TestCase->Window)
        DestroyWindow(TestCase->Window);
    return 0;
}

static
DWORD
WINAPI
ExitSenderThread(
    _Inout_opt_ PVOID Parameter)
{
    EXIT_TEST_CASE *TestCase = Parameter;

    TestCase->Result = 0x55555555;
    SetLastError(0xdeadbeef);
    TestCase->Ret = SendMessageTimeoutW(TestCase->Window,
                                        WM_EXIT_TEST,
                                        0,
                                        0,
                                        TestCase->Flags,
                                        1000,
                                        &TestCase->Result);
    TestCase->Error = GetLastError();
    return 0;
}

static
void
RunExitTestCase(
    _In_ UINT Flags,
    _In_ BOOL ExpectErrorOnExit)
{
    EXIT_TEST_CASE TestCase;
    BOOL Entered;

    ZeroMemory(&TestCase, sizeof(TestCase));
    TestCase.Flags = Flags;
    TestCase.ReadyEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(TestCase.ReadyEvent != NULL, "CreateEvent failed with %lu\n", GetLastError());
    TestCase.EnteredEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(TestCase.EnteredEvent != NULL, "CreateEvent failed with %lu\n", GetLastError());
    if (!TestCase.ReadyEvent || !TestCase.EnteredEvent)
        return;

    ExitTestCase = &TestCase;
    TestCase.ReceiverThread = CreateThread(NULL, 0, ExitReceiverThread, &TestCase, 0, &TestCase.ReceiverThreadId);
    ok(TestCase.ReceiverThread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!TestCase.ReceiverThread)
        goto Cleanup;
    WaitForSingleObject(TestCase.ReadyEvent, INFINITE);

    TestCase.SenderThread = CreateThread(NULL, 0, ExitSenderThread, &TestCase, 0, &TestCase.SenderThreadId);
    ok(TestCase.SenderThread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!TestCase.SenderThread)
        goto Cleanup;
    WaitForSingleObject(TestCase.SenderThread, INFINITE);

    Entered = WaitForSingleObject(TestCase.EnteredEvent, 0) == WAIT_OBJECT_0;
    ok(Entered, "receiver did not enter the test message\n");
    if (ExpectErrorOnExit)
    {
        ok(TestCase.Ret == 0, "SMTO_ERRORONEXIT: ret = %Id\n", (ptrdiff_t)TestCase.Ret);
        ok(TestCase.Error == ERROR_INVALID_WINDOW_HANDLE, "SMTO_ERRORONEXIT: error %lu\n", TestCase.Error);
    }
    else
    {
        ok(TestCase.Ret != 0, "SMTO_NORMAL: ret = %Id\n", (ptrdiff_t)TestCase.Ret);
        ok(TestCase.Error == 0xdeadbeef, "SMTO_NORMAL: error %lx\n", TestCase.Error);
    }
    ok(TestCase.Result == 0, "result = %Iu\n", (size_t)TestCase.Result);

Cleanup:
    if (TestCase.ReceiverThread)
    {
        PostThreadMessageW(TestCase.ReceiverThreadId, WM_QUIT, 0, 0);
        WaitForSingleObject(TestCase.ReceiverThread, INFINITE);
        CloseHandle(TestCase.ReceiverThread);
    }
    if (TestCase.SenderThread)
        CloseHandle(TestCase.SenderThread);
    if (TestCase.ReadyEvent)
        CloseHandle(TestCase.ReadyEvent);
    if (TestCase.EnteredEvent)
        CloseHandle(TestCase.EnteredEvent);
    ExitTestCase = NULL;
}

static
void
TestErrorOnExit(void)
{
    HWND hWnd;
    DWORD_PTR result;
    DWORD error;
    LRESULT ret;

    RegisterSimpleClass(FlagsWndProc, L"SendFlagsTest");
    RegisterSimpleClass(ExitWndProc, L"SendExitTest");

    hWnd = CreateWindowExW(0, L"SendFlagsTest", NULL, 0, 10, 10, 20, 20, NULL, NULL, 0, NULL);
    ok(hWnd != NULL, "CreateWindow failed\n");
    if (!hWnd)
        return;

    result = 0x55555555;
    SetLastError(0xdeadbeef);
    ret = SendMessageTimeoutW(hWnd, WM_FLAGS_TEST, 0, 0, SMTO_ERRORONEXIT, 1000, &result);
    error = GetLastError();
    ok(ret != 0, "W acceptance: ret = %Id\n", (ptrdiff_t)ret);
    ok(error == 0xdeadbeef, "W acceptance: error %lx\n", error);
    ok(result == 0x1234, "W acceptance: result = %Iu\n", (size_t)result);

    result = 0x55555555;
    SetLastError(0xdeadbeef);
    ret = SendMessageTimeoutA(hWnd, WM_FLAGS_TEST, 0, 0, SMTO_ERRORONEXIT, 1000, &result);
    error = GetLastError();
    ok(ret != 0, "A acceptance: ret = %Id\n", (ptrdiff_t)ret);
    ok(error == 0xdeadbeef, "A acceptance: error %lx\n", error);
    ok(result == 0x1234, "A acceptance: result = %Iu\n", (size_t)result);

    result = 0x55555555;
    SetLastError(0xdeadbeef);
    ret = SendMessageTimeoutW(hWnd, WM_FLAGS_TEST, 0, 0, 0x40, 1000, &result);
    error = GetLastError();
    ok(ret != 0, "flag 0x40: ret = %Id\n", (ptrdiff_t)ret);
    ok(error == 0xdeadbeef, "flag 0x40: error %lx\n", error);
    ok(result == 0x1234, "flag 0x40: result = %Iu\n", (size_t)result);

    result = 0x55555555;
    SetLastError(0xdeadbeef);
    ret = SendMessageTimeoutW(hWnd, WM_FLAGS_TEST, 0, 0, 0x80, 1000, &result);
    error = GetLastError();
    ok(ret == 0, "flag 0x80 W: ret = %Id\n", (ptrdiff_t)ret);
    ok(error == 0xdeadbeef, "flag 0x80 W: error %lx\n", error);
    ok(result == 0x55555555, "flag 0x80 W: result = %Iu\n", (size_t)result);

    result = 0x55555555;
    SetLastError(0xdeadbeef);
    ret = SendMessageTimeoutA(hWnd, WM_FLAGS_TEST, 0, 0, 0x80, 1000, &result);
    error = GetLastError();
    ok(ret == 0, "flag 0x80 A: ret = %Id\n", (ptrdiff_t)ret);
    ok(error == 0xdeadbeef, "flag 0x80 A: error %lx\n", error);
    ok(result == 0x55555555, "flag 0x80 A: result = %Iu\n", (size_t)result);

    DestroyWindow(hWnd);

    RunExitTestCase(SMTO_NORMAL, FALSE);
    RunExitTestCase(SMTO_ERRORONEXIT, TRUE);
    RunExitTestCase(SMTO_BLOCK | SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, TRUE);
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

    PostThreadMessageW(dwThread, WM_QUIT, 0, 0);
    WaitForSingleObject(hThread, INFINITE);
    CloseHandle(hThread);
    CloseHandle(hInfiniteReady);
}

START_TEST(SendMessageTimeout)
{
    TestErrorOnExit();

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
