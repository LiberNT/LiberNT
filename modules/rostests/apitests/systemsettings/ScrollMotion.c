/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page moves as fast on every display, and once per frame
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#define SECOND 12000000
#define NEAR_TARGET 2

static LONGLONG Clock;
static HRESULT FlushResult;
static UINT Flushes, Sleeps, Looks, Yields;
static DWORD Slept;
static UINT WheelLines;

static BOOL
StoppedCounter(LARGE_INTEGER *Counter)
{
    Counter->QuadPart = Clock;
    return TRUE;
}

static BOOL
StoppedFrequency(LARGE_INTEGER *Frequency)
{
    Frequency->QuadPart = SECOND;
    return TRUE;
}

static HRESULT
CountFlush(void)
{
    Flushes++;
    return FlushResult;
}

static void
CountSleep(DWORD Milliseconds)
{
    Sleeps++;
    Slept = Milliseconds;
}

static BOOL
ChosenLines(UINT Action, UINT Param, void *Value, UINT Flags)
{
    if (Action != SPI_GETWHEELSCROLLLINES)
        return SystemParametersInfoW(Action, Param, Value, Flags);
    *(UINT *)Value = WheelLines;
    return TRUE;
}

/* A look without PM_NOYIELD releases everybody who waits until the program is idle */
static BOOL
CountLook(MSG *Message, HWND Window, UINT First, UINT Last, UINT Flags)
{
    Looks++;
    if (!(Flags & PM_NOYIELD))
        Yields++;
    return PeekMessageW(Message, Window, First, Last, Flags);
}

#define QueryPerformanceCounter StoppedCounter
#define QueryPerformanceFrequency StoppedFrequency
#define DwmFlush CountFlush
#define Sleep CountSleep
#define PeekMessageW CountLook
#define SystemParametersInfoW ChosenLines
#include <systemsettings/scrollmotion.c>
#undef QueryPerformanceCounter
#undef QueryPerformanceFrequency
#undef DwmFlush
#undef Sleep
#undef PeekMessageW
#undef SystemParametersInfoW

/* Where a page is that was sent from 100 to the target, with so many frames in the tenth of a second */
static int
PositionAfterTenth(int Target, UINT Frames, const LONGLONG *Lengths)
{
    SCROLL_MOTION Motion = { 0 };
    int Position = 100;
    UINT Frame;

    Clock = 5 * SECOND;
    ok(SettingsScrollBy(&Motion, Position, Target - Position, 10000), "To %d: the motion did not start\n", Target);
    for (Frame = 0; Frame < Frames; Frame++)
    {
        Clock += Lengths ? Lengths[Frame] : SECOND / 10 / Frames;
        Position = SettingsScrollStep(&Motion, Position, NEAR_TARGET);
    }
    return Position;
}

static void
TestRates(void)
{
    static const UINT Frames[] = { 3, 5, 10, 12, 24 };
    static const LONGLONG Late[] = { SECOND / 60, SECOND / 60, SECOND / 20, SECOND / 60 };
    static const int Targets[] = { 164, 900, 0 };
    UINT Target, Index;

    for (Target = 0; Target < _countof(Targets); Target++)
    {
        const int Expected = PositionAfterTenth(Targets[Target], 6, NULL);

        ok(Expected != 100, "To %d: the page did not move\n", Targets[Target]);
        for (Index = 0; Index < _countof(Frames); Index++)
        {
            const int Position = PositionAfterTenth(Targets[Target], Frames[Index], NULL);

            ok(abs(Position - Expected) <= 1, "To %d: at %d with %u frames, at %d with 6\n", Targets[Target], Position, Frames[Index],
               Expected);
        }
        Index = PositionAfterTenth(Targets[Target], _countof(Late), Late);
        ok(abs((int)Index - Expected) <= 1, "To %d: at %d with a late frame, at %d without\n", Targets[Target], (int)Index, Expected);
    }
}

static void
TestWay(int From, int Distance, int Maximum, int Expected)
{
    SCROLL_MOTION Motion = { 0 };
    int Position = From, Next;
    BOOL Moved = FALSE;
    UINT Frame, Back = 0;

    ok(SettingsScrollBy(&Motion, Position, Distance, Maximum), "%d%+d: the motion did not start\n", From, Distance);
    for (Frame = 0; Motion.Running && Frame < 60; Frame++)
    {
        Clock += SECOND / 60;
        Next = SettingsScrollStep(&Motion, Position, NEAR_TARGET);
        if (Expected > From ? Next < Position || Next > Expected : Next > Position || Next < Expected)
            Back++;
        if (Frame == 0)
            Moved = Next != Position;
        Position = Next;
    }
    ok(!Motion.Running && Position == Expected, "%d%+d: at %d after %u frames, running %d\n", From, Distance, Position, Frame,
       Motion.Running);
    ok(Moved, "%d%+d: the first frame did not move\n", From, Distance);
    ok(Back == 0, "%d%+d: %u steps went back or too far\n", From, Distance, Back);
    ok(SettingsScrollStep(&Motion, Position, NEAR_TARGET) == Position, "%d%+d: the page moved after its end\n", From, Distance);
}

static void
TestChanges(void)
{
    SCROLL_MOTION Motion = { 0 };
    int Position, Next;

    ok(!SettingsScrollBy(&Motion, 0, -64, 500) && !Motion.Running, "The page moved above its start\n");
    ok(!SettingsScrollBy(&Motion, 500, 64, 500) && !Motion.Running, "The page moved below its end\n");

    /* Another turn of the wheel adds to the way and does not start again */
    SettingsScrollBy(&Motion, 100, 64, 500);
    Clock += SECOND / 60;
    Position = SettingsScrollStep(&Motion, 100, NEAR_TARGET);
    ok(SettingsScrollBy(&Motion, Position, 64, 500) && Motion.Target == 228, "The second turn leads to %d\n", Motion.Target);
    ok(SettingsScrollStep(&Motion, Position, NEAR_TARGET) == Position, "The page moved without time passing\n");
    ok(SettingsScrollBy(&Motion, Position, -128, 500) && Motion.Target == 100, "The way back leads to %d\n", Motion.Target);
    Clock += SECOND / 60;
    Next = SettingsScrollStep(&Motion, Position, NEAR_TARGET);
    ok(Next < Position, "The page went from %d to %d on its way back\n", Position, Next);

    /* The scroll bar was dragged meanwhile */
    Clock += SECOND / 60;
    ok(SettingsScrollStep(&Motion, 300, NEAR_TARGET) == 300 && !Motion.Running, "The motion went on after another scroll\n");
    SettingsScrollBy(&Motion, 100, 64, 500);
    ok(SettingsScrollBy(&Motion, 300, 64, 500) && Motion.Target == 364, "The turn after another scroll leads to %d\n", Motion.Target);
}

static int
Turn(SCROLL_MOTION *Motion, int Delta, UINT Count, int Notch)
{
    int Distance = 0;

    while (Count--)
        Distance += SettingsWheelDistance(Motion, Delta, Notch);
    return Distance;
}

/* A touchpad sends one notch in many small turns, and all of them together go as far */
static void
TestWheel(void)
{
    static const struct { UINT Lines; int Notch; } Choices[] =
    {
        { 0, 0 }, { 1, 21 }, { 3, 64 }, { 6, 128 }, { 100, 500 }, { WHEEL_PAGESCROLL, 500 }
    };
    static const int Deltas[] = { 1, 2, 7, 30, 40, 120 };
    SCROLL_MOTION Motion = { 0 };
    UINT Index;

    for (Index = 0; Index < _countof(Choices); Index++)
    {
        WheelLines = Choices[Index].Lines;
        ok_int(SettingsWheelNotch(64, 500), Choices[Index].Notch);
    }
    for (Index = 0; Index < _countof(Deltas); Index++)
    {
        ZeroMemory(&Motion, sizeof(Motion));
        ok_int(Turn(&Motion, -Deltas[Index], 840 / Deltas[Index], 64), 7 * 64);
        ok_int(Turn(&Motion, Deltas[Index], 840 / Deltas[Index], 64), -7 * 64);
    }

    /* What is left of a turn does not hold back a turn the other way */
    ZeroMemory(&Motion, sizeof(Motion));
    ok_int(Turn(&Motion, -1, 1, 64), 0);
    ok_int(Turn(&Motion, 2, 1, 64), -1);

    /* A key goes on from where the page is going */
    ok_int(SettingsScrollGoal(&Motion, 100), 100);
    SettingsScrollBy(&Motion, 100, 64, 500);
    ok_int(SettingsScrollGoal(&Motion, 100), 164);
    ok_int(SettingsScrollGoal(&Motion, 300), 300);
}

static void
TestWait(void)
{
    Flushes = Sleeps = 0;
    FlushResult = S_OK;
    SettingsScrollWait();
    ok(Flushes == 1 && Sleeps == 0, "A shown frame: %u flushes, %u sleeps\n", Flushes, Sleeps);
    FlushResult = DWM_E_COMPOSITIONDISABLED;
    SettingsScrollWait();
    ok(Flushes == 2 && Sleeps == 1 && Slept == USER_TIMER_MINIMUM, "No compositor: %u flushes, %u sleeps, the last for %lu ms\n", Flushes,
       Sleeps, Slept);
}

/* Input and the events of the program get their turn while a page moves */
static void
TestWork(void)
{
    SCROLL_MOTION Motion = { 0 };
    HANDLE Events[2];
    MSG Message;
    UINT Moves;

    Events[0] = CreateEventW(NULL, FALSE, FALSE, NULL);
    Events[1] = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Events[0] || !Events[1])
    {
        skip("no events\n");
        return;
    }
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE));

    Looks = Yields = 0;
    for (Moves = 0; Moves < 2; Moves++)
    {
        Motion.Running = Moves;
        if (Moves)
        {
            ok(SettingsNextWork(&Motion, Events, 2, &Message) == SettingsWorkFrame, "Nothing waits: no frame\n");
            ok(SettingsNextWork(&Motion, NULL, 0, &Message) == SettingsWorkFrame, "No events: no frame\n");
        }
        SetEvent(Events[1]);
        PostThreadMessageW(GetCurrentThreadId(), WM_APP, 5, 0);
        ok(SettingsNextWork(&Motion, Events, 2, &Message) == SettingsWorkEvent, "Moving %u: the event had to wait\n", Moves);
        Message.message = 0;
        ok(SettingsNextWork(&Motion, Events, 2, &Message) == SettingsWorkMessage && Message.message == WM_APP && Message.wParam == 5,
           "Moving %u: got message %#x\n", Moves, Message.message);
        PostThreadMessageW(GetCurrentThreadId(), WM_APP, 6, 0);
        ok(SettingsNextWork(&Motion, NULL, 0, &Message) == SettingsWorkMessage && Message.wParam == 6, "Moving %u: no message without events\n",
           Moves);
        PostQuitMessage(0);
        ok(SettingsNextWork(&Motion, Events, 2, &Message) == SettingsWorkQuit, "Moving %u: the end of the program was missed\n", Moves);
    }
    ok(Looks != 0 && Yields == 0, "%u of %u looks for a message called the program idle\n", Yields, Looks);
    CloseHandle(Events[0]);
    CloseHandle(Events[1]);
}

START_TEST(ScrollMotion)
{
    TestRates();
    TestWay(0, 64, 5000, 64);
    TestWay(1000, -256, 5000, 744);
    TestWay(4900, 640, 5000, 5000);
    TestWay(30, -64, 5000, 0);
    TestWay(10, 3, 5000, 13);
    TestChanges();
    TestWheel();
    TestWait();
    TestWork();
}
