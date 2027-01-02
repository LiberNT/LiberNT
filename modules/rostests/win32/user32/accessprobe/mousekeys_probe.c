/*
 * mousekeys_probe: measures how MouseKeys moves the pointer while a keypad
 * key is held (LiberNT/LiberNT#1014).
 *
 * LiberNT uses placeholders until this runs on Windows 11 (win32k access.c,
 * LiberNT/LiberNT#1014):
 *   - motion is driven by a 20 ms timer (MOUSEKEYS_TICK_MS), not by the
 *     keyboard's typematic repeats;
 *   - speed ramps from 10 to iMaxSpeed pixels per second over iTimeToMaxSpeed;
 *   - Ctrl multiplies the speed by 8 (iCtrlSpeed), Shift moves 1 pixel per tick;
 *   - a tap moves 1 pixel.
 *
 * A low-level mouse hook records every pointer move with its timestamp, so
 * the log gives the interval between moves (the tick period), the pixels per
 * move, and the speed over time.
 *
 * MouseKeys is set up with fWinIni = 0 (nothing is saved): on, Ctrl/Shift
 * modifiers on, iMaxSpeed 200, iTimeToMaxSpeed 2000. Pointer acceleration
 * ("Enhance pointer precision") is turned off while it runs so it cannot
 * scale the moves, and the keyboard repeat rate is set per trial. Everything
 * is restored on exit and on Ctrl+C.
 *
 * Use a PHYSICAL keyboard with a numeric keypad, Num Lock OFF.
 * Output: console and mousekeys_probe_log.txt.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

#define MAX_SPEED       200
#define TIME_TO_MAX     2000

typedef struct _TRIAL
{
    const char *Description;
    const char *Instruction;
    UINT KeyboardSpeed;     /* SPI_SETKEYBOARDSPEED: 0 slowest (~2.5/s) .. 31 fastest (~30/s) */
    UINT KeyboardDelay;     /* SPI_SETKEYBOARDDELAY: 0 (~250 ms) .. 3 (~1 s) */
} TRIAL;

static const TRIAL g_Trials[] =
{
    { "tap",                         "TAP keypad 6 once, briefly",                       31, 0 },
    { "hold, fast keyboard repeats", "HOLD keypad 6 for about 4 s",                      31, 0 },
    { "hold, slow keyboard repeats", "HOLD keypad 6 for about 4 s",                       0, 3 },
    { "hold with Ctrl",              "hold CTRL, then HOLD keypad 6 for about 2 s",      31, 0 },
    { "hold with Shift",             "hold SHIFT, then HOLD keypad 6 for about 4 s",     31, 0 },
};

#define MAX_MOVES 8192

typedef struct _MOVE
{
    DWORD Time;
    LONG X;
    LONG Y;
    DWORD Flags;
} MOVE;

static FILE *g_Log;
static MOVE g_Moves[MAX_MOVES];
static volatile LONG g_MoveCount;
static volatile LONG g_Recording;
static DWORD g_HookThreadId;

static MOUSEKEYS g_OrigMk;
static int g_OrigMouse[3];
static UINT g_OrigSpeed, g_OrigDelay;
static volatile LONG g_Saved;

static void
Log(const char *Format, ...)
{
    va_list Args;

    va_start(Args, Format);
    vprintf(Format, Args);
    va_end(Args);
    if (g_Log)
    {
        va_start(Args, Format);
        vfprintf(g_Log, Format, Args);
        va_end(Args);
        fflush(g_Log);
    }
    fflush(stdout);
}

static void
Restore(void)
{
    if (!InterlockedCompareExchange(&g_Saved, 0, 0))
        return;
    SystemParametersInfoW(SPI_SETMOUSEKEYS, sizeof(g_OrigMk), &g_OrigMk, 0);
    SystemParametersInfoW(SPI_SETMOUSE, 0, g_OrigMouse, 0);
    SystemParametersInfoW(SPI_SETKEYBOARDSPEED, g_OrigSpeed, NULL, 0);
    SystemParametersInfoW(SPI_SETKEYBOARDDELAY, g_OrigDelay, NULL, 0);
}

static BOOL WINAPI
CtrlHandler(DWORD Type)
{
    (void)Type;
    Restore();
    return FALSE;
}

static LRESULT CALLBACK
MouseHook(int Code, WPARAM wParam, LPARAM lParam)
{
    const MSLLHOOKSTRUCT *Ms = (const MSLLHOOKSTRUCT *)lParam;

    if (Code == HC_ACTION && wParam == WM_MOUSEMOVE && InterlockedCompareExchange(&g_Recording, 0, 0))
    {
        LONG n = g_MoveCount;

        if (n < MAX_MOVES)
        {
            g_Moves[n].Time = Ms->time;
            g_Moves[n].X = Ms->pt.x;
            g_Moves[n].Y = Ms->pt.y;
            g_Moves[n].Flags = Ms->flags;
            InterlockedIncrement(&g_MoveCount);
        }
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD WINAPI
HookThread(void *Param)
{
    HHOOK Hook;
    MSG Msg;

    (void)Param;
    Hook = SetWindowsHookExW(WH_MOUSE_LL, MouseHook, GetModuleHandleW(NULL), 0);
    if (!Hook)
        Log("SetWindowsHookEx failed (%lu)\n", GetLastError());
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (Hook)
        UnhookWindowsHookEx(Hook);
    return 0;
}

static void
Summarize(UINT Index)
{
    LONG n = g_MoveCount, i;
    LONG GapCount = 0, Total, Second;
    DWORD MinGap = MAXDWORD, MaxGap = 0, SumGap = 0;

    Log("\n[M%u] %s: %ld moves\n", Index + 1, g_Trials[Index].Description, n);
    if (n == 0)
        return;

    /* Every move, so the raw data is there for any later analysis. */
    for (i = 0; i < n; i++)
    {
        Log("    %6lu ms  x=%ld y=%ld  dx=%ld%s\n", g_Moves[i].Time - g_Moves[0].Time, g_Moves[i].X, g_Moves[i].Y,
            i ? g_Moves[i].X - g_Moves[i - 1].X : 0, (g_Moves[i].Flags & LLMHF_INJECTED) ? "  injected" : "");
    }

    for (i = 1; i < n; i++)
    {
        DWORD Gap = g_Moves[i].Time - g_Moves[i - 1].Time;

        GapCount++;
        SumGap += Gap;
        if (Gap < MinGap)
            MinGap = Gap;
        if (Gap > MaxGap)
            MaxGap = Gap;
    }
    Total = g_Moves[n - 1].X - g_Moves[0].X;
    Log("    SUMMARY M%u: total dx %ld px over %lu ms", Index + 1, Total,
        g_Moves[n - 1].Time - g_Moves[0].Time);
    if (GapCount)
        Log(", interval between moves avg %lu ms (min %lu, max %lu)", SumGap / GapCount, MinGap, MaxGap);
    Log("\n");

    /* Distance covered in each second of the hold: shows the ramp and the top speed in px/s. */
    for (Second = 0; Second < 6; Second++)
    {
        LONG First = -1, Last = -1;

        for (i = 0; i < n; i++)
        {
            DWORD t = g_Moves[i].Time - g_Moves[0].Time;

            if (t >= (DWORD)Second * 1000 && t < (DWORD)(Second + 1) * 1000)
            {
                if (First < 0)
                    First = i;
                Last = i;
            }
        }
        if (First >= 0)
        {
            LONG From = First ? g_Moves[First - 1].X : g_Moves[0].X;
            Log("    second %ld: %ld px\n", Second + 1, g_Moves[Last].X - From);
        }
    }
}

static void
RunTrial(UINT Index)
{
    const TRIAL *Trial = &g_Trials[Index];
    char Line[16];

    SystemParametersInfoW(SPI_SETKEYBOARDSPEED, Trial->KeyboardSpeed, NULL, 0);
    SystemParametersInfoW(SPI_SETKEYBOARDDELAY, Trial->KeyboardDelay, NULL, 0);
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 8, GetSystemMetrics(SM_CYSCREEN) / 2);

    Log("\n[M%u] %s (keyboard repeat speed %u, delay %u)\n", Index + 1, Trial->Description, Trial->KeyboardSpeed,
        Trial->KeyboardDelay);
    printf("Press Enter, then %s. Press Enter again when done... ", Trial->Instruction);
    fflush(stdout);
    fgets(Line, sizeof(Line), stdin);

    InterlockedExchange(&g_MoveCount, 0);
    InterlockedExchange(&g_Recording, 1);
    fgets(Line, sizeof(Line), stdin);
    InterlockedExchange(&g_Recording, 0);
    Summarize(Index);
}

int
main(void)
{
    MOUSEKEYS Mk;
    int NoAcceleration[3] = { 0, 0, 0 };
    HANDLE Hook;
    UINT i;

    g_Log = fopen("mousekeys_probe_log.txt", "w");

    g_OrigMk.cbSize = sizeof(g_OrigMk);
    if (!SystemParametersInfoW(SPI_GETMOUSEKEYS, sizeof(g_OrigMk), &g_OrigMk, 0) ||
        !SystemParametersInfoW(SPI_GETMOUSE, 0, g_OrigMouse, 0))
    {
        Log("Cannot read the MouseKeys or mouse settings (%lu)\n", GetLastError());
        return 1;
    }
    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &g_OrigSpeed, 0);
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &g_OrigDelay, 0);
    InterlockedExchange(&g_Saved, 1);
    SetConsoleCtrlHandler(CtrlHandler, TRUE);

    Log("mousekeys_probe: original MouseKeys flags 0x%08lx max %lu time %lu, iCtrlSpeed %lu (restored on exit)\n",
        g_OrigMk.dwFlags, g_OrigMk.iMaxSpeed, g_OrigMk.iTimeToMaxSpeed, g_OrigMk.iCtrlSpeed);

    Mk = g_OrigMk;
    Mk.dwFlags = MKF_AVAILABLE | MKF_MOUSEKEYSON | MKF_MODIFIERS;   /* keypad moves while Num Lock is off */
    Mk.iMaxSpeed = MAX_SPEED;
    Mk.iTimeToMaxSpeed = TIME_TO_MAX;
    if (!SystemParametersInfoW(SPI_SETMOUSEKEYS, sizeof(Mk), &Mk, 0))
        Log("SPI_SETMOUSEKEYS failed (%lu)\n", GetLastError());
    SystemParametersInfoW(SPI_SETMOUSE, 0, NoAcceleration, 0);
    Log("Using iMaxSpeed %u, iTimeToMaxSpeed %u, pointer acceleration off. Num Lock must be OFF.\n", MAX_SPEED,
        TIME_TO_MAX);

    Hook = CreateThread(NULL, 0, HookThread, NULL, 0, &g_HookThreadId);
    Sleep(300);

    for (i = 0; i < ARRAYSIZE(g_Trials); i++)
        RunTrial(i);

    Log("\nTick period: the average interval between moves in M2. Top speed in px/s: the last seconds of M2.\n"
        "Repeat-rate independence: M2 against M3. iCtrlSpeed: M4 against M2. Shift rate: M5. Tap step: M1.\n");
    PostThreadMessageW(g_HookThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Hook, 2000);
    Restore();
    if (g_Log)
        fclose(g_Log);
    return 0;
}
