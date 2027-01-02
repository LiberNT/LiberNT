/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which new-input bits a filtered peek takes back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dde.h>

#define ALL_BITS (QS_ALLINPUT | QS_ALLPOSTMESSAGE)
#define ANY_THREAD_MESSAGE ((HWND)(LONG_PTR)-1)

typedef enum
{
    SourcePost,
    SourceThread,
    SourcePaint,
    SourceSent,
    SourceQuit,
    SourceCount
} SOURCE;

typedef enum
{
    AnyWindow,
    OwnWindow,
    OtherWindow,
    ThreadMessages
} WINDOW_FILTER;

typedef struct
{
    const char *Name;
    WINDOW_FILTER Window;
    UINT First;
    UINT Last;
    UINT Flags;
    UINT Found[SourceCount];
    UINT Left[SourceCount];
} PEEK_CASE;

#define POSTED (QS_POSTMESSAGE | QS_ALLPOSTMESSAGE)

static const PEEK_CASE Cases[] =
{
    {"everything", AnyWindow, 0, 0, 0,
     {WM_APP, WM_APP, WM_PAINT, 0, WM_QUIT}, {0, 0, 0, 0, 0}},
    {"0 to the last", AnyWindow, 0, 0xffffffff, 0,
     {WM_APP, WM_APP, WM_PAINT, 0, WM_QUIT}, {0, 0, 0, 0, 0}},
    {"own window", OwnWindow, 0, 0, 0,
     {WM_APP, 0, WM_PAINT, 0, WM_QUIT}, {0, 0, 0, 0, 0}},
    {"other window", OtherWindow, 0, 0, 0,
     {0, 0, 0, 0, WM_QUIT}, {0, 0, 0, 0, 0}},
    {"thread messages", ThreadMessages, 0, 0, 0,
     {0, WM_APP, 0, 0, WM_QUIT}, {0, 0, 0, 0, 0}},
    {"DDE range", AnyWindow, WM_DDE_FIRST, WM_DDE_LAST, 0,
     {0, 0, 0, 0, WM_QUIT}, {QS_ALLPOSTMESSAGE, QS_ALLPOSTMESSAGE, QS_PAINT, 0, QS_ALLPOSTMESSAGE}},
    {"range of the message", AnyWindow, WM_APP, WM_APP, 0,
     {WM_APP, WM_APP, 0, 0, WM_QUIT}, {QS_ALLPOSTMESSAGE, QS_ALLPOSTMESSAGE, QS_PAINT, 0, QS_ALLPOSTMESSAGE}},
    {"paint range", AnyWindow, WM_PAINT, WM_PAINT, 0,
     {0, 0, WM_PAINT, 0, WM_QUIT}, {QS_ALLPOSTMESSAGE, QS_ALLPOSTMESSAGE, 0, 0, QS_ALLPOSTMESSAGE}},
    {"1 to the last", AnyWindow, 1, 0xffffffff, 0,
     {WM_APP, WM_APP, WM_PAINT, 0, WM_QUIT}, {QS_ALLPOSTMESSAGE, QS_ALLPOSTMESSAGE, 0, 0, QS_ALLPOSTMESSAGE}},
    {"paint and sent", AnyWindow, 0, 0, PM_QS_PAINT | PM_QS_SENDMESSAGE,
     {0, 0, WM_PAINT, 0, 0}, {POSTED, POSTED, 0, 0, POSTED}},
    {"posted", AnyWindow, 0, 0, PM_QS_POSTMESSAGE,
     {WM_APP, WM_APP, 0, 0, WM_QUIT}, {QS_ALLPOSTMESSAGE, QS_ALLPOSTMESSAGE, QS_PAINT, QS_SENDMESSAGE, QS_ALLPOSTMESSAGE}},
    {"input", AnyWindow, 0, 0, PM_QS_INPUT,
     {0, 0, 0, 0, 0}, {POSTED, POSTED, QS_PAINT, QS_SENDMESSAGE, POSTED}},
    {"sent", AnyWindow, 0, 0, PM_QS_SENDMESSAGE,
     {0, 0, 0, 0, 0}, {POSTED, POSTED, QS_PAINT, 0, POSTED}},
    {"paint", AnyWindow, 0, 0, PM_QS_PAINT,
     {0, 0, WM_PAINT, 0, 0}, {POSTED, POSTED, 0, QS_SENDMESSAGE, POSTED}},
    {"posted to the other window", OtherWindow, 0, 0, PM_QS_POSTMESSAGE,
     {0, 0, 0, 0, WM_QUIT}, {QS_ALLPOSTMESSAGE, QS_ALLPOSTMESSAGE, QS_PAINT, 0, QS_ALLPOSTMESSAGE}},
    {"posted in the DDE range", AnyWindow, WM_DDE_FIRST, WM_DDE_LAST, PM_QS_POSTMESSAGE,
     {0, 0, 0, 0, WM_QUIT}, {QS_ALLPOSTMESSAGE, QS_ALLPOSTMESSAGE, QS_PAINT, QS_SENDMESSAGE, QS_ALLPOSTMESSAGE}},
};

static const char * const SourceNames[SourceCount] = {"post", "thread post", "paint", "sent", "quit"};

static HWND Window;
static HANDLE SendNow;
static HANDLE SendDone;
static UINT SentCount;

static LRESULT CALLBACK
WakeProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP + 1)
        SentCount++;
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
    GetQueueStatus(ALL_BITS);
}

static void
Produce(SOURCE Source)
{
    switch (Source)
    {
        case SourcePost:
            PostMessageW(Window, WM_APP, 0, 0);
            break;
        case SourceThread:
            PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0);
            break;
        case SourcePaint:
            InvalidateRect(Window, NULL, FALSE);
            break;
        case SourceSent:
            SetEvent(SendNow);
            WaitForSingleObject(SendDone, INFINITE);
            break;
        default:
            PostQuitMessage(0);
            break;
    }
}

START_TEST(PeekWakeBits)
{
    const UINT Watched = QS_POSTMESSAGE | QS_ALLPOSTMESSAGE | QS_PAINT | QS_SENDMESSAGE;
    WNDCLASSW Class = {0};
    HWND Other, Filter;
    HANDLE Thread;
    UINT Source, i, Sent;
    DWORD Status, Wait;
    BOOL Found;
    MSG Msg;

    Class.lpfnWndProc = WakeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PeekWakeBits";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE,
                             50, 50, 100, 80, NULL, NULL, Class.hInstance, NULL);
    Other = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 5, 5, NULL, NULL, Class.hInstance, NULL);
    SendNow = CreateEventW(NULL, FALSE, FALSE, NULL);
    SendDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, SenderThread, NULL, 0, NULL);
    ok(Window && Other && SendNow && SendDone && Thread, "Setting up failed: %lu\n", GetLastError());
    if (!Window || !Other || !SendNow || !SendDone || !Thread)
        return;

    for (Source = 0; Source < SourceCount; Source++)
    {
        for (i = 0; i < ARRAYSIZE(Cases); i++)
        {
            Filter = Cases[i].Window == OwnWindow ? Window : Cases[i].Window == OtherWindow ? Other :
                     Cases[i].Window == ThreadMessages ? ANY_THREAD_MESSAGE : NULL;
            Drain();
            Sent = SentCount;
            Produce(Source);

            Msg.message = 0;
            Found = PeekMessageW(&Msg, Filter, Cases[i].First, Cases[i].Last, PM_NOREMOVE | Cases[i].Flags);
            ok((Found ? Msg.message : 0) == Cases[i].Found[Source], "%s, %s: message %#x, expected %#x\n",
               SourceNames[Source], Cases[i].Name, Found ? Msg.message : 0, Cases[i].Found[Source]);
            if (Source == SourceSent)
                ok(SentCount - Sent == (Cases[i].Left[Source] ? 0 : 1), "%s: %u sent messages delivered\n",
                   Cases[i].Name, SentCount - Sent);

            Status = LOWORD(GetQueueStatus(ALL_BITS)) & Watched;
            ok(Status == Cases[i].Left[Source], "%s, %s: new bits %#lx, expected %#x\n",
               SourceNames[Source], Cases[i].Name, Status, Cases[i].Left[Source]);
        }
    }

    Drain();
    PostMessageW(Window, WM_APP, 0, 0);
    ok(!PeekMessageW(&Msg, NULL, WM_DDE_FIRST, WM_DDE_LAST, PM_REMOVE | PM_NOYIELD), "Got a DDE message\n");
    ok(!PeekMessageW(&Msg, NULL, 0, 0, PM_QS_PAINT | PM_QS_SENDMESSAGE | PM_REMOVE | PM_NOYIELD), "Got message %#x\n",
       Msg.message);
    Wait = MsgWaitForMultipleObjectsEx(0, NULL, 0, QS_SENDMESSAGE | QS_ALLPOSTMESSAGE | QS_PAINT, 0);
    ok(Wait == WAIT_OBJECT_0, "A message posted before two filtered peeks does not end the wait: %#lx\n", Wait);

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
