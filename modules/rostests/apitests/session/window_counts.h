/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Count the thread infos, message queues and window lists in use, and follow the console display state
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

typedef struct _WM_COUNTS
{
    LONG Infos, Queues, Lists;
} WM_COUNTS;

static const GUID ConsoleDisplayState = { 0x6fe69556, 0x704a, 0x47a0, { 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47 } };
static LONG DisplayState = -1;
static ULONG DisplayDeliveries;

static BOOL CALLBACK
CountWindow(HWND Window, LPARAM Parameter)
{
    return TRUE;
}

static __inline BOOL
ReadCounts(WM_COUNTS *Counts)
{
    ULONG Size = 1 << 20, Length = 0, Index;
    PSYSTEM_POOLTAG_INFORMATION Info;
    NTSTATUS Status = STATUS_NO_MEMORY;
    LONG Live;

    Counts->Infos = Counts->Queues = Counts->Lists = 0;
    /* Building a window list leaves one in the window manager's cache, which every GUI process teardown empties */
    if (!EnumWindows(CountWindow, 0))
    {
        ok(0, "the window list could not be built: %lu\n", GetLastError());
        return FALSE;
    }
    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Info)
        Status = NtQuerySystemInformation(SystemPoolTagInformation, Info, Size, &Length);
    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index < Info->Count; Index++)
        {
            Live = (LONG)(Info->TagInfo[Index].PagedAllocs - Info->TagInfo[Index].PagedFrees) +
                   (LONG)(Info->TagInfo[Index].NonPagedAllocs - Info->TagInfo[Index].NonPagedFrees);
            if (!memcmp(Info->TagInfo[Index].Tag, "Usti", 4))
                Counts->Infos = Live;
            else if (!memcmp(Info->TagInfo[Index].Tag, "Usqu", 4))
                Counts->Queues = Live;
            else if (!memcmp(Info->TagInfo[Index].Tag, "Uswl", 4))
                Counts->Lists = Live;
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    ok(NT_SUCCESS(Status), "the pool tags could not be read: 0x%lx\n", Status);
    return NT_SUCCESS(Status);
}

static __inline BOOL
SameCounts(const WM_COUNTS *Left, const WM_COUNTS *Right)
{
    return Left->Infos == Right->Infos && Left->Queues == Right->Queues && Left->Lists == Right->Lists;
}

typedef enum _SETTLE_RESULT
{
    Settled,
    NotSettled,
    ReadFailed
} SETTLE_RESULT;

/* Waits until the counts are back to the expected ones, as other threads allocate them only during a call */
static __inline SETTLE_RESULT
SettledCounts(const WM_COUNTS *Expected, WM_COUNTS *Counts)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        if (!ReadCounts(Counts))
            return ReadFailed;
        if (SameCounts(Counts, Expected))
            return Settled;
        if (GetTickCount() - Start >= 10000)
            return NotSettled;
        Sleep(100);
    }
}

static __inline BOOL
StableCounts(WM_COUNTS *Counts)
{
    WM_COUNTS Next;
    ULONG Tries;

    if (!ReadCounts(Counts))
        return FALSE;
    for (Tries = 0; Tries < 100; Tries++)
    {
        Sleep(200);
        if (!ReadCounts(&Next))
            return FALSE;
        if (SameCounts(&Next, Counts))
            return TRUE;
        *Counts = Next;
    }
    ok(0, "the window manager counts did not settle\n");
    return FALSE;
}

static LRESULT CALLBACK
DisplayWindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    POWERBROADCAST_SETTING *Setting = (POWERBROADCAST_SETTING *)lParam;

    if (Message == WM_POWERBROADCAST && wParam == PBT_POWERSETTINGCHANGE &&
        IsEqualGUID(&Setting->PowerSetting, &ConsoleDisplayState) && Setting->DataLength == sizeof(DWORD))
    {
        DisplayState = *(DWORD *)Setting->Data;
        DisplayDeliveries++;
        return TRUE;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static __inline BOOL
WaitDisplayState(ULONG After, LONG State, DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Message;

    while (DisplayDeliveries <= After || (State != -1 && DisplayState != State))
    {
        if (GetTickCount() - Start >= Milliseconds)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return TRUE;
}

static __inline HWND
OpenDisplayWindow(HPOWERNOTIFY *Notify)
{
    WNDCLASSW Class = { 0 };
    HWND Window;

    *Notify = NULL;
    Class.lpfnWndProc = DisplayWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SessionDisplayState";
    if (!RegisterClassW(&Class))
    {
        ok(0, "the display window class could not be registered: %lu\n", GetLastError());
        return NULL;
    }
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "the display window could not be created: %lu\n", GetLastError());
    if (Window)
    {
        *Notify = RegisterPowerSettingNotification(Window, &ConsoleDisplayState, DEVICE_NOTIFY_WINDOW_HANDLE);
        ok(*Notify != NULL, "the console display state could not be registered: %lu\n", GetLastError());
        if (*Notify)
            return Window;
        DestroyWindow(Window);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    return NULL;
}

static __inline BOOL
CloseDisplayWindow(HWND Window, HPOWERNOTIFY Notify)
{
    BOOL Unregistered, Destroyed, Removed;

    Unregistered = UnregisterPowerSettingNotification(Notify);
    ok(Unregistered, "the console display state could not be unregistered: %lu\n", GetLastError());
    Destroyed = DestroyWindow(Window);
    ok(Destroyed, "the display window could not be destroyed: %lu\n", GetLastError());
    Removed = UnregisterClassW(L"SessionDisplayState", GetModuleHandleW(NULL));
    ok(Removed, "the display window class could not be unregistered: %lu\n", GetLastError());
    return Unregistered && Destroyed && Removed;
}

/* The first power notification of a boot turns a CSRSS thread into a GUI thread, so it is taken before counting */
static __inline BOOL
WarmPowerNotifications(VOID)
{
    HPOWERNOTIFY Notify;
    HWND Window = OpenDisplayWindow(&Notify);
    BOOL Seen;

    if (!Window)
        return FALSE;
    Seen = WaitDisplayState(0, -1, 10000);
    ok(Seen, "the console display state was not delivered\n");
    return CloseDisplayWindow(Window, Notify) && Seen;
}

/* Counting stops at the first mismatch, as every later count would carry its excess */
static __inline BOOL
CheckCounts(const WM_COUNTS *Expected, PCSTR What, PCWSTR Mode)
{
    SETTLE_RESULT Result;
    WM_COUNTS After;

    Result = SettledCounts(Expected, &After);
    if (Result == Settled)
        return TRUE;
    if (Result == ReadFailed)
    {
        ok(0, "the window manager counts could not be read after %s%ls\n", What, Mode);
        return FALSE;
    }
    ok(0, "thread infos, message queues and window lists in use were %ld/%ld/%ld before %s%ls, %ld/%ld/%ld after\n",
       Expected->Infos, Expected->Queues, Expected->Lists, What, Mode, After.Infos, After.Queues, After.Lists);
    if (StableCounts(&After))
        trace("the counts then held at %ld/%ld/%ld; no later case is counted\n", After.Infos, After.Queues, After.Lists);
    return FALSE;
}
