/*
 * filterkeys_probe: black-box probe of FilterKeys Repeat Keys behavior.
 *
 * Purpose: answer these Repeat Keys questions (LiberNT/LiberNT#1014) on
 * Windows 11 (and later, on LiberNT with the same binary):
 *   - Does SPI_SETFILTERKEYS accept values the documentation calls invalid
 *     (iWaitMSec/iDelayMSec/iRepeatMSec zero while iBounceMSec is zero, or
 *     Bounce combined with repeat values, or values above 20000 ms)?
 *   - What does SPI_GETFILTERKEYS return afterwards?
 *   - While a physical key is held, how many WM_KEYDOWN messages arrive, and
 *     when? Does Windows generate repeats faster than the hardware typematic?
 *
 * Every setting change is made with fWinIni = 0, so nothing is written to the
 * registry. The original FilterKeys and keyboard repeat settings are restored
 * on exit, on Ctrl+C / console close, and before every case.
 *
 * Use a PHYSICAL keyboard (or a VM keyboard that is passed through as
 * hardware input). Injected input (SendInput, on-screen keyboards, some
 * remote-desktop paths) may bypass FilterKeys and make the results useless.
 *
 * Usage:
 *   filterkeys_probe.exe              SPI checks + interactive hold tests
 *   filterkeys_probe.exe --spi-only   SPI checks only (no keyboard needed)
 *
 * Output: printed to the console and written to filterkeys_probe_log.txt in
 * the current directory.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

/* ------------------------------------------------------------------------ */
/* Cases                                                                    */
/* ------------------------------------------------------------------------ */

typedef struct _PROBE_CASE
{
    const char *Id;
    const char *Purpose;
    BOOL On;
    DWORD Wait;
    DWORD Delay;
    DWORD Repeat;
    DWORD Bounce;
} PROBE_CASE;

/*
 * The hardware typematic is set to its slowest for the whole run
 * (SPI_SETKEYBOARDDELAY 3 = ~1 s, SPI_SETKEYBOARDSPEED 0 = ~2.5 repeats/s,
 * about 400 ms apart), so Repeat Keys values that are faster or slower than
 * that can be told apart from the hardware stream.
 */
static const PROBE_CASE g_Cases[] =
{
    { "C0",  "FilterKeys off: hardware typematic baseline",              FALSE,   0,     0,   0,   0 },
    { "C1",  "valid, repeat faster than hardware (generates repeats?)",  TRUE,  300,   600, 200,   0 },
    { "C2",  "valid, repeat slower than hardware (thins repeats?)",      TRUE,  300,  1500, 800,   0 },
    { "C3",  "CPL 'No repeat': wait/delay/repeat/bounce all 0",          TRUE,    0,     0,   0,   0 },
    { "C4",  "wait set, delay 0, repeat 0",                              TRUE,  300,     0,   0,   0 },
    { "C5",  "wait set, delay set, repeat 0",                            TRUE,  300,  1000,   0,   0 },
    { "C6",  "wait set, delay 0, repeat set",                            TRUE,  300,     0, 500,   0 },
    { "C7",  "wait 0, delay and repeat set",                             TRUE,    0,   600, 200,   0 },
    { "C8",  "valid Bounce: bounce set, others 0",                       TRUE,    0,     0,   0, 500 },
    { "C9",  "Bounce combined with repeat values",                       TRUE,    0,   600, 200, 500 },
    { "C10", "delay above the documented 20000 ms maximum",              TRUE,  300, 30000, 200,   0 },
};

/* ------------------------------------------------------------------------ */
/* Logging                                                                  */
/* ------------------------------------------------------------------------ */

static FILE *g_Log;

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
LogFilterKeys(const char *Label, const FILTERKEYS *Fk)
{
    Log("    %-8s dwFlags=0x%08lx wait=%lu delay=%lu repeat=%lu bounce=%lu\n",
        Label, Fk->dwFlags, Fk->iWaitMSec, Fk->iDelayMSec, Fk->iRepeatMSec, Fk->iBounceMSec);
}

/* ------------------------------------------------------------------------ */
/* Settings save / restore                                                  */
/* ------------------------------------------------------------------------ */

static FILTERKEYS g_OrigFk;
static UINT g_OrigKbdDelay;
static UINT g_OrigKbdSpeed;
static volatile LONG g_Saved;

static BOOL
GetFk(FILTERKEYS *Fk)
{
    ZeroMemory(Fk, sizeof(*Fk));
    Fk->cbSize = sizeof(*Fk);
    return SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof(*Fk), Fk, 0);
}

static BOOL
SetFk(const FILTERKEYS *Fk, DWORD *Error)
{
    FILTERKEYS Copy = *Fk;
    BOOL Ret;

    SetLastError(0xDEADBEEF);
    Ret = SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(Copy), &Copy, 0);
    if (Error)
        *Error = GetLastError();
    return Ret;
}

static void
RestoreAll(void)
{
    if (!InterlockedCompareExchange(&g_Saved, 0, 0))
        return;
    SetFk(&g_OrigFk, NULL);
    SystemParametersInfoW(SPI_SETKEYBOARDDELAY, g_OrigKbdDelay, NULL, 0);
    SystemParametersInfoW(SPI_SETKEYBOARDSPEED, g_OrigKbdSpeed, NULL, 0);
}

static BOOL WINAPI
CtrlHandler(DWORD CtrlType)
{
    (void)CtrlType;
    RestoreAll();
    return FALSE;
}

static void
ResetToOff(void)
{
    FILTERKEYS Off = g_OrigFk;

    Off.dwFlags &= ~FKF_FILTERKEYSON;
    SetFk(&Off, NULL);
}

/* ------------------------------------------------------------------------ */
/* SPI phase                                                                */
/* ------------------------------------------------------------------------ */

typedef struct _CASE_RESULT
{
    BOOL SetRet;
    DWORD SetError;
    FILTERKEYS Requested;
    FILTERKEYS Effective;
} CASE_RESULT;

static CASE_RESULT g_Results[ARRAYSIZE(g_Cases)];

static void
BuildRequest(const PROBE_CASE *Case, FILTERKEYS *Fk)
{
    *Fk = g_OrigFk;
    Fk->cbSize = sizeof(*Fk);
    /* Keep the user's other bits, but no click sounds or hotkey side effects. */
    Fk->dwFlags &= ~(FKF_FILTERKEYSON | FKF_CLICKON);
    Fk->dwFlags |= FKF_AVAILABLE;
    if (Case->On)
        Fk->dwFlags |= FKF_FILTERKEYSON;
    Fk->iWaitMSec = Case->Wait;
    Fk->iDelayMSec = Case->Delay;
    Fk->iRepeatMSec = Case->Repeat;
    Fk->iBounceMSec = Case->Bounce;
}

static BOOL
ApplyCase(UINT Index)
{
    const PROBE_CASE *Case = &g_Cases[Index];
    CASE_RESULT *Result = &g_Results[Index];

    ResetToOff();
    BuildRequest(Case, &Result->Requested);
    Result->SetRet = SetFk(&Result->Requested, &Result->SetError);
    GetFk(&Result->Effective);
    return Result->SetRet;
}

static void
RunSpiPhase(void)
{
    UINT i;

    Log("\n=== SPI phase: SPI_SETFILTERKEYS acceptance and read-back ===\n");
    for (i = 0; i < ARRAYSIZE(g_Cases); i++)
    {
        CASE_RESULT *Result = &g_Results[i];

        ApplyCase(i);
        Log("\n[%s] %s\n", g_Cases[i].Id, g_Cases[i].Purpose);
        LogFilterKeys("request", &Result->Requested);
        Log("    SET returned %d, GetLastError=%lu (0xDEADBEEF = not set)\n",
            Result->SetRet, Result->SetError);
        LogFilterKeys("readback", &Result->Effective);
        if (memcmp(&Result->Requested, &Result->Effective, sizeof(FILTERKEYS)) != 0)
            Log("    NOTE: read-back differs from request\n");
    }
    ResetToOff();
}

/* ------------------------------------------------------------------------ */
/* Hold phase                                                               */
/* ------------------------------------------------------------------------ */

#define MAX_EVENTS     2048
#define HOLD_MS        7000
#define ARM_TIMEOUT_MS 30000
#define SETTLE_MS      800

#define TIMER_HOLD     1
#define TIMER_ARM      2
#define TIMER_SETTLE   3

typedef enum _PHASE
{
    PHASE_ARMED,     /* waiting for the first key down */
    PHASE_HOLDING,   /* recording for HOLD_MS */
    PHASE_RELEASE,   /* asked the user to release */
    PHASE_SETTLE,    /* key released, catching stragglers */
    PHASE_DONE
} PHASE;

typedef struct _EVENT
{
    char Source;     /* 'H' = low-level hook, 'W' = window message */
    BOOL Down;
    UINT Vk;
    double Ms;       /* relative to the case start (first event) */
    DWORD Info;      /* hook: KBDLLHOOKSTRUCT.flags, window: lParam */
} EVENT;

static HWND g_Wnd;
static HHOOK g_Hook;
static LARGE_INTEGER g_Freq;
static LARGE_INTEGER g_T0;
static BOOL g_HaveT0;
static UINT g_HeldVk;
static PHASE g_Phase;
static UINT g_CaseIndex;
static UINT g_HoldCases[ARRAYSIZE(g_Cases)];
static UINT g_HoldCount;
static UINT g_HoldPos;
static EVENT g_Events[MAX_EVENTS];
static UINT g_EventCount;
static WCHAR g_Status[512];

static double
NowMs(void)
{
    LARGE_INTEGER Now;

    QueryPerformanceCounter(&Now);
    if (!g_HaveT0)
    {
        g_T0 = Now;
        g_HaveT0 = TRUE;
    }
    return (double)(Now.QuadPart - g_T0.QuadPart) * 1000.0 / (double)g_Freq.QuadPart;
}

static void
SetStatus(const WCHAR *Text)
{
    lstrcpynW(g_Status, Text, ARRAYSIZE(g_Status));
    InvalidateRect(g_Wnd, NULL, TRUE);
}

static void StartNextCase(void);
static void OnKey(char Source, BOOL Down, UINT Vk, DWORD Info);

static LRESULT CALLBACK
LowLevelKeyboardProc(int Code, WPARAM wParam, LPARAM lParam)
{
    if (Code == HC_ACTION)
    {
        const KBDLLHOOKSTRUCT *Kb = (const KBDLLHOOKSTRUCT *)lParam;
        BOOL Down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);

        OnKey('H', Down, Kb->vkCode, Kb->flags);
    }
    return CallNextHookEx(g_Hook, Code, wParam, lParam);
}

static void
RecordEvent(char Source, BOOL Down, UINT Vk, DWORD Info)
{
    EVENT *Ev;

    if (g_EventCount >= MAX_EVENTS)
        return;
    Ev = &g_Events[g_EventCount++];
    Ev->Source = Source;
    Ev->Down = Down;
    Ev->Vk = Vk;
    Ev->Ms = NowMs();
    Ev->Info = Info;
}

static void
OnKey(char Source, BOOL Down, UINT Vk, DWORD Info)
{
    if (g_Phase == PHASE_DONE)
        return;

    if (g_Phase == PHASE_ARMED)
    {
        if (!Down)
            return;
        g_HeldVk = Vk;
        g_Phase = PHASE_HOLDING;
        KillTimer(g_Wnd, TIMER_ARM);
        SetTimer(g_Wnd, TIMER_HOLD, HOLD_MS, NULL);
        SetStatus(L"Recording... keep holding the key.");
    }

    if (Vk != g_HeldVk)
    {
        RecordEvent(Source, Down, Vk, Info);
        return;
    }
    RecordEvent(Source, Down, Vk, Info);

    /* Either source's key up ends the hold; SETTLE_MS then catches the other one. */
    if (!Down && (g_Phase == PHASE_RELEASE || g_Phase == PHASE_HOLDING))
    {
        KillTimer(g_Wnd, TIMER_HOLD);
        g_Phase = PHASE_SETTLE;
        SetTimer(g_Wnd, TIMER_SETTLE, SETTLE_MS, NULL);
    }
}

static void
Summarize(UINT Index)
{
    const PROBE_CASE *Case = &g_Cases[Index];
    UINT i, WmDowns = 0, HookDowns = 0, HookInjected = 0, Gaps = 0;
    double FirstHookDown = -1, FirstWmDown = -1, PrevWmDown = -1, FirstGap = -1;
    double SumGap = 0, MinGap = 1e9, MaxGap = 0;

    Log("\n[%s] %s\n", Case->Id, Case->Purpose);
    LogFilterKeys("effective", &g_Results[Index].Effective);
    Log("    held vk=0x%02x, events:\n", g_HeldVk);
    for (i = 0; i < g_EventCount; i++)
    {
        const EVENT *Ev = &g_Events[i];

        if (Ev->Source == 'W')
        {
            Log("      %9.1f ms  W %-4s vk=0x%02x repeat=%u prev=%u\n",
                Ev->Ms, Ev->Down ? "DOWN" : "UP", Ev->Vk,
                (UINT)(Ev->Info & 0xFFFF), (UINT)((Ev->Info >> 30) & 1));
        }
        else
        {
            Log("      %9.1f ms  H %-4s vk=0x%02x llflags=0x%02lx%s\n",
                Ev->Ms, Ev->Down ? "DOWN" : "UP", Ev->Vk, Ev->Info,
                (Ev->Info & LLKHF_INJECTED) ? " INJECTED" : "");
        }

        if (Ev->Vk != g_HeldVk || !Ev->Down)
            continue;
        if (Ev->Source == 'H')
        {
            HookDowns++;
            if (Ev->Info & LLKHF_INJECTED)
                HookInjected++;
            if (FirstHookDown < 0)
                FirstHookDown = Ev->Ms;
            continue;
        }
        WmDowns++;
        if (FirstWmDown < 0)
        {
            FirstWmDown = Ev->Ms;
        }
        else
        {
            double Gap = Ev->Ms - PrevWmDown;

            if (FirstGap < 0)
            {
                FirstGap = Gap;
            }
            else
            {
                SumGap += Gap;
                Gaps++;
                if (Gap < MinGap)
                    MinGap = Gap;
                if (Gap > MaxGap)
                    MaxGap = Gap;
            }
        }
        PrevWmDown = Ev->Ms;
    }

    Log("    SUMMARY %s: hook downs=%u (injected %u), WM_KEYDOWN=%u", Case->Id, HookDowns, HookInjected, WmDowns);
    if (FirstHookDown >= 0 && FirstWmDown >= 0)
        Log(", accept latency=%.1f ms", FirstWmDown - FirstHookDown);
    if (FirstGap >= 0)
        Log(", first repeat after %.1f ms", FirstGap);
    if (Gaps)
        Log(", later repeats every %.1f ms (min %.1f, max %.1f)", SumGap / Gaps, MinGap, MaxGap);
    Log("\n");
    if (HookInjected)
        Log("    WARNING: input was injected, not hardware; FilterKeys results are not meaningful\n");
}

static void
FinishCase(void)
{
    KillTimer(g_Wnd, TIMER_HOLD);
    KillTimer(g_Wnd, TIMER_ARM);
    KillTimer(g_Wnd, TIMER_SETTLE);
    if (g_EventCount)
        Summarize(g_CaseIndex);
    else
        Log("\n[%s] skipped: no key pressed within %u s\n", g_Cases[g_CaseIndex].Id, ARM_TIMEOUT_MS / 1000);
    ResetToOff();
    StartNextCase();
}

static void
StartNextCase(void)
{
    WCHAR Text[512];
    UINT Index;

    if (g_HoldPos >= g_HoldCount)
    {
        g_Phase = PHASE_DONE;
        SetStatus(L"Done. Results are in filterkeys_probe_log.txt. You can close this window.");
        Log("\n=== Hold phase finished ===\n");
        return;
    }

    Index = g_HoldCases[g_HoldPos++];
    g_CaseIndex = Index;
    g_EventCount = 0;
    g_HaveT0 = FALSE;
    g_HeldVk = 0;

    if (!ApplyCase(Index))
    {
        Log("\n[%s] skipped: SPI_SETFILTERKEYS failed in the hold phase\n", g_Cases[Index].Id);
        StartNextCase();
        return;
    }

    g_Phase = PHASE_ARMED;
    _snwprintf(Text, ARRAYSIZE(Text),
               L"Case %u of %u (%hs): %hs\r\n\r\n"
               L"Click this window if needed, then press and HOLD the A key.\r\n"
               L"Keep holding until you hear a beep (about %u seconds), then release.\r\n\r\n"
               L"(If the case uses Slow Keys, the key may need a moment to register.)",
               g_HoldPos, g_HoldCount, g_Cases[Index].Id, g_Cases[Index].Purpose, HOLD_MS / 1000);
    Text[ARRAYSIZE(Text) - 1] = 0;
    SetStatus(Text);
    SetTimer(g_Wnd, TIMER_ARM, ARM_TIMEOUT_MS, NULL);
}

static LRESULT CALLBACK
WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    switch (Msg)
    {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            OnKey('W', TRUE, (UINT)wParam, (DWORD)lParam);
            return 0;

        case WM_KEYUP:
        case WM_SYSKEYUP:
            OnKey('W', FALSE, (UINT)wParam, (DWORD)lParam);
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_HOLD && g_Phase == PHASE_HOLDING)
            {
                KillTimer(hWnd, TIMER_HOLD);
                g_Phase = PHASE_RELEASE;
                MessageBeep(MB_OK);
                SetStatus(L"Release the key now.");
            }
            else if (wParam == TIMER_ARM && g_Phase == PHASE_ARMED)
            {
                FinishCase();
            }
            else if (wParam == TIMER_SETTLE && g_Phase == PHASE_SETTLE)
            {
                FinishCase();
            }
            return 0;

        case WM_PAINT:
        {
            PAINTSTRUCT Ps;
            RECT Rc;
            HDC Dc = BeginPaint(hWnd, &Ps);

            GetClientRect(hWnd, &Rc);
            InflateRect(&Rc, -16, -16);
            DrawTextW(Dc, g_Status, -1, &Rc, DT_LEFT | DT_TOP | DT_WORDBREAK);
            EndPaint(hWnd, &Ps);
            return 0;
        }

        case WM_DESTROY:
            RestoreAll();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static int
RunHoldPhase(void)
{
    WNDCLASSW Wc;
    MSG Msg;
    UINT i;

    for (i = 0; i < ARRAYSIZE(g_Cases); i++)
    {
        if (g_Results[i].SetRet)
            g_HoldCases[g_HoldCount++] = i;
        else
            Log("\n[%s] not hold-tested: SPI_SETFILTERKEYS rejected it\n", g_Cases[i].Id);
    }

    Log("\n=== Hold phase: %u case(s); typematic forced to slowest (delay 3, speed 0) ===\n", g_HoldCount);
    SystemParametersInfoW(SPI_SETKEYBOARDDELAY, 3, NULL, 0);
    SystemParametersInfoW(SPI_SETKEYBOARDSPEED, 0, NULL, 0);

    ZeroMemory(&Wc, sizeof(Wc));
    Wc.lpfnWndProc = WndProc;
    Wc.hInstance = GetModuleHandleW(NULL);
    Wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Wc.lpszClassName = L"FilterKeysProbe";
    if (!RegisterClassW(&Wc))
        return 1;

    g_Wnd = CreateWindowExW(0, Wc.lpszClassName, L"FilterKeys probe", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 720, 280, NULL, NULL, Wc.hInstance, NULL);
    if (!g_Wnd)
        return 1;
    ShowWindow(g_Wnd, SW_SHOW);
    SetForegroundWindow(g_Wnd);

    g_Hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, Wc.hInstance, 0);
    if (!g_Hook)
        Log("WARNING: low-level hook failed (%lu); only window messages are recorded\n", GetLastError());

    StartNextCase();
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }

    if (g_Hook)
        UnhookWindowsHookEx(g_Hook);
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Main                                                                     */
/* ------------------------------------------------------------------------ */

int
main(int argc, char **argv)
{
    OSVERSIONINFOEXW Ver;
    typedef LONG (WINAPI *RTL_GET_VERSION)(OSVERSIONINFOEXW *);
    RTL_GET_VERSION pRtlGetVersion;
    BOOL SpiOnly = (argc > 1 && strcmp(argv[1], "--spi-only") == 0);
    int Ret = 0;

    QueryPerformanceFrequency(&g_Freq);
    g_Log = fopen("filterkeys_probe_log.txt", "w");

    ZeroMemory(&Ver, sizeof(Ver));
    Ver.dwOSVersionInfoSize = sizeof(Ver);
    pRtlGetVersion = (RTL_GET_VERSION)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (pRtlGetVersion)
        pRtlGetVersion(&Ver);
    Log("filterkeys_probe: OS %lu.%lu.%lu, sizeof(FILTERKEYS)=%u\n",
        Ver.dwMajorVersion, Ver.dwMinorVersion, Ver.dwBuildNumber, (UINT)sizeof(FILTERKEYS));

    if (!GetFk(&g_OrigFk))
    {
        Log("SPI_GETFILTERKEYS failed (%lu)\n", GetLastError());
        return 1;
    }
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &g_OrigKbdDelay, 0);
    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &g_OrigKbdSpeed, 0);
    InterlockedExchange(&g_Saved, 1);
    SetConsoleCtrlHandler(CtrlHandler, TRUE);

    Log("\nOriginal settings (restored on exit):\n");
    LogFilterKeys("original", &g_OrigFk);
    Log("    keyboard delay=%u speed=%u\n", g_OrigKbdDelay, g_OrigKbdSpeed);

    RunSpiPhase();
    if (!SpiOnly)
        Ret = RunHoldPhase();

    RestoreAll();
    {
        FILTERKEYS Check;

        GetFk(&Check);
        Log("\nRestored:\n");
        LogFilterKeys("now", &Check);
    }
    if (g_Log)
        fclose(g_Log);
    return Ret;
}
