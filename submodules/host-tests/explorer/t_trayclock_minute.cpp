/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The taskbar clock shows the current minute while system time is slewed against timer time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "traywndhost.h"
#include "base/shell/explorer/trayclock.cpp"

#define FAKE_TIMERS 4
#define SLEW_PPM 192

struct FAKE_TIMER
{
    BOOL Armed;
    UINT_PTR Id;
    ULONGLONG Due;
    UINT Period;
};

static FAKE_TIMER Timers[FAKE_TIMERS];
static ULONGLONG InterruptMs;
static ULONGLONG WallStartMs;
static UINT_PTR FailTimerId = (UINT_PTR)-1;
static BOOL WindowVisible;

static ULONGLONG WallMs(void)
{
    return WallStartMs + InterruptMs - InterruptMs * SLEW_PPM / 1000000;
}

extern "C" VOID WINAPI GetLocalTime(LPSYSTEMTIME Time)
{
    ULONGLONG Ms = WallMs();

    ZeroMemory(Time, sizeof(*Time));
    Time->wYear = 2026;
    Time->wMonth = 12;
    Time->wDay = 19;
    Time->wHour = (WORD)(Ms / 3600000 % 24);
    Time->wMinute = (WORD)(Ms / 60000 % 60);
    Time->wSecond = (WORD)(Ms / 1000 % 60);
    Time->wMilliseconds = (WORD)(Ms % 1000);
}

extern "C" int WINAPI GetTimeFormatW(LCID Locale, DWORD Flags, const SYSTEMTIME *Time, LPCWSTR Format,
                                     LPWSTR Buffer, int Length)
{
    (void)Locale;
    (void)Flags;
    (void)Time;
    (void)Format;
    (void)Buffer;
    (void)Length;
    return 0;
}

extern "C" int WINAPI GetDateFormatW(LCID Locale, DWORD Flags, const SYSTEMTIME *Time, LPCWSTR Format,
                                     LPWSTR Buffer, int Length)
{
    (void)Locale;
    (void)Flags;
    (void)Time;
    (void)Format;
    (void)Buffer;
    (void)Length;
    return 0;
}

VOID PlasmaClock_UpdateDate(const SYSTEMTIME &)
{
}

UINT TrayNotifications_GetUnread(VOID)
{
    return 0;
}

extern "C" BOOL WINAPI IsThemeActive(void)
{
    return FALSE;
}

extern "C" HDC WINAPI GetDC(HWND Window)
{
    (void)Window;
    return NULL;
}

extern "C" BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect)
{
    (void)Window;
    (void)Rect;
    return FALSE;
}

extern "C" BOOL WINAPI IsWindowVisible(HWND Window)
{
    (void)Window;
    return WindowVisible;
}

extern "C" BOOL WINAPI ShowWindow(HWND Window, int Command)
{
    BOOL WasVisible = WindowVisible;

    (void)Window;
    WindowVisible = (Command != SW_HIDE);
    return WasVisible;
}

extern "C" HWND WINAPI GetParent(HWND Window)
{
    (void)Window;
    return NULL;
}

extern "C" LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    (void)Window;
    (void)Message;
    (void)wParam;
    (void)lParam;
    return 0;
}

extern "C" DWORD WINAPI SHRestricted(RESTRICTIONS Restriction)
{
    (void)Restriction;
    return 0;
}

extern "C" UINT_PTR WINAPI SetTimer(HWND Window, UINT_PTR Id, UINT Elapse, TIMERPROC Function)
{
    FAKE_TIMER *Free = NULL;
    UINT Index;

    (void)Window;
    (void)Function;
    if (Id == FailTimerId)
    {
        FailTimerId = (UINT_PTR)-1;
        return 0;
    }
    for (Index = 0; Index < FAKE_TIMERS; Index++)
    {
        if (Timers[Index].Armed && Timers[Index].Id == Id)
            Free = &Timers[Index];
        else if (!Timers[Index].Armed && Free == NULL)
            Free = &Timers[Index];
    }
    if (Free == NULL)
        return 0;
    if (Elapse < USER_TIMER_MINIMUM)
        Elapse = USER_TIMER_MINIMUM;
    Free->Armed = TRUE;
    Free->Id = Id;
    Free->Period = Elapse;
    Free->Due = InterruptMs + Elapse;
    return Id ? Id : 1;
}

extern "C" BOOL WINAPI KillTimer(HWND Window, UINT_PTR Id)
{
    UINT Index;

    (void)Window;
    for (Index = 0; Index < FAKE_TIMERS; Index++)
    {
        if (Timers[Index].Armed && Timers[Index].Id == Id)
        {
            Timers[Index].Armed = FALSE;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL FireNextTimerBefore(CTrayClockWnd *Clock, ULONGLONG LimitMs)
{
    FAKE_TIMER *Next = NULL;
    UINT_PTR Id;
    BOOL Handled = TRUE;
    UINT Index;

    for (Index = 0; Index < FAKE_TIMERS; Index++)
    {
        if (Timers[Index].Armed && (Next == NULL || Timers[Index].Due < Next->Due))
            Next = &Timers[Index];
    }
    if (Next == NULL || Next->Due > LimitMs)
        return FALSE;
    InterruptMs = Next->Due;
    Next->Due += Next->Period;
    Id = Next->Id;
    Clock->OnTimer(WM_TIMER, Id, 0, Handled);
    return TRUE;
}

static void CheckWindowTimer(void)
{
    HWND Window = (HWND)1;

    InterruptMs = 50;
    CHECK(SetTimer(Window, ID_TRAYCLOCK_TIMER, 1, NULL) != 0);
    CHECK(Timers[0].Period == USER_TIMER_MINIMUM);
    CHECK(Timers[0].Due == InterruptMs + USER_TIMER_MINIMUM);
    CHECK(KillTimer(Window, ID_TRAYCLOCK_TIMER));
}

static void CheckClockTimer(const CTrayClockWnd &Clock)
{
    UINT Armed = 0;
    BOOL Matches = FALSE;

    for (const FAKE_TIMER &Timer : Timers)
    {
        if (!Timer.Armed)
            continue;
        Armed++;
        Matches = (Timer.Id == ID_TRAYCLOCK_TIMER && Clock.IsTimerEnabled && !Clock.IsInitTimerEnabled) ||
                  (Timer.Id == ID_TRAYCLOCK_TIMER_INIT && Clock.IsInitTimerEnabled && !Clock.IsTimerEnabled);
    }
    CHECK(Armed == 1);
    CHECK(Matches);
}

static void CheckTimerFailure(void)
{
    CComObject<CTrayClockWnd> ClockObject;
    CTrayClockWnd &Clock = ClockObject;

    ZeroMemory(Timers, sizeof(Timers));
    InterruptMs = 0;
    WallStartMs = 12 * 3600000ULL;
    g_TaskbarSettings.ClockSeconds = FALSE;
    Clock.m_hWnd = (HWND)1;

    /* An early periodic tick must survive a failed switch to the minute boundary. */
    Clock.IsTimerEnabled = SetTimer(Clock.m_hWnd, ID_TRAYCLOCK_TIMER, 60000, NULL) != 0;
    CHECK(Clock.IsTimerEnabled);
    FailTimerId = ID_TRAYCLOCK_TIMER_INIT;
    CHECK(FireNextTimerBefore(&Clock, 60000));
    CHECK(FailTimerId == (UINT_PTR)-1);
    CheckClockTimer(Clock);
    CHECK(Clock.IsTimerEnabled);
    CHECK(FireNextTimerBefore(&Clock, 120000));
    CHECK(Clock.LocalTime.wMinute == 1);
    CheckClockTimer(Clock);
    CHECK(Clock.IsInitTimerEnabled);

    /* The boundary timer must keep ticking if switching back fails too. */
    ZeroMemory(Timers, sizeof(Timers));
    Clock.IsTimerEnabled = Clock.IsInitTimerEnabled = FALSE;
    InterruptMs = 0;
    WallStartMs = 12 * 3600000ULL + 59990;
    CHECK(Clock.ResetTime());
    FailTimerId = ID_TRAYCLOCK_TIMER;
    CHECK(FireNextTimerBefore(&Clock, 10));
    CHECK(FailTimerId == (UINT_PTR)-1);
    CHECK(Clock.LocalTime.wMinute == 1);
    CheckClockTimer(Clock);
    CHECK(Clock.IsInitTimerEnabled);
    CHECK(FireNextTimerBefore(&Clock, 20));
    CheckClockTimer(Clock);
    CHECK(Clock.IsTimerEnabled);
}

static void CheckQueuedTickWhileHidden(void)
{
    CComObject<CTrayClockWnd> ClockObject;
    CTrayClockWnd &Clock = ClockObject;
    TaskbarSettings Settings;
    BOOL Handled = TRUE;
    UINT Armed = 0;

    ZeroMemory(Timers, sizeof(Timers));
    InterruptMs = 0;
    WallStartMs = 12 * 3600000ULL;
    g_TaskbarSettings.ClockSeconds = FALSE;
    g_TaskbarSettings.Placement.NoClock = FALSE;
    Clock.m_hWnd = (HWND)1;
    Clock.IsTimerEnabled = SetTimer(Clock.m_hWnd, ID_TRAYCLOCK_TIMER, 60000, NULL) != 0;
    CHECK(Clock.IsTimerEnabled);

    WindowVisible = TRUE;
    Settings = g_TaskbarSettings;
    Settings.Placement.NoClock = TRUE;
    Clock.OnTaskbarSettingsChanged(0, 0, (LPARAM)&Settings, Handled);
    CHECK(!WindowVisible);
    CHECK(!Clock.IsTimerEnabled);
    CHECK(!Clock.IsInitTimerEnabled);

    /* KillTimer leaves a tick that was already posted in the queue. */
    InterruptMs = 60000;
    Clock.OnTimer(WM_TIMER, ID_TRAYCLOCK_TIMER, 0, Handled);
    for (const FAKE_TIMER &Timer : Timers)
        Armed += Timer.Armed;
    CHECK(Armed == 0);
    CHECK(!Clock.IsTimerEnabled);
    CHECK(!Clock.IsInitTimerEnabled);

    g_TaskbarSettings.Placement.NoClock = FALSE;
    WindowVisible = FALSE;
}

static void RunMinutes(BOOL ShowSeconds)
{
    CComObject<CTrayClockWnd> ClockObject;
    CTrayClockWnd &Clock = ClockObject;
    UINT Minute;

    ZeroMemory(Timers, sizeof(Timers));
    InterruptMs = 0;
    WallStartMs = (12 * 60 + 0) * 60000ULL + 30000;
    g_TaskbarSettings.ClockSeconds = ShowSeconds;
    Clock.m_hWnd = (HWND)1;

    CHECK(Clock.ResetTime());
    for (Minute = 1; Minute <= 30; Minute++)
    {
        ULONGLONG ShownAtMs = (12 * 60 + Minute) * 60000ULL + 500;
        ULONGLONG LimitMs = (ShownAtMs - WallStartMs) * 1000000 / (1000000 - SLEW_PPM);

        while (FireNextTimerBefore(&Clock, LimitMs))
            ;
        InterruptMs = LimitMs;
        CheckClockTimer(Clock);
        CHECK(Clock.LocalTime.wHour == 12);
        CHECK(Clock.LocalTime.wMinute == Minute);
        if (Clock.LocalTime.wMinute != Minute)
            fprintf(stderr, "seconds %d: at 12:%02u:00.500 the clock shows 12:%02u\n",
                    ShowSeconds, Minute, Clock.LocalTime.wMinute);
    }
}

int main()
{
    CheckWindowTimer();
    RunMinutes(FALSE);
    RunMinutes(TRUE);
    CheckTimerFailure();
    CheckQueuedTickWhileHidden();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
