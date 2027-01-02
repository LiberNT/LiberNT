/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Repeated reads of a key state see every change of it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

/* Keys no layout uses, and two more a small cache could keep in the same place */
#define TEST_KEY VK_F20
#define NEAR_KEY (VK_F20 + 0x20)
#define FAR_KEY (VK_F20 - 0x60)

typedef struct _KEY_READER
{
    HANDLE Read;
    HANDLE Done;
    HANDLE Attach;
    DWORD Creator;
    SHORT State[3];
} KEY_READER;

static void
Key(BYTE Vk, BOOL Down)
{
    keybd_event(Vk, 0, Down ? 0 : KEYEVENTF_KEYUP, 0);
}

static int
Pump(UINT Message)
{
    int Count = 0;
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        Count += Msg.message == Message;
        DispatchMessageW(&Msg);
    }
    return Count;
}

static void
CheckAsync(int Line, int Vk, SHORT First, SHORT Next)
{
    SHORT State[3];
    int i;

    for (i = 0; i < 3; i++)
        State[i] = GetAsyncKeyState(Vk);
    ok_(__FILE__, Line)(State[0] == First, "Key %#x: first read %#x instead of %#x\n", Vk, (USHORT)State[0], (USHORT)First);
    ok_(__FILE__, Line)(State[1] == Next && State[2] == Next, "Key %#x: next reads %#x, %#x instead of %#x\n", Vk,
                        (USHORT)State[1], (USHORT)State[2], (USHORT)Next);
}

static void
CheckState(int Line, int Vk, BOOL Down, BOOL Toggled)
{
    SHORT State[3];
    int i;

    for (i = 0; i < 3; i++)
        State[i] = GetKeyState(Vk);
    ok_(__FILE__, Line)(!!(State[0] & 0x8000) == Down && (State[0] & 1) == Toggled,
                        "Key %#x: state %#x instead of down %d, toggled %d\n", Vk, (USHORT)State[0], Down, Toggled);
    ok_(__FILE__, Line)(State[1] == State[0] && State[2] == State[0], "Key %#x: states %#x, %#x after %#x\n", Vk,
                        (USHORT)State[1], (USHORT)State[2], (USHORT)State[0]);
}

static DWORD WINAPI
ReaderThread(PVOID Parameter)
{
    KEY_READER *Reader = Parameter;
    MSG Msg;

    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    Reader->State[0] = GetKeyState(TEST_KEY);
    SetEvent(Reader->Done);
    WaitForSingleObject(Reader->Read, INFINITE);
    Reader->State[1] = GetKeyState(TEST_KEY);
    SetEvent(Reader->Done);
    WaitForSingleObject(Reader->Attach, INFINITE);
    Reader->State[2] = GetKeyState(TEST_KEY);
    SetEvent(Reader->Done);
    WaitForSingleObject(Reader->Read, INFINITE);
    return 0;
}

static void
Threads(void)
{
    KEY_READER Reader = { 0 };
    HANDLE Thread;
    BYTE Keys[256];
    DWORD Id;

    Reader.Read = CreateEventW(NULL, FALSE, FALSE, NULL);
    Reader.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Reader.Attach = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, ReaderThread, &Reader, 0, &Id);
    ok(Thread != NULL, "No thread\n");
    WaitForSingleObject(Reader.Done, INFINITE);
    ok(!(Reader.State[0] & 0x8000), "The key starts down: %#x\n", (USHORT)Reader.State[0]);

    /* The state of one input queue is not that of another */
    ok(GetKeyboardState(Keys), "No keyboard state\n");
    Keys[TEST_KEY] = 0x80;
    ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
    CheckState(__LINE__, TEST_KEY, TRUE, FALSE);
    SetEvent(Reader.Read);
    WaitForSingleObject(Reader.Done, INFINITE);
    ok(!(Reader.State[1] & 0x8000), "Another queue sees the key down: %#x\n", (USHORT)Reader.State[1]);

    /* Until both threads share one */
    ok(AttachThreadInput(Id, GetCurrentThreadId(), TRUE), "The input was not attached: %lu\n", GetLastError());
    ok(GetKeyboardState(Keys), "No keyboard state\n");
    Keys[TEST_KEY] = 0x80;
    ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
    SetEvent(Reader.Attach);
    WaitForSingleObject(Reader.Done, INFINITE);
    ok(!!(Reader.State[2] & 0x8000), "The shared queue has the key up: %#x\n", (USHORT)Reader.State[2]);
    Keys[TEST_KEY] = 0;
    ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
    CheckState(__LINE__, TEST_KEY, FALSE, FALSE);
    ok(AttachThreadInput(Id, GetCurrentThreadId(), FALSE), "The input was not detached: %lu\n", GetLastError());

    SetEvent(Reader.Read);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Reader.Read);
    CloseHandle(Reader.Done);
    CloseHandle(Reader.Attach);
}

static void
Button(BOOL Down)
{
    mouse_event(Down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP, 0, 0, 0, 0);
}

static void
Press(BYTE Vk, BOOL Down)
{
    if (Vk == VK_MBUTTON)
        Button(Down);
    else
        Key(Vk, Down);
}

/* What the thread read of a key itself is not replaced with the toggles the keyboard has */
static void
ToggledBefore(BYTE Vk)
{
    BYTE Keys[256] = { 0 };
    int i;

    for (i = 0; i < 2; i++)
    {
        Press(Vk, TRUE);
        Press(Vk, FALSE);
        Pump(0);
        ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
        CheckState(__LINE__, Vk, FALSE, FALSE);
        Press(Vk, TRUE);
        Pump(0);
        CheckState(__LINE__, Vk, TRUE, TRUE);
        Press(Vk, FALSE);
        Pump(0);
        CheckState(__LINE__, Vk, FALSE, TRUE);
        Press(Vk, TRUE);
        Press(Vk, FALSE);
        Pump(0);
        CheckState(__LINE__, Vk, FALSE, FALSE);
    }
    ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
}

static UINT ClickLoss;
static UINT Clicks, DoubleClicks;

static LRESULT CALLBACK
ClickProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NCHITTEST)
        return ClickLoss == 1 ? HTTRANSPARENT : ClickLoss == 4 ? HTERROR : HTCLIENT;
    if (Message == WM_MOUSEACTIVATE)
        return ClickLoss == 2 ? MA_NOACTIVATEANDEAT : MA_NOACTIVATE;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK
ClickHook(int Code, WPARAM WParam, LPARAM LParam)
{
    if (Code >= 0 && (WParam == WM_MBUTTONDOWN || WParam == WM_MBUTTONDBLCLK || WParam == WM_MBUTTONUP))
    {
        Clicks += WParam == WM_MBUTTONDOWN;
        DoubleClicks += WParam == WM_MBUTTONDBLCLK;
        return 1;
    }
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

/* The button state follows a click on the way to the window, whether the window gets it or not */
static void
LostClicks(HWND Active)
{
    HWND Window;
    HHOOK Hook;

    Window = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"Clicks", WS_POPUP | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, NULL,
                             NULL);
    ok(Window != NULL, "No window\n");
    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)ClickProc);
    for (ClickLoss = 0; ClickLoss < 5; ClickLoss++)
    {
        Hook = NULL;
        if (ClickLoss == 2)
            SetActiveWindow(Active);
        if (ClickLoss == 3)
            Hook = SetWindowsHookExW(WH_MOUSE, ClickHook, NULL, GetCurrentThreadId());
        ok((Hook != NULL) == (ClickLoss == 3), "No hook\n");
        ToggledBefore(VK_MBUTTON);
        if (Hook != NULL)
            UnhookWindowsHookEx(Hook);
    }
    ok(Clicks == 6 && DoubleClicks == 0, "The hook got %u clicks and %u double clicks\n", Clicks, DoubleClicks);
    DestroyWindow(Window);
}

static DWORD WINAPI
OtherWindowThread(PVOID Parameter)
{
    KEY_READER *Reader = Parameter;
    HWND Window = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"Other", WS_POPUP | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL,
                                  NULL, NULL);

    SetForegroundWindow(Window);
    Pump(0);
    Reader->State[0] = GetForegroundWindow() == Window;
    SetEvent(Reader->Done);
    WaitForSingleObject(Reader->Read, INFINITE);
    Reader->State[1] = (SHORT)Pump(WM_KEYUP);
    SetEvent(Reader->Done);
    WaitForSingleObject(Reader->Attach, INFINITE);
    DestroyWindow(Window);
    return 0;
}

/* A key that goes up over another window is not down here any more */
static void
ReleasedElsewhere(HWND Window)
{
    KEY_READER Reader = { 0 };
    BYTE Keys[256] = { 0 };
    HANDLE Thread;

    Reader.Read = CreateEventW(NULL, FALSE, FALSE, NULL);
    Reader.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Reader.Attach = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
    Key(TEST_KEY, TRUE);
    ok(Pump(WM_KEYDOWN) == 1, "No key message\n");
    CheckState(__LINE__, TEST_KEY, TRUE, TRUE);
    Thread = CreateThread(NULL, 0, OtherWindowThread, &Reader, 0, NULL);
    ok(Thread != NULL, "No thread\n");
    WaitForSingleObject(Reader.Done, INFINITE);
    ok(Reader.State[0], "The other window is not in the foreground\n");
    Pump(0);
    Key(TEST_KEY, FALSE);
    SetEvent(Reader.Read);
    WaitForSingleObject(Reader.Done, INFINITE);
    ok(Reader.State[1] == 1, "The other window got %d key messages\n", Reader.State[1]);
    Pump(0);
    CheckState(__LINE__, TEST_KEY, FALSE, TRUE);
    SetEvent(Reader.Attach);
    WaitForSingleObject(Thread, INFINITE);
    SetForegroundWindow(Window);
    Pump(0);
    Key(TEST_KEY, TRUE);
    Key(TEST_KEY, FALSE);
    Pump(0);
    CloseHandle(Thread);
    CloseHandle(Reader.Read);
    CloseHandle(Reader.Done);
    CloseHandle(Reader.Attach);
}

START_TEST(KeyStateRepeat)
{
    HWND Window;
    BYTE Keys[256];
    int i;

    Window = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"Key states", WS_POPUP | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL,
                             NULL, NULL);
    ok(Window != NULL, "No window\n");
    SetForegroundWindow(Window);
    SetFocus(Window);
    Pump(0);
    if (GetForegroundWindow() != Window)
    {
        skip("The window is not in the foreground\n");
        DestroyWindow(Window);
        return;
    }

    for (i = 0; i < 3; i++)
    {
        const BYTE Vk = i == 0 ? TEST_KEY : i == 1 ? NEAR_KEY : FAR_KEY;
        GetAsyncKeyState(Vk);
        CheckAsync(__LINE__, Vk, 0, 0);
        CheckState(__LINE__, Vk, FALSE, FALSE);
    }

    /* The keyboard moves: each read sees it at once, and the press is reported once */
    Key(TEST_KEY, TRUE);
    CheckAsync(__LINE__, TEST_KEY, (SHORT)0x8001, (SHORT)0x8000);
    CheckAsync(__LINE__, NEAR_KEY, 0, 0);
    CheckAsync(__LINE__, FAR_KEY, 0, 0);
    CheckAsync(__LINE__, TEST_KEY, (SHORT)0x8000, (SHORT)0x8000);
    Key(TEST_KEY, FALSE);
    CheckAsync(__LINE__, TEST_KEY, 0, 0);
    Key(TEST_KEY, TRUE);
    Key(TEST_KEY, FALSE);
    CheckAsync(__LINE__, TEST_KEY, 1, 0);

    /* The state of the queue follows the messages the thread takes */
    CheckState(__LINE__, TEST_KEY, FALSE, FALSE);
    ok(Pump(WM_KEYDOWN) == 2, "Not two key messages\n");
    CheckState(__LINE__, TEST_KEY, FALSE, FALSE);
    Key(TEST_KEY, TRUE);
    CheckState(__LINE__, TEST_KEY, FALSE, FALSE);
    ok(Pump(WM_KEYDOWN) == 1, "No key message\n");
    CheckState(__LINE__, TEST_KEY, TRUE, TRUE);
    Key(TEST_KEY, FALSE);
    CheckState(__LINE__, TEST_KEY, TRUE, TRUE);
    ok(Pump(WM_KEYUP) == 1, "No key message\n");
    CheckState(__LINE__, TEST_KEY, FALSE, TRUE);
    Key(TEST_KEY, TRUE);
    Key(TEST_KEY, FALSE);
    Pump(0);
    CheckState(__LINE__, TEST_KEY, FALSE, FALSE);

    /* A state the program sets */
    ok(GetKeyboardState(Keys), "No keyboard state\n");
    Keys[TEST_KEY] = 0x81;
    Keys[NEAR_KEY] = 0x01;
    ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
    CheckState(__LINE__, TEST_KEY, TRUE, TRUE);
    CheckState(__LINE__, NEAR_KEY, FALSE, TRUE);
    CheckState(__LINE__, FAR_KEY, FALSE, FALSE);
    CheckState(__LINE__, TEST_KEY, TRUE, TRUE);
    Keys[TEST_KEY] = Keys[NEAR_KEY] = 0;
    ok(SetKeyboardState(Keys), "The keyboard state was not set\n");
    CheckState(__LINE__, TEST_KEY, FALSE, FALSE);
    CheckState(__LINE__, NEAR_KEY, FALSE, FALSE);

    Threads();

    SetCursorPos(50, 50);
    Pump(0);
    ToggledBefore(TEST_KEY);
    LostClicks(Window);
    ReleasedElsewhere(Window);
    DestroyWindow(Window);
}
