/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how long the light or dark mode broadcast waits, and for which windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>

/* The broadcast runs on a clock and on windows of the test, so other programs and the scheduler have no part in it */
#define OWN_THREAD 1
#define FIRST_WINDOW 0x100
#define MAX_WINDOWS 8
#define MAX_SENDS 32

typedef struct _FAKE_WINDOW
{
    DWORD Thread;
    /* What each of the two messages takes: a time in ms, or GONE for a send that fails at once */
    INT Cost[2];
} FAKE_WINDOW;

typedef struct _FAKE_SEND
{
    UINT Window, Message;
    /* The timeout, or 0 for a send without one */
    UINT Wait;
} FAKE_SEND;

#define GONE (-1)
/* Longer than any limit of the broadcast */
#define BUSY 60000

static const FAKE_WINDOW *Windows;
static UINT WindowCount, SendCount;
static FAKE_SEND Sends[MAX_SENDS];
static ULONGLONG Clock;

static ULONGLONG
FakeTickCount64(VOID)
{
    return Clock;
}

static DWORD
FakeCurrentThreadId(VOID)
{
    return OWN_THREAD;
}

static DWORD
FakeWindowThread(HWND Window, DWORD *Process)
{
    return Windows[(ULONG_PTR)Window - FIRST_WINDOW].Thread;
}

static BOOL
FakeEnumThreadWindows(DWORD Thread, WNDENUMPROC Proc, LPARAM Param)
{
    UINT i;

    for (i = 0; i < WindowCount; i++)
    {
        if ((!Thread || Windows[i].Thread == Thread) && !Proc((HWND)(ULONG_PTR)(FIRST_WINDOW + i), Param))
            return FALSE;
    }
    return TRUE;
}

static BOOL
FakeEnumWindows(WNDENUMPROC Proc, LPARAM Param)
{
    return FakeEnumThreadWindows(0, Proc, Param);
}

static INT
Record(HWND Window, LPARAM Area, UINT Wait)
{
    const UINT Index = (UINT)((ULONG_PTR)Window - FIRST_WINDOW);
    const UINT Message = lstrcmpW((PCWSTR)Area, L"ImmersiveColorSet") ? 1 : 0;

    if (SendCount < MAX_SENDS)
    {
        Sends[SendCount].Window = Index;
        Sends[SendCount].Message = Message;
        Sends[SendCount].Wait = Wait;
    }
    SendCount++;
    return Windows[Index].Cost[Message];
}

static LRESULT
FakeSendMessageTimeout(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, UINT Flags, UINT Timeout,
                       DWORD_PTR *Result)
{
    const INT Cost = Record(Window, lParam, Timeout);

    if (Cost == GONE)
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    /* As in the system, the timeout does not hold for a window of the calling thread */
    if (Windows[(ULONG_PTR)Window - FIRST_WINDOW].Thread != OWN_THREAD && Cost > (INT)Timeout)
    {
        Clock += Timeout;
        SetLastError(ERROR_TIMEOUT);
        return 0;
    }
    Clock += Cost;
    *Result = 0;
    return 1;
}

static LRESULT
FakeSendMessage(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const INT Cost = Record(Window, lParam, 0);

    if (Cost != GONE)
        Clock += Cost;
    return 0;
}

#define GetTickCount64 FakeTickCount64
#define GetCurrentThreadId FakeCurrentThreadId
#define GetWindowThreadProcessId FakeWindowThread
#define EnumWindows FakeEnumWindows
#define EnumThreadWindows FakeEnumThreadWindows
#undef SendMessageTimeoutW
#define SendMessageTimeoutW FakeSendMessageTimeout
#undef SendMessageW
#define SendMessageW FakeSendMessage
#include <libernt/colorscheme.h>

START_TEST(lntbroadcast)
{
    static const struct
    {
        const char *Name;
        UINT WindowCount;
        FAKE_WINDOW Windows[MAX_WINDOWS];
        ULONGLONG Elapsed;
        UINT SendCount;
        FAKE_SEND Sends[MAX_SENDS];
    } Cases[] =
    {
        { "windows that answer", 2, { { 2, { 0, 0 } }, { 3, { 10, 10 } } }, 20,
          4, { { 0, 0, 500 }, { 0, 1, 500 }, { 1, 0, 500 }, { 1, 1, 490 } } },
        { "the second message gets the time that is left", 2, { { 2, { 450, 450 } }, { 3, { 0, 0 } } }, 500,
          4, { { 0, 0, 500 }, { 0, 1, 50 }, { 1, 0, 500 }, { 1, 1, 500 } } },
        { "no time is left for the second message", 3, { { 2, { 500, 0 } }, { 2, { 0, 0 } }, { 3, { 0, 0 } } }, 500,
          3, { { 0, 0, 500 }, { 2, 0, 500 }, { 2, 1, 500 } } },
        { "the thread of a busy window is skipped", 3, { { 2, { BUSY, 0 } }, { 2, { 0, 0 } }, { 3, { 0, 0 } } }, 500,
          3, { { 0, 0, 500 }, { 2, 0, 500 }, { 2, 1, 500 } } },
        { "a window that is gone", 3, { { 2, { GONE, GONE } }, { 2, { 0, 0 } }, { 3, { 0, 0 } } }, 0,
          5, { { 0, 0, 500 }, { 1, 0, 500 }, { 1, 1, 500 }, { 2, 0, 500 }, { 2, 1, 500 } } },
        { "a window that goes after the first message", 2, { { 2, { 100, GONE } }, { 2, { 0, 0 } } }, 100,
          4, { { 0, 0, 500 }, { 0, 1, 400 }, { 1, 0, 500 }, { 1, 1, 500 } } },
        { "the limit of the whole broadcast", 6,
          { { 2, { BUSY, 0 } }, { 3, { BUSY, 0 } }, { 4, { BUSY, 0 } }, { 5, { 300, 0 } }, { 6, { 150, BUSY } },
            { 7, { 0, 0 } } }, 2000,
          7, { { 0, 0, 500 }, { 1, 0, 500 }, { 2, 0, 500 }, { 3, 0, 500 }, { 3, 1, 200 }, { 4, 0, 200 },
               { 4, 1, 50 } } },
        { "the caller's own window comes last", 2, { { OWN_THREAD, { 3000, 0 } }, { 2, { 0, 0 } } }, 3000,
          4, { { 1, 0, 500 }, { 1, 1, 500 }, { 0, 0, 0 }, { 0, 1, 0 } } },
        { "the caller's own window when no time is left", 5,
          { { 2, { BUSY, 0 } }, { 3, { BUSY, 0 } }, { 4, { BUSY, 0 } }, { 5, { BUSY, 0 } }, { OWN_THREAD, { 0, 0 } } },
          2000,
          6, { { 0, 0, 500 }, { 1, 0, 500 }, { 2, 0, 500 }, { 3, 0, 500 }, { 4, 0, 0 }, { 4, 1, 0 } } },
    };
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        const ULONGLONG Begin = Clock = 1000000;

        Windows = Cases[i].Windows;
        WindowCount = Cases[i].WindowCount;
        SendCount = 0;
        DwmSettingsBroadcastColorScheme();
        ok(Clock - Begin == Cases[i].Elapsed, "%s: took %I64u ms instead of %I64u\n", Cases[i].Name, Clock - Begin,
           Cases[i].Elapsed);
        ok(SendCount == Cases[i].SendCount, "%s: %u messages were sent instead of %u\n", Cases[i].Name, SendCount,
           Cases[i].SendCount);
        for (j = 0; j < min(SendCount, Cases[i].SendCount); j++)
        {
            const FAKE_SEND *Sent = &Sends[j], *Expected = &Cases[i].Sends[j];

            ok(Sent->Window == Expected->Window && Sent->Message == Expected->Message && Sent->Wait == Expected->Wait,
               "%s: send %u was message %u to window %u with %u ms instead of message %u to window %u with %u ms\n",
               Cases[i].Name, j, Sent->Message, Sent->Window, Sent->Wait, Expected->Message, Expected->Window,
               Expected->Wait);
        }
    }
}
