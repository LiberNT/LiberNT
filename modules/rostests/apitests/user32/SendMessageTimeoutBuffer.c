/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a timed-out cross-thread send does not let the receiver write into the sender's buffer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define SEND_SLOW 1
#define SEND_FAST 2
#define SEND_HELD 3
#define HELD_SENDS 16
#define WATCHDOG 60000

typedef struct _HELD_SEND
{
    HANDLE Receiver;
    HANDLE Sender;
    HANDLE Ready;
    HANDLE Queued;
    HWND Window;
    MINMAXINFO Seen;
    MINMAXINFO Sent;
    LRESULT Returned;
    DWORD_PTR Result;
} HELD_SEND;

static HANDLE g_Entered;
static HANDLE g_Release;
static HANDLE g_Idle;
static HANDLE g_StartSenders;
static HANDLE g_StartReceivers;
static HELD_SEND g_Held[HELD_SENDS];

static
LRESULT
CALLBACK
ReceiverProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    MINMAXINFO *Info = (MINMAXINFO *)lParam;

    if (Message == WM_APP)
    {
        SetEvent(g_Idle);
        return 0;
    }
    if (Message != WM_GETMINMAXINFO)
        return DefWindowProcW(Window, Message, wParam, lParam);
    switch (wParam)
    {
        case SEND_SLOW:
            SetEvent(g_Entered);
            WaitForSingleObject(g_Release, INFINITE);
            memset(Info, 0x77, sizeof(*Info));
            return 42;
        case SEND_FAST:
            Info->ptMaxSize.x = Info->ptMinTrackSize.x + 1;
            Info->ptMaxSize.y = 99;
            return 7;
        case SEND_HELD:
            ((HELD_SEND *)GetWindowLongPtrW(Window, GWLP_USERDATA))->Seen = *Info;
            return 3;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static
HWND
CreateReceiver(VOID)
{
    return CreateWindowExW(0, L"SendMessageTimeoutBuffer", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static
VOID
DispatchUntilQuit(VOID)
{
    MSG Message;

    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
}

static
DWORD
WINAPI
SlowReceiverThread(
    _In_ PVOID Parameter)
{
    *(HWND *)Parameter = CreateReceiver();
    SetEvent(g_Idle);
    DispatchUntilQuit();
    return 0;
}

static
DWORD
WINAPI
HeldReceiverThread(
    _In_ PVOID Parameter)
{
    HELD_SEND *Held = Parameter;

    Held->Window = CreateReceiver();
    SetWindowLongPtrW(Held->Window, GWLP_USERDATA, (LONG_PTR)Held);
    SetEvent(Held->Ready);
    MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_SENDMESSAGE);
    SetEvent(Held->Queued);
    WaitForSingleObject(g_StartReceivers, INFINITE);
    DispatchUntilQuit();
    return 0;
}

static
DWORD
WINAPI
HeldSenderThread(
    _In_ PVOID Parameter)
{
    HELD_SEND *Held = Parameter;

    WaitForSingleObject(g_StartSenders, INFINITE);
    Held->Returned = SendMessageTimeoutW(Held->Window, WM_GETMINMAXINFO, SEND_HELD, (LPARAM)&Held->Sent, SMTO_NORMAL,
                                         WATCHDOG, &Held->Result);
    PostMessageW(Held->Window, WM_QUIT, 0, 0);
    return 0;
}

static
VOID
TestCompletedSend(
    _In_ HWND Window)
{
    MINMAXINFO Info = { { 0 } };
    DWORD_PTR Result = 0;
    LRESULT Returned;

    Info.ptMinTrackSize.x = 41;
    Returned = SendMessageTimeoutW(Window, WM_GETMINMAXINFO, SEND_FAST, (LPARAM)&Info, SMTO_NORMAL, WATCHDOG, &Result);
    ok(Returned != 0 && Result == 7, "A completed send returned %Id with result %Iu\n", (INT_PTR)Returned, (UINT_PTR)Result);
    ok(Info.ptMaxSize.x == 42 && Info.ptMaxSize.y == 99, "The receiver's answer came back as %ld, %ld\n",
       Info.ptMaxSize.x, Info.ptMaxSize.y);
    ok(Info.ptMinTrackSize.x == 41, "The receiver's input came back as %ld\n", Info.ptMinTrackSize.x);
}

/* The held sends take the memory that the timed-out send gave back, before its receiver answers */
static
VOID
TestLateAnswer(
    _In_ HWND Window)
{
    MINMAXINFO Info, Untouched, HeldInfo;
    HANDLE Events[HELD_SENDS];
    DWORD_PTR Result;
    LRESULT Returned;
    ULONG Index;

    memset(&Untouched, 0x11, sizeof(Untouched));
    memset(&HeldInfo, 0x22, sizeof(HeldInfo));
    for (Index = 0; Index < HELD_SENDS; Index++)
    {
        g_Held[Index].Sent = HeldInfo;
        g_Held[Index].Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        g_Held[Index].Queued = CreateEventW(NULL, TRUE, FALSE, NULL);
        g_Held[Index].Receiver = CreateThread(NULL, 0, HeldReceiverThread, &g_Held[Index], 0, NULL);
        WaitForSingleObject(g_Held[Index].Ready, INFINITE);
        ok(g_Held[Index].Window != NULL, "Creating held window %lu failed\n", Index);
        g_Held[Index].Sender = CreateThread(NULL, 0, HeldSenderThread, &g_Held[Index], 0, NULL);
        Events[Index] = g_Held[Index].Queued;
    }

    /* A send that times out before its receiver takes it is repeated */
    do
    {
        Info = Untouched;
        Result = 0x5555;
        SetLastError(0xdeadbeef);
        Returned = SendMessageTimeoutW(Window, WM_GETMINMAXINFO, SEND_SLOW, (LPARAM)&Info, SMTO_NORMAL, 100, &Result);
    }
    while (Returned == 0 && GetLastError() == ERROR_TIMEOUT && WaitForSingleObject(g_Entered, 0) != WAIT_OBJECT_0);
    ok(Returned == 0, "The send to a busy receiver returned %Id\n", (INT_PTR)Returned);
    ok(GetLastError() == ERROR_TIMEOUT, "The send to a busy receiver ended with error %lu\n", GetLastError());

    SetEvent(g_StartSenders);
    WaitForMultipleObjects(HELD_SENDS, Events, TRUE, INFINITE);
    ResetEvent(g_Idle);
    SetEvent(g_Release);
    PostMessageW(Window, WM_APP, 0, 0);
    WaitForSingleObject(g_Idle, INFINITE);
    ok(!memcmp(&Info, &Untouched, sizeof(Info)), "The late answer reached the sender's buffer\n");

    SetEvent(g_StartReceivers);
    for (Index = 0; Index < HELD_SENDS; Index++)
    {
        WaitForSingleObject(g_Held[Index].Sender, INFINITE);
        WaitForSingleObject(g_Held[Index].Receiver, INFINITE);
        ok(g_Held[Index].Returned != 0 && g_Held[Index].Result == 3, "Held send %lu returned %Id with result %Iu\n",
           Index, (INT_PTR)g_Held[Index].Returned, (UINT_PTR)g_Held[Index].Result);
        ok(!memcmp(&g_Held[Index].Seen, &HeldInfo, sizeof(HeldInfo)),
           "Held send %lu delivered %#lx, the late answer of another send\n", Index, g_Held[Index].Seen.ptReserved.x);
        CloseHandle(g_Held[Index].Sender);
        CloseHandle(g_Held[Index].Receiver);
        CloseHandle(g_Held[Index].Ready);
        CloseHandle(g_Held[Index].Queued);
    }
}

START_TEST(SendMessageTimeoutBuffer)
{
    WNDCLASSW Class = { 0 };
    DWORD_PTR ProcessMask, SystemMask;
    HWND Window = NULL;
    HANDLE Thread;

    /* One processor, so that all sends take their memory from the same place */
    if (GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask))
        SetProcessAffinityMask(GetCurrentProcess(), ProcessMask & (~ProcessMask + 1));
    Class.lpfnWndProc = ReceiverProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SendMessageTimeoutBuffer";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    g_Entered = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_Idle = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_StartSenders = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_StartReceivers = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, SlowReceiverThread, &Window, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(g_Idle, INFINITE);
    ok(Window != NULL, "Creating the receiver window failed\n");
    if (Window)
    {
        TestCompletedSend(Window);
        TestLateAnswer(Window);
        TestCompletedSend(Window);
    }
    PostMessageW(Window, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}
