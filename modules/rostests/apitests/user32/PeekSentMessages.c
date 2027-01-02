/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when a filtered peek delivers sent messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <imm.h>

#define WATCHED (QS_KEY | QS_POSTMESSAGE | QS_ALLPOSTMESSAGE | QS_PAINT | QS_SENDMESSAGE)
#define PENDING_POSTED 1
#define PENDING_PAINT 2
#define PENDING_KEY 4

typedef enum
{
    AnyWindow,
    OwnWindow,
    OtherWindow,
    ThreadMessages
} WINDOW_FILTER;

typedef struct
{
    UINT Found;
    UINT Delivered;
    UINT Left;
} PEEK_RESULT;

typedef struct
{
    const char *Name;
    WINDOW_FILTER Window;
    UINT First;
    UINT Last;
    UINT Flags;
    PEEK_RESULT Results[8];
} PEEK_CASE;

static const PEEK_CASE Cases[] =
{
    {"sent", AnyWindow, 0, 0, PM_QS_SENDMESSAGE,
     {{0, 1, 0x0}, {0, 1, 0x108}, {0, 1, 0x20}, {0, 1, 0x128},
      {0, 1, 0x1}, {0, 1, 0x109}, {0, 1, 0x21}, {0, 1, 0x129}}},
    {"sent and input", AnyWindow, 0, 0, PM_QS_SENDMESSAGE | PM_QS_INPUT,
     {{0, 1, 0x0}, {0, 1, 0x108}, {0, 1, 0x20}, {0, 1, 0x128},
      {WM_KEYDOWN, 1, 0x0}, {WM_KEYDOWN, 1, 0x108}, {WM_KEYDOWN, 1, 0x20}, {WM_KEYDOWN, 1, 0x128}}},
    {"sent and paint", AnyWindow, 0, 0, PM_QS_SENDMESSAGE | PM_QS_PAINT,
     {{0, 1, 0x0}, {0, 1, 0x108}, {WM_PAINT, 1, 0x0}, {WM_PAINT, 1, 0x108},
      {0, 1, 0x1}, {0, 1, 0x109}, {WM_PAINT, 1, 0x1}, {WM_PAINT, 1, 0x109}}},
    {"sent and posted", AnyWindow, 0, 0, PM_QS_SENDMESSAGE | PM_QS_POSTMESSAGE,
     {{0, 1, 0x0}, {WM_CHAR, 1, 0x0}, {0, 1, 0x20}, {WM_CHAR, 1, 0x20},
      {0, 1, 0x1}, {WM_CHAR, 1, 0x1}, {0, 1, 0x21}, {WM_CHAR, 1, 0x21}}},
    {"input", AnyWindow, 0, 0, PM_QS_INPUT,
     {{0, 0, 0x40}, {0, 0, 0x148}, {0, 0, 0x60}, {0, 0, 0x168},
      {0, 1, 0x0}, {0, 1, 0x108}, {0, 1, 0x20}, {0, 1, 0x128}}},
    {"mouse", AnyWindow, 0, 0, QS_MOUSE << 16,
     {{0, 0, 0x40}, {0, 0, 0x148}, {0, 0, 0x60}, {0, 0, 0x168},
      {0, 1, 0x0}, {0, 1, 0x108}, {0, 1, 0x20}, {0, 1, 0x128}}},
    {"posted", AnyWindow, 0, 0, PM_QS_POSTMESSAGE,
     {{0, 0, 0x40}, {0, 1, 0x100}, {0, 0, 0x60}, {0, 1, 0x120},
      {0, 0, 0x41}, {0, 1, 0x101}, {0, 0, 0x61}, {0, 1, 0x121}}},
    {"hotkey", AnyWindow, 0, 0, QS_HOTKEY << 16,
     {{0, 0, 0x40}, {0, 1, 0x100}, {0, 0, 0x60}, {0, 1, 0x120},
      {0, 0, 0x41}, {0, 1, 0x101}, {0, 0, 0x61}, {0, 1, 0x121}}},
    {"timer", AnyWindow, 0, 0, QS_TIMER << 16,
     {{0, 0, 0x40}, {0, 1, 0x100}, {0, 0, 0x60}, {0, 1, 0x120},
      {0, 0, 0x41}, {0, 1, 0x101}, {0, 0, 0x61}, {0, 1, 0x121}}},
    {"paint", AnyWindow, 0, 0, PM_QS_PAINT,
     {{0, 0, 0x40}, {0, 0, 0x148}, {0, 1, 0x0}, {0, 1, 0x108},
      {0, 0, 0x41}, {0, 0, 0x149}, {0, 1, 0x1}, {0, 1, 0x109}}},
    {"own window, input", OwnWindow, 0, 0, PM_QS_INPUT,
     {{0, 1, 0x0}, {0, 1, 0x108}, {0, 1, 0x20}, {0, 1, 0x128},
      {0, 1, 0x0}, {0, 1, 0x108}, {0, 1, 0x20}, {0, 1, 0x128}}},
    {"own window, posted", OwnWindow, 0, 0, PM_QS_POSTMESSAGE,
     {{0, 1, 0x0}, {0, 1, 0x100}, {0, 1, 0x20}, {0, 1, 0x120},
      {0, 1, 0x1}, {0, 1, 0x101}, {0, 1, 0x21}, {0, 1, 0x121}}},
    {"own window, all", OwnWindow, 0, 0, 0,
     {{0, 1, 0x0}, {WM_CHAR, 1, 0x0}, {WM_PAINT, 1, 0x0}, {WM_CHAR, 1, 0x0},
      {WM_KEYDOWN, 1, 0x0}, {WM_CHAR, 1, 0x0}, {WM_KEYDOWN, 1, 0x0}, {WM_CHAR, 1, 0x0}}},
    {"other window, posted", OtherWindow, 0, 0, PM_QS_POSTMESSAGE,
     {{0, 1, 0x0}, {0, 1, 0x100}, {0, 1, 0x20}, {0, 1, 0x120},
      {0, 1, 0x1}, {0, 1, 0x101}, {0, 1, 0x21}, {0, 1, 0x121}}},
    {"thread, posted", ThreadMessages, 0, 0, PM_QS_POSTMESSAGE,
     {{0, 1, 0x0}, {0, 1, 0x100}, {0, 1, 0x20}, {0, 1, 0x120},
      {0, 1, 0x1}, {0, 1, 0x101}, {0, 1, 0x21}, {0, 1, 0x121}}},
    {"range, input", AnyWindow, WM_APP, WM_APP, PM_QS_INPUT,
     {{0, 0, 0x40}, {0, 0, 0x148}, {0, 0, 0x60}, {0, 0, 0x168},
      {0, 0, 0x41}, {0, 0, 0x149}, {0, 0, 0x61}, {0, 0, 0x169}}},
    {"range, posted", AnyWindow, WM_APP, WM_APP, PM_QS_POSTMESSAGE,
     {{0, 0, 0x40}, {0, 1, 0x100}, {0, 0, 0x60}, {0, 1, 0x120},
      {0, 0, 0x41}, {0, 1, 0x101}, {0, 0, 0x61}, {0, 1, 0x121}}},
};

static HWND Window;
static HANDLE SendNow;
static HANDLE SendDone;
static UINT Delivered;

static LRESULT CALLBACK
SentProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP + 1)
        Delivered++;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static DWORD WINAPI
SenderThread(PVOID Parameter)
{
    while (WaitForSingleObject(SendNow, INFINITE) == WAIT_OBJECT_0 && Window != NULL)
    {
        SendNotifyMessageW(Window, WM_APP + 1, 0, 0);
        SetEvent(SendDone);
    }
    return 0;
}

static void
Drain(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        if (Msg.message == WM_PAINT)
            ValidateRect(Msg.hwnd, NULL);
    }
    GetQueueStatus(QS_ALLINPUT | QS_ALLPOSTMESSAGE);
}

START_TEST(PeekSentMessages)
{
    const PEEK_RESULT *Result;
    WNDCLASSW Class = {0};
    HWND Other, Filter;
    HANDLE Thread;
    UINT Pending, Attempt, i;
    DWORD Status;
    BOOL Found;
    MSG Msg;

    /* An input method answers a key with a posted message of its own */
    ImmDisableIME(0);
    Class.lpfnWndProc = SentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PeekSentMessages";
    RegisterClassW(&Class);
    Other = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 5, 5, NULL, NULL, Class.hInstance, NULL);
    /* The shell sends messages to a window with a taskbar button */
    Window = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 200, 200,
                             NULL, NULL, Class.hInstance, NULL);
    SendNow = CreateEventW(NULL, FALSE, FALSE, NULL);
    SendDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, SenderThread, NULL, 0, NULL);
    ok(Window && Other && SendNow && SendDone && Thread, "Setting up failed: %lu\n", GetLastError());
    if (!Window || !Other || !SendNow || !SendDone || !Thread)
        return;
    SetForegroundWindow(Window);
    SetFocus(Window);

    for (Pending = 0; Pending < ARRAYSIZE(Cases[0].Results); Pending++)
    {
        if ((Pending & PENDING_KEY) && GetForegroundWindow() != Window)
        {
            skip("The window is not in the foreground\n");
            break;
        }
        for (i = 0; i < ARRAYSIZE(Cases); i++)
        {
            Result = &Cases[i].Results[Pending];
            Filter = Cases[i].Window == OwnWindow ? Window : Cases[i].Window == OtherWindow ? Other :
                     Cases[i].Window == ThreadMessages ? (HWND)(LONG_PTR)-1 : NULL;
            /* A message or an update from outside can fall into a look: only a repeated difference counts */
            for (Attempt = 0; Attempt < 3; Attempt++)
            {
                Drain();
                Delivered = 0;
                if (Pending & PENDING_KEY)
                {
                    keybd_event('N', 0, 0, 0);
                    keybd_event('N', 0, KEYEVENTF_KEYUP, 0);
                }
                if (Pending & PENDING_POSTED)
                    PostMessageW(Window, WM_CHAR, L'z', 0);
                if (Pending & PENDING_PAINT)
                    InvalidateRect(Window, NULL, FALSE);
                SetEvent(SendNow);
                WaitForSingleObject(SendDone, INFINITE);

                Msg.message = 0;
                Found = PeekMessageW(&Msg, Filter, Cases[i].First, Cases[i].Last, PM_REMOVE | Cases[i].Flags);
                Status = LOWORD(GetQueueStatus(QS_ALLINPUT | QS_ALLPOSTMESSAGE)) & WATCHED;
                if ((Found ? Msg.message : 0) == Result->Found && Delivered == Result->Delivered && Status == Result->Left)
                    break;
            }
            ok((Found ? Msg.message : 0) == Result->Found, "%s, pending %u: message %#x, expected %#x\n",
               Cases[i].Name, Pending, Found ? Msg.message : 0, Result->Found);
            ok(Delivered == Result->Delivered, "%s, pending %u: %u sent messages delivered, expected %u\n",
               Cases[i].Name, Pending, Delivered, Result->Delivered);
            ok(Status == Result->Left, "%s, pending %u: new bits %#lx, expected %#x\n",
               Cases[i].Name, Pending, Status, Result->Left);
        }
    }

    Drain();
    DestroyWindow(Other);
    DestroyWindow(Window);
    Window = NULL;
    SetEvent(SendNow);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(SendNow);
    CloseHandle(SendDone);
}
