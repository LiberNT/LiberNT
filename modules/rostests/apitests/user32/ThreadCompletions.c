/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the completion port of a message thread and the dispatch notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <stdio.h>
#include <stdarg.h>
#include <ndk/iofuncs.h>
#include <ndk/rtlfuncs.h>

#define WM_ASK                  (WM_APP + 3)
#define WM_ANSWER               (WM_APP + 4)

static HANDLE (WINAPI *pInitThreadCompletions)(HWND, DWORD *);
static ULONG_PTR (WINAPI *pDrainThreadCompletions)(HWND);
static ULONG_PTR (WINAPI *pScheduleDispatchNotification)(HWND);
static NTSTATUS (NTAPI *pNtSetIoCompletion)(HANDLE, PVOID, PVOID, NTSTATUS, ULONG_PTR);
static NTSTATUS (NTAPI *pNtRemoveIoCompletion)(HANDLE, PVOID *, PVOID *, PIO_STATUS_BLOCK, PLARGE_INTEGER);
static NTSTATUS (NTAPI *pNtCreateWaitCompletionPacket)(HANDLE *, ACCESS_MASK, PVOID);
static NTSTATUS (NTAPI *pNtAssociateWaitCompletionPacket)(HANDLE, HANDLE, HANDLE, PVOID, PVOID, NTSTATUS, ULONG_PTR, PBOOLEAN);

static HWND Window, Other, Foreign;
static HANDLE Port;
static char Events[4096];

/* A 32-bit thread of a 64-bit system keeps its record in its 64-bit TEB, with pointers of 64 bits */
static BOOL Wide;
static PVOID Slot;
static ULONG64 Record[16];
static ULONG64 Nodes[6][8];

static ULONG64 ReadPointer(const void *Address, UINT Index)
{
    return Wide ? ((const ULONG64 *)Address)[Index] : ((const ULONG *)Address)[Index];
}

static void WritePointer(void *Address, UINT Index, ULONG64 Value)
{
    if (Wide)
        ((ULONG64 *)Address)[Index] = Value;
    else
        ((ULONG *)Address)[Index] = (ULONG)Value;
}

static ULONG64 SetRecord(ULONG64 Value)
{
    ULONG64 Old = ReadPointer(Slot, 0);

    WritePointer(Slot, 0, Value);
    return Old;
}

static void FindSlot(void)
{
    PTEB Teb = NtCurrentTeb();
    BYTE *Base = (BYTE *)Teb;

    Wide = sizeof(PVOID) == sizeof(ULONG64) || Teb->WowTebOffset != 0;
    if (sizeof(PVOID) == sizeof(ULONG))
        Base += Teb->WowTebOffset;
    Slot = Base + (Wide ? 0x9E8 : 0x7C0);
}

static void Log(const char *Format, ...)
{
    size_t Length = strlen(Events);
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Events + Length, sizeof(Events) - Length - 1, Format, Args);
    va_end(Args);
}

static void CheckEvents_(int Line, const char *Expected)
{
    ok_(__FILE__, Line)(!strcmp(Events, Expected), "got      '%s'\n    expected '%s'\n", Events, Expected);
    Events[0] = 0;
}
#define CheckEvents(Expected) CheckEvents_(__LINE__, Expected)

static LRESULT CALLBACK Procedure(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (hWnd != Foreign && (Message == WM_DISPATCHNOTIFICATION || Message >= WM_APP))
    {
        Log("%s%x(%I64x,%I64x)", hWnd == Window ? "proc" : "other", Message, (ULONG64)wParam,
            (ULONG64)lParam);
        if (InSendMessageEx(NULL))
            Log("s%lx", InSendMessageEx(NULL));
        Log(" ");
    }
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static void Set(ULONG_PTR Key, ULONG_PTR Apc)
{
    NTSTATUS Status = pNtSetIoCompletion(Port, (PVOID)Key, (PVOID)Apc, 0, 0);

    ok(Status == STATUS_SUCCESS, "NtSetIoCompletion returned 0x%08lx\n", Status);
}

static void Drain(void)
{
    ULONG_PTR Result;

    SetLastError(0xbeef);
    Result = pDrainThreadCompletions(Window);
    ok(Result == 1, "the drain returned %Ix\n", (UINT_PTR)Result);
    ok(GetLastError() == 0xbeef, "error %lu\n", GetLastError());
}

/* What is still in the port */
static void Remove(void)
{
    IO_STATUS_BLOCK Block;
    LARGE_INTEGER Now = { { 0 } };
    PVOID Key, Apc;

    while (pNtRemoveIoCompletion(Port, &Key, &Apc, &Block, &Now) == STATUS_SUCCESS)
        Log("left(%I64x,%I64x) ", (ULONG64)(LONG_PTR)Key, (ULONG64)(LONG_PTR)Apc);
}

static void Peek(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        Log("got%x(%I64x) ", Msg.message, (ULONG64)Msg.wParam);
        DispatchMessageW(&Msg);
    }
}

static void Get(void)
{
    MSG Msg;
    BOOL Result = GetMessageW(&Msg, NULL, 0, 0);

    Log("got%x(%I64x) ", Msg.message, (ULONG64)Msg.wParam);
    ok(Result == TRUE, "GetMessage returned %d\n", Result);
    DispatchMessageW(&Msg);
}

static void List(void)
{
    ULONG64 Entry;
    UINT Count = 0;

    Log("list");
    for (Entry = ReadPointer(Record, 1); Entry && Count++ < 8; Entry = ReadPointer((PVOID)(ULONG_PTR)Entry, 0))
        Log(":%d", (int)((Entry - (ULONG_PTR)Nodes) / sizeof(Nodes[0])));
    Log(" ");
}

static void Clear(void)
{
    WritePointer(Record, 1, 0);
    memset(Nodes, 0, sizeof(Nodes));
}

static void SetNode(UINT Index)
{
    Set((ULONG_PTR)&Nodes[Index], 0);
}

static void WINAPI RecordCallback(ULONG_PTR a, ULONG_PTR b, PVOID c)
{
    Log("callback ");
}

static void Test_NoRecord(void)
{
    ULONG64 Old = SetRecord(0);

    Drain();
    Events[0] = 0;
    Set(0x111, 0);
    Peek();
    Remove();
    CheckEvents("left(111,0) ");
    Set(0x111, 0);
    GetQueueStatus(QS_ALLINPUT);
    Remove();
    CheckEvents("proc60(3,0) ");
    Set(0x111, 0x222);
    GetQueueStatus(QS_ALLINPUT);
    Remove();
    CheckEvents("proc60(8,222) left(0,ffffffff80000001) ");

    Set(0, 0);
    Drain();
    Remove();
    CheckEvents("proc60(3,0) ");

    Set(1, 0);
    Set(2, 0);
    Set(3, 0);
    Drain();
    Drain();
    Remove();
    CheckEvents("proc60(3,0) proc60(3,0) proc60(3,0) ");

    Set(1, 0x221);
    Set(2, 0);
    Set(3, 0x223);
    Drain();
    CheckEvents("proc60(8,221) ");
    Drain();
    CheckEvents("proc60(3,0) proc60(8,223) ");
    Drain();
    Remove();
    CheckEvents("");

    Set(1, 0x221);
    Set(2, 0x222);
    GetQueueStatus(QS_ALLINPUT);
    Remove();
    CheckEvents("proc60(8,221) left(2,222) left(0,ffffffff80000001) ");

    SetRecord(Old);
}

static void Test_WaitPackets(void)
{
    HANDLE Packets[4], Signals[4];
    NTSTATUS Status;
    UINT i;

    Drain();
    for (i = 0; i < 4; i++)
    {
        Status = pNtCreateWaitCompletionPacket(&Packets[i], 1, NULL);
        ok(Status == STATUS_SUCCESS, "NtCreateWaitCompletionPacket returned 0x%08lx\n", Status);
        Signals[i] = CreateEventW(NULL, FALSE, TRUE, NULL);
        Status = pNtAssociateWaitCompletionPacket(Packets[i], Port, Signals[i], &Nodes[i], NULL, STATUS_TIMEOUT, 0x77, NULL);
        ok(Status == STATUS_SUCCESS, "NtAssociateWaitCompletionPacket returned 0x%08lx\n", Status);
    }
    Drain();
    List();
    Peek();
    Remove();
    CheckEvents("list:3:2:1:0 ");
    Clear();
    for (i = 0; i < 4; i++)
    {
        CloseHandle(Packets[i]);
        CloseHandle(Signals[i]);
    }
}

static void Test_Record(void)
{
    ULONG64 Old;

    WritePointer(Record, 0, (ULONG_PTR)RecordCallback);
    WritePointer(Record, 1, 0);
    Old = SetRecord((ULONG_PTR)Record);
    Clear();
    Drain();
    Events[0] = 0;

    SetNode(0);
    Drain();
    List();
    Peek();
    List();
    CheckEvents("list:0 list:0 ");

    SetNode(1);
    SetNode(2);
    Drain();
    List();
    Peek();
    CheckEvents("list:2:1:0 ");
    Clear();

    SetNode(0);
    GetQueueStatus(QS_ALLINPUT);
    List();
    Peek();
    CheckEvents("list:0 proc60(1,0) got60(80000001) proc60(80000001,0) ");
    Clear();

    SetNode(0);
    PostMessageW(Window, WM_APP, 0, 0);
    Get();
    List();
    Peek();
    CheckEvents("got8000(0) proc8000(0,0) list:0 proc60(1,0) got60(80000001) proc60(80000001,0) ");
    Clear();

    SetNode(0);
    Peek();
    List();
    PostMessageW(Window, WM_APP, 0, 0);
    Peek();
    CheckEvents("proc60(1,0) got60(80000001) proc60(80000001,0) list:0 got8000(0) proc8000(0,0) ");
    Clear();

    Set(0, 0);
    Drain();
    List();
    Peek();
    CheckEvents("proc60(4,0) list ");
    Set(0x10, 0);
    Drain();
    List();
    Peek();
    CheckEvents("proc60(4,0) list ");

    SetNode(0);
    Set(0x10, 0);
    SetNode(1);
    Drain();
    List();
    Peek();
    CheckEvents("proc60(4,0) list:1:0 ");
    Clear();

    SetNode(0);
    Set((ULONG_PTR)&Nodes[1], 0x222);
    SetNode(2);
    Drain();
    List();
    Peek();
    CheckEvents("proc60(8,222) list:0 ");
    Drain();
    List();
    Peek();
    Remove();
    CheckEvents("list:2:0 ");
    Clear();

    SetRecord(0x10);
    SetNode(0);
    Drain();
    Peek();
    CheckEvents("proc60(3,0) ");
    SetRecord((ULONG_PTR)Record);
    List();
    CheckEvents("list ");

    WritePointer(Record, 0, 0);
    SetNode(0);
    Drain();
    List();
    Peek();
    CheckEvents("list:0 ");
    WritePointer(Record, 0, (ULONG_PTR)RecordCallback);
    Clear();

    Test_WaitPackets();
    SetRecord(Old);
    Drain();
    Events[0] = 0;
}

static void Test_PostedNotification(void)
{
    static const struct { WPARAM wParam, Retrieved; } Tests[] =
    {
        { 5, 0x80000005 }, { 0, 0x80000000 }, { 1, 0x80000001 }, { 3, 0x80000003 }, { 0x80000005, 0x80000005 }, { 0x105, 0x80000105 },
    };
    char Expected[256];
    MSG Msg;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        PostMessageW(Window, WM_DISPATCHNOTIFICATION, Tests[i].wParam, 4);
        Peek();
        sprintf(Expected, "proc60(%Ix,4) got60(%Ix) proc60(%Ix,4) ", (UINT_PTR)Tests[i].wParam, (UINT_PTR)Tests[i].Retrieved,
                (UINT_PTR)Tests[i].Retrieved);
        CheckEvents(Expected);
    }
    PostMessageW(Other, WM_DISPATCHNOTIFICATION, 5, 4);
    Peek();
    CheckEvents("other60(5,4) got60(80000005) other60(80000005,4) ");

    PostMessageW(Window, WM_DISPATCHNOTIFICATION, 5, 4);
    ok(PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE) && Msg.wParam == 5, "wParam is %Ix\n", (UINT_PTR)Msg.wParam);
    CheckEvents("");
    ok(PeekMessageW(&Msg, Window, WM_DISPATCHNOTIFICATION, WM_DISPATCHNOTIFICATION, PM_REMOVE) && Msg.wParam == 0x80000005,
       "wParam is %Ix\n", (UINT_PTR)Msg.wParam);
    CheckEvents("proc60(5,4) ");
    PostThreadMessageW(GetCurrentThreadId(), WM_DISPATCHNOTIFICATION, 5, 4);
    ok(PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE) && Msg.wParam == 5, "wParam is %Ix\n", (UINT_PTR)Msg.wParam);
    CheckEvents("");

    SendMessageW(Window, WM_DISPATCHNOTIFICATION, 5, 5);
    CheckEvents("proc60(5,5) ");
    SendMessageCallbackW(Window, WM_DISPATCHNOTIFICATION, 5, 5, NULL, 1);
    CheckEvents("");
    Peek();
    CheckEvents("proc60(5,5)s2 ");
}

static void Test_ScheduledNotification(void)
{
    static const UINT Masks[] = { QS_KEY, QS_MOUSEMOVE, QS_POSTMESSAGE, QS_TIMER, QS_PAINT, QS_SENDMESSAGE, QS_HOTKEY,
                                  QS_ALLPOSTMESSAGE, QS_RAWINPUT, QS_INPUT };
    ULONG_PTR Result;
    MSG Msg;
    UINT i;

    Result = pScheduleDispatchNotification(Window);
    ok(Result != 0, "got %Ix\n", (UINT_PTR)Result);
    Peek();
    CheckEvents("proc60(0,0) ");

    for (i = 0; i < 2; i++)
    {
        if (i)
            pScheduleDispatchNotification(Window);
        PostMessageW(Window, WM_DISPATCHNOTIFICATION, 5, 4);
        if (!i)
            pScheduleDispatchNotification(Window);
        Peek();
        CheckEvents("proc60(5,4) got60(80000005) proc60(80000005,4) proc60(0,0) ");
    }

    for (i = 0; i < ARRAYSIZE(Masks); i++)
    {
        pScheduleDispatchNotification(Window);
        ok(!PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE | (Masks[i] << 16)), "%u: got %x\n", i, Msg.message);
        CheckEvents("");
        Peek();
        CheckEvents("proc60(0,0) ");
    }

    pScheduleDispatchNotification(Window);
    ok(!PeekMessageW(&Msg, Other, 0, 0, PM_REMOVE), "got %x\n", Msg.message);
    CheckEvents("proc60(0,0) ");
    pScheduleDispatchNotification(Window);
    ok(!PeekMessageW(&Msg, (HWND)-1, 0, 0, PM_REMOVE), "got %x\n", Msg.message);
    CheckEvents("");
    ok(!PeekMessageW(&Msg, NULL, WM_DISPATCHNOTIFICATION, WM_DISPATCHNOTIFICATION, PM_REMOVE), "got %x\n", Msg.message);
    Peek();

    Events[0] = 0;
    pScheduleDispatchNotification(Other);
    pScheduleDispatchNotification(Window);
    pScheduleDispatchNotification(Other);
    Peek();
    CheckEvents("other60(0,0) proc60(0,0) other60(0,0) ");
}

/* Which calls empty the port while no message is there */
static void Test_DrainingCalls(void)
{
    enum { STATUS, PEEK, PEEK_WINDOW, WAIT };
    static const struct { UINT Call, First, Second; BOOL Drains; } Tests[] =
    {
        { STATUS, QS_ALLINPUT, 0, TRUE },
        { STATUS, QS_POSTMESSAGE, 0, TRUE },
        { STATUS, QS_POSTMESSAGE | QS_ALLPOSTMESSAGE, 0, TRUE },
        { STATUS, 0, 0, FALSE },
        { STATUS, QS_KEY, 0, FALSE },
        { STATUS, QS_MOUSE, 0, FALSE },
        { STATUS, QS_TIMER, 0, FALSE },
        { STATUS, QS_PAINT, 0, FALSE },
        { STATUS, QS_SENDMESSAGE, 0, FALSE },
        { STATUS, QS_HOTKEY, 0, FALSE },
        { STATUS, QS_ALLPOSTMESSAGE, 0, FALSE },
        { STATUS, QS_RAWINPUT, 0, FALSE },
        { PEEK, 0, 0, FALSE },
        { PEEK, WM_DISPATCHNOTIFICATION, WM_DISPATCHNOTIFICATION, FALSE },
        { PEEK, WM_APP, WM_APP + 1, FALSE },
        { PEEK, 1, ~0u, FALSE },
        { PEEK_WINDOW, 0, 0, TRUE },
        { WAIT, QS_ALLINPUT, 0, TRUE },
        { WAIT, QS_KEY, 0, TRUE },
        { WAIT, QS_SENDMESSAGE, 0, TRUE },
        { WAIT, QS_ALLINPUT, MWMO_INPUTAVAILABLE, TRUE },
    };
    ULONG64 Old = SetRecord(0);
    UINT i, j;
    MSG Msg;

    Drain();
    Peek();
    Events[0] = 0;
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        for (j = 0; j < 2; j++)
        {
            winetest_push_context("%u.%u", i, j);
            Set(7, 0);
            switch (Tests[i].Call)
            {
                case STATUS:
                    GetQueueStatus(Tests[i].First);
                    break;
                case PEEK:
                    PeekMessageW(&Msg, NULL, Tests[i].First, Tests[i].Second, PM_REMOVE);
                    break;
                case PEEK_WINDOW:
                    PeekMessageW(&Msg, j ? (HWND)-1 : Window, 0, 0, PM_REMOVE);
                    break;
                case WAIT:
                    MsgWaitForMultipleObjectsEx(0, NULL, 0, Tests[i].First, Tests[i].Second);
                    break;
            }
            Remove();
            CheckEvents(Tests[i].Drains ? "proc60(3,0) " : "left(7,0) ");
            winetest_pop_context();
        }
    }
    SetRecord(Old);
}

static DWORD WINAPI ForeignThread(PVOID Ready)
{
    MSG Msg;

    Foreign = CreateWindowExW(0, L"ThreadCompletions", NULL, 0, 0, 0, 9, 9, HWND_MESSAGE, NULL, NULL, NULL);
    SetEvent(Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return 0;
}

static DWORD WINAPI CompletingThread(PVOID Parameter)
{
    pNtSetIoCompletion(Port, (PVOID)0x901, (PVOID)0x333, 0, 0);
    PostMessageW(Window, WM_APP + 9, 0, 0);
    return 0;
}

static void Test_Waits(void)
{
    ULONG64 Old = SetRecord(0);
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL), Thread;
    DWORD Result;

    Drain();
    Remove();
    Events[0] = 0;

    /* Both are there before the wait, whatever the order of the threads */
    Thread = CreateThread(NULL, 0, CompletingThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    Get();
    Remove();
    CheckEvents("proc60(8,333) got8009(0) proc8009(0,0) left(0,ffffffff80000001) ");

    Drain();
    Set(1, 0);
    Result = MsgWaitForMultipleObjectsEx(1, &Event, 0, QS_ALLINPUT, 0);
    ok(Result == WAIT_TIMEOUT, "got %lu\n", Result);
    Remove();
    CheckEvents("proc60(3,0) ");

    SetEvent(Event);
    Set(1, 0);
    Result = MsgWaitForMultipleObjectsEx(1, &Event, 0, QS_ALLINPUT, 0);
    ok(Result == WAIT_OBJECT_0, "got %lu\n", Result);
    Remove();
    CheckEvents("left(1,0) ");

    Set(1, 0);
    PostMessageW(Window, WM_APP, 0, 0);
    Result = MsgWaitForMultipleObjectsEx(0, NULL, 0, QS_ALLINPUT, 0);
    ok(Result == WAIT_OBJECT_0, "got %lu\n", Result);
    Remove();
    Peek();
    CheckEvents("left(1,0) got8000(0) proc8000(0,0) ");

    SetEvent(Event);
    Set(1, 0);
    Result = MsgWaitForMultipleObjectsEx(1, &Event, 0, QS_ALLINPUT, MWMO_WAITALL);
    ok(Result == WAIT_TIMEOUT, "got %lu\n", Result);
    Remove();
    CheckEvents("left(1,0) ");
    ResetEvent(Event);

    Thread = CreateThread(NULL, 0, ForeignThread, Event, 0, NULL);
    WaitForSingleObject(Event, INFINITE);
    Set(1, 0);
    pScheduleDispatchNotification(Window);
    SendMessageW(Foreign, WM_ANSWER, 0, 0);
    CheckEvents("proc60(3,0) ");
    Peek();
    Remove();
    CheckEvents("proc60(0,0) ");
    Set(1, 0);
    GetInputState();
    IsWindowVisible(Window);
    Remove();
    CheckEvents("left(1,0) ");
    PostMessageW(Foreign, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Event);
    SetRecord(Old);
}

static void Test_Arguments(void)
{
    HWND Second;
    HANDLE Handle;
    DWORD Flags;
    ULONG_PTR Result;

    SetLastError(0xbeef);
    Handle = pInitThreadCompletions(Window, &Flags);
    ok(Handle == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "got %p, error %lu\n", Handle, GetLastError());
    SetLastError(0xbeef);
    Handle = pInitThreadCompletions(GetDesktopWindow(), &Flags);
    ok(Handle == NULL && GetLastError() == ERROR_ACCESS_DENIED, "got %p, error %lu\n", Handle, GetLastError());
    SetLastError(0xbeef);
    Result = pDrainThreadCompletions(NULL);
    ok(Result == 0 && GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "got %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    SetLastError(0xbeef);
    Result = pDrainThreadCompletions(GetDesktopWindow());
    ok(Result == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "got %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());
    SetLastError(0xbeef);
    Result = pScheduleDispatchNotification(GetDesktopWindow());
    ok(Result == 0 && GetLastError() == ERROR_ACCESS_DENIED, "got %Ix, error %lu\n", (UINT_PTR)Result, GetLastError());

    ok(GetHandleInformation(Port, &Flags), "error %lu\n", GetLastError());
    ok(Flags == HANDLE_FLAG_PROTECT_FROM_CLOSE, "flags %lx\n", Flags);

    Second = CreateWindowExW(0, L"ThreadCompletions", NULL, 0, 0, 0, 9, 9, HWND_MESSAGE, NULL, NULL, NULL);
    Handle = pInitThreadCompletions(Second, &Flags);
    ok(Handle == Port, "got %p, expected %p\n", Handle, Port);
    DestroyWindow(Second);
    Events[0] = 0;
    Set(3, 0);
    GetQueueStatus(QS_ALLINPUT);
    Remove();
    CheckEvents("proc60(3,0) ");

    Second = CreateWindowExW(0, L"ThreadCompletions", NULL, 0, 0, 0, 9, 9, HWND_MESSAGE, NULL, NULL, NULL);
    Handle = pInitThreadCompletions(Second, &Flags);
    ok(Handle == Port, "got %p, expected %p\n", Handle, Port);
    Result = pDrainThreadCompletions(Second);
    ok(Result == 1, "got %Ix\n", (UINT_PTR)Result);
    DestroyWindow(Second);
    Events[0] = 0;
    Set(3, 0);
    GetQueueStatus(QS_ALLINPUT);
    Remove();
    CheckEvents("proc60(3,0) ");
}

static DWORD WINAPI ConvertedThread(PVOID Parameter)
{
    FindSlot();
    WritePointer(Record, 0, (ULONG_PTR)RecordCallback);
    WritePointer(Record, 1, 0);
    SetRecord((ULONG_PTR)Record);
    ok(IsGUIThread(TRUE) == TRUE, "error %lu\n", GetLastError());
    ok(ReadPointer(Slot, 0) == (ULONG_PTR)Record, "the slot holds %I64x\n", ReadPointer(Slot, 0));
    SetRecord(0);
    CheckEvents("callback ");
    return 0;
}

static DWORD WINAPI TestThread(PVOID Parameter)
{
    DWORD Flags = 0xbeef;

    FindSlot();
    ok(ReadPointer(Slot, 0) == 0, "the slot holds %I64x\n", ReadPointer(Slot, 0));
    Window = CreateWindowExW(0, L"ThreadCompletions", NULL, 0, 0, 0, 9, 9, HWND_MESSAGE, NULL, NULL, NULL);
    ok(ReadPointer(Slot, 0) == 0, "the slot holds %I64x\n", ReadPointer(Slot, 0));
    Other = CreateWindowExW(0, L"ThreadCompletions", NULL, 0, 0, 0, 9, 9, HWND_MESSAGE, NULL, NULL, NULL);
    ok(Window && Other, "CreateWindowEx failed, error %lu\n", GetLastError());
    Port = pInitThreadCompletions(Window, &Flags);
    ok(Port != NULL, "got no port, error %lu\n", GetLastError());
    ok(Flags == 0, "flags %lx\n", Flags);
    if (!Port)
        return 0;
    Test_NoRecord();
    Test_Record();
    Test_PostedNotification();
    Test_ScheduledNotification();
    Test_DrainingCalls();
    Test_Waits();
    Test_Arguments();
    return 0;
}

START_TEST(ThreadCompletions)
{
    WNDCLASSW Class = { 0 };
    HMODULE User = GetModuleHandleW(L"user32.dll"), Nt = GetModuleHandleW(L"ntdll.dll");
    HANDLE Thread;

    pInitThreadCompletions = (void *)GetProcAddress(User, MAKEINTRESOURCEA(2669));
    pDrainThreadCompletions = (void *)GetProcAddress(User, MAKEINTRESOURCEA(2670));
    pScheduleDispatchNotification = (void *)GetProcAddress(User, MAKEINTRESOURCEA(2582));
    pNtSetIoCompletion = (void *)GetProcAddress(Nt, "NtSetIoCompletion");
    pNtRemoveIoCompletion = (void *)GetProcAddress(Nt, "NtRemoveIoCompletion");
    pNtCreateWaitCompletionPacket = (void *)GetProcAddress(Nt, "NtCreateWaitCompletionPacket");
    pNtAssociateWaitCompletionPacket = (void *)GetProcAddress(Nt, "NtAssociateWaitCompletionPacket");
    ok(pInitThreadCompletions && pDrainThreadCompletions && pScheduleDispatchNotification, "the functions are missing\n");
    if (!pInitThreadCompletions || !pDrainThreadCompletions || !pScheduleDispatchNotification)
        return;

    Class.lpfnWndProc = Procedure;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ThreadCompletions";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed, error %lu\n", GetLastError());
    Thread = CreateThread(NULL, 0, ConvertedThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    Thread = CreateThread(NULL, 0, TestThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}
