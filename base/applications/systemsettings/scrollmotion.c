/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Moving a page smoothly to where the mouse wheel sent it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "scrollmotion.h"

#include <assert.h>
#include <dwmapi.h>
#include <math.h>

/* In every 64th of a second a third of the way that is left */
#define STEPS_PER_SECOND 64
#define LEFT_PER_STEP (2.0 / 3)

int
SettingsScrollGoal(const SCROLL_MOTION *Motion, int Position)
{
    return Motion->Running && Position == Motion->Shown ? Motion->Target : Position;
}

int
SettingsWheelNotch(int ThreeLines, int View)
{
    UINT Lines = 3;

    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &Lines, 0);
    if (Lines == WHEEL_PAGESCROLL || Lines >= (UINT)View)
        return View;
    return min(MulDiv(ThreeLines, (int)Lines, 3), View);
}

int
SettingsWheelDistance(SCROLL_MOTION *Motion, int Delta, int Notch)
{
    int Distance;

    if ((Motion->Turned < 0) != (Delta < 0))
        Motion->Turned = 0;
    Motion->Turned += Delta * Notch;
    Distance = Motion->Turned / WHEEL_DELTA;
    Motion->Turned -= Distance * WHEEL_DELTA;
    return -Distance;
}

BOOL
SettingsScrollBy(SCROLL_MOTION *Motion, int Position, int Distance, int Maximum)
{
    const BOOL Continues = Motion->Running && Position == Motion->Shown;
    LARGE_INTEGER Now, Frequency;

    Motion->Target = max(0, min((Continues ? Motion->Target : Position) + Distance, Maximum));
    Motion->Running = Motion->Target != Position;
    if (!Motion->Running || Continues)
        return Motion->Running;
    /* The first frame moves the page already */
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Now);
    Motion->Last = Now.QuadPart - Frequency.QuadPart / STEPS_PER_SECOND;
    Motion->Shown = Position;
    Motion->Exact = Position;
    return TRUE;
}

int
SettingsScrollStep(SCROLL_MOTION *Motion, int Position, int Near)
{
    LARGE_INTEGER Now, Frequency;

    if (!Motion->Running || Position != Motion->Shown)
    {
        Motion->Running = FALSE;
        return Position;
    }
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Now);
    assert(Now.QuadPart >= Motion->Last);
    Motion->Exact = Motion->Target + (Motion->Exact - Motion->Target) *
                    pow(LEFT_PER_STEP, (double)(Now.QuadPart - Motion->Last) * STEPS_PER_SECOND / Frequency.QuadPart);
    Motion->Last = Now.QuadPart;
    if (fabs(Motion->Exact - Motion->Target) <= Near)
    {
        Motion->Exact = Motion->Target;
        Motion->Running = FALSE;
    }
    Motion->Shown = (int)floor(Motion->Exact + 0.5);
    return Motion->Shown;
}

void
SettingsScrollWait(void)
{
    if (FAILED(DwmFlush()))
        Sleep(USER_TIMER_MINIMUM);
}

static SETTINGS_WORK
WaitForMessage(MSG *Message)
{
    return GetMessageW(Message, NULL, 0, 0) > 0 ? SettingsWorkMessage : SettingsWorkQuit;
}

/* A signalled event comes first, then a message, and a frame when nothing else waits */
SETTINGS_WORK
SettingsNextWork(const SCROLL_MOTION *Motion, const HANDLE *Events, DWORD Count, MSG *Message)
{
    for (;;)
    {
        DWORD Result;

        if (Count && WaitForMultipleObjects(Count, Events, FALSE, 0) < WAIT_OBJECT_0 + Count)
            return SettingsWorkEvent;
        if (PeekMessageW(Message, NULL, 0, 0, PM_REMOVE | PM_NOYIELD))
            return Message->message == WM_QUIT ? SettingsWorkQuit : SettingsWorkMessage;
        if (Motion->Running)
            return SettingsWorkFrame;
        if (!Count)
            return WaitForMessage(Message);
        Result = MsgWaitForMultipleObjectsEx(Count, Events, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (Result < WAIT_OBJECT_0 + Count)
            return SettingsWorkEvent;
        if (Result == WAIT_FAILED)
            return WaitForMessage(Message);
    }
}
