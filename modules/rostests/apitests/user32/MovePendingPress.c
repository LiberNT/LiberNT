/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a held mouse button keeps the mouse with the thread that got the press
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"MovePendingPress"
#define MAX_SEEN 8

typedef struct
{
    HWND Window;
    UINT Message;
    POINT Point;
} SEEN;

static SEEN s_Seen[MAX_SEEN];
static LONG s_Count;
static HWND s_Pressed, s_Over;
static HANDLE s_Ready, s_Asked, s_Answered;

/* The system also tells the window under a still pointer of window changes elsewhere; only the injected input counts */
static void Record(const MSG *Message)
{
    INPUT_MESSAGE_SOURCE Source = { 0 };
    LONG Index;

    if (Message->message != WM_MOUSEMOVE && Message->message != WM_LBUTTONDOWN && Message->message != WM_LBUTTONUP)
        return;
    if (!GetCurrentInputMessageSource(&Source) || Source.originId != IMO_INJECTED)
        return;
    Index = InterlockedIncrement(&s_Count) - 1;
    if (Index < MAX_SEEN)
    {
        s_Seen[Index].Window = Message->hwnd;
        s_Seen[Index].Message = Message->message;
        s_Seen[Index].Point.x = (SHORT)LOWORD(Message->lParam);
        s_Seen[Index].Point.y = (SHORT)HIWORD(Message->lParam);
    }
}

static void Mouse(DWORD Flags, LONG X, LONG Y)
{
    INPUT Input = { 0 };

    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | Flags;
    Input.mi.dx = (X * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
    Input.mi.dy = (Y * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
    SendInput(1, &Input, sizeof(Input));
}

static void Button(DWORD Flags)
{
    INPUT Input = { 0 };

    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = Flags;
    SendInput(1, &Input, sizeof(Input));
}

static void ReadAll(BOOL Capture)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        Record(&Message);
        if (Capture && Message.message == WM_LBUTTONDOWN)
            SetCapture(Message.hwnd);
        DispatchMessageW(&Message);
    }
}

static HWND CreateTest(LONG Y, DWORD ExStyle)
{
    return CreateWindowExW(WS_EX_TOPMOST | ExStyle, CLASSNAME, L"test", WS_POPUP | WS_VISIBLE, 100, Y, 200, 100, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI OverThread(LPVOID Parameter)
{
    DWORD Wait;

    s_Over = CreateTest(300, WS_EX_NOACTIVATE);
    SetEvent(s_Ready);
    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(1, &s_Asked, FALSE, INFINITE, QS_ALLINPUT);
        ReadAll(FALSE);
        if (Wait == WAIT_OBJECT_0)
        {
            if (Parameter == NULL || s_Over == NULL)
                break;
            SetEvent(s_Answered);
        }
    }
    return 0;
}

/* The input is in the queues once SendInput returned, and both threads have read theirs after this */
static void Settle(BOOL OtherThread, BOOL Capture)
{
    ReadAll(Capture);
    if (OtherThread)
    {
        SetEvent(s_Asked);
        while (MsgWaitForMultipleObjects(1, &s_Answered, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
            ReadAll(Capture);
    }
    ReadAll(Capture);
}

typedef enum { NOBODY, PRESSED, OVER } TARGET;

static void Check(const char *What, UINT Expected, const UINT *Messages, const TARGET *Targets, POINT Screen)
{
    UINT Index;

    ok(s_Count == (LONG)Expected, "%s: %ld messages, expected %u\n", What, s_Count, Expected);
    for (Index = 0; Index < Expected && Index < (UINT)min(s_Count, MAX_SEEN); Index++)
    {
        HWND Window = (Targets[Index] == PRESSED) ? s_Pressed : s_Over;
        POINT Point = Screen;

        ok(s_Seen[Index].Message == Messages[Index], "%s: message %u is %x, expected %x\n", What, Index,
           s_Seen[Index].Message, Messages[Index]);
        ok(s_Seen[Index].Window == Window, "%s: message %u went to %s\n", What, Index,
           s_Seen[Index].Window == s_Pressed ? "the pressed window" : "the other window");
        if (Messages[Index] == WM_LBUTTONDOWN)
            continue;
        ScreenToClient(Window, &Point);
        ok(s_Seen[Index].Point.x == Point.x && s_Seen[Index].Point.y == Point.y, "%s: message %u at %ld,%ld, expected %ld,%ld\n",
           What, Index, s_Seen[Index].Point.x, s_Seen[Index].Point.y, Point.x, Point.y);
    }
    s_Count = 0;
}

static void Start(BOOL OtherThread)
{
    ReleaseCapture();
    Mouse(0, 150, 150);
    Settle(OtherThread, FALSE);
    s_Count = 0;
}

static void Test_Held(BOOL OtherThread, BOOL Capture, BOOL ReadFirst)
{
    static const UINT Messages[] = { WM_LBUTTONDOWN, WM_MOUSEMOVE, WM_LBUTTONUP };
    TARGET Holder = Capture ? PRESSED : OtherThread ? NOBODY : OVER;
    TARGET Targets[] = { PRESSED, Holder, Holder };
    UINT Gets = (Holder != NOBODY);
    POINT First = { 160, 350 }, Second = { 170, 360 };

    winetest_push_context("%s, capture %d, press read first %d", OtherThread ? "two threads" : "one thread", Capture, ReadFirst);
    Start(OtherThread);
    Button(MOUSEEVENTF_LEFTDOWN);
    if (ReadFirst)
    {
        Settle(OtherThread, Capture);
        Check("press", 1, Messages, Targets, First);
        Mouse(0, First.x, First.y);
        Settle(OtherThread, Capture);
        Check("move", Gets, Messages + 1, Targets + 1, First);
    }
    else
    {
        Mouse(0, First.x, First.y);
        Settle(OtherThread, Capture);
        Check("press and move", 1 + Gets, Messages, Targets, First);
    }
    Mouse(0, Second.x, Second.y);
    Settle(OtherThread, Capture);
    Check("second move", Gets, Messages + 1, Targets + 1, Second);
    Button(MOUSEEVENTF_LEFTUP);
    Settle(OtherThread, Capture);
    Check("release", Gets, Messages + 2, Targets + 2, Second);

    Start(OtherThread);
    Button(MOUSEEVENTF_LEFTDOWN);
    Mouse(0, First.x, First.y);
    Button(MOUSEEVENTF_LEFTUP);
    Settle(OtherThread, Capture);
    Check("press, move and release", 1 + 2 * Gets, Messages, Targets, First);
    ReleaseCapture();
    winetest_pop_context();
}

static void Test_Threads(BOOL OtherThread)
{
    HANDLE Thread = NULL;
    BOOL Capture;

    if (OtherThread)
    {
        Thread = CreateThread(NULL, 0, OverThread, (LPVOID)1, 0, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        WaitForSingleObject(s_Ready, INFINITE);
    }
    else
    {
        s_Over = CreateTest(300, WS_EX_NOACTIVATE);
    }
    s_Pressed = CreateTest(100, 0);
    ok(s_Over != NULL && s_Pressed != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    SetForegroundWindow(s_Pressed);
    for (Capture = FALSE; Capture <= TRUE; Capture++)
    {
        Test_Held(OtherThread, Capture, TRUE);
        Test_Held(OtherThread, Capture, FALSE);
    }
    DestroyWindow(s_Pressed);
    if (OtherThread)
    {
        s_Over = NULL;
        SetEvent(s_Asked);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    else
    {
        DestroyWindow(s_Over);
    }
}

START_TEST(MovePendingPress)
{
    WNDCLASSW Class = { 0, DefWindowProcW, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, CLASSNAME };
    POINT Saved;

    GetCursorPos(&Saved);
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    s_Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Asked = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Answered = CreateEventW(NULL, FALSE, FALSE, NULL);
    Test_Threads(FALSE);
    Test_Threads(TRUE);
    CloseHandle(s_Ready);
    CloseHandle(s_Asked);
    CloseHandle(s_Answered);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
    SetCursorPos(Saved.x, Saved.y);
}
