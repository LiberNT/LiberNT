/*
 * stickykeys_gap_probe: measures what counts as "SHIFT pressed five times"
 * for the StickyKeys hotkey (LiberNT/LiberNT#1014).
 *
 * LiberNT uses placeholders until this runs on Windows 11:
 *   - a pause longer than 1000 ms between presses starts the count again
 *     (STICKY_HOTKEY_GAP_MS in win32k access.c);
 *   - any other key starts the count again;
 *   - left and right Shift both count.
 *
 * Each trial plays five clicks; press Shift on each click. A low-level hook
 * records when your presses really happened, so the result does not depend
 * on how well you keep time. After the fifth press the probe checks whether
 * StickyKeys turned on, then turns it off again for the next trial.
 *
 * StickyKeys is set up with fWinIni = 0 (nothing is saved), with
 * SKF_HOTKEYACTIVE on and SKF_CONFIRMHOTKEY and SKF_HOTKEYSOUND off, so no
 * dialog appears. The original settings are restored on exit and on Ctrl+C.
 *
 * Use a PHYSICAL keyboard (injected input does not trigger the hotkey).
 * Output: console and stickykeys_gap_probe_log.txt.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

typedef enum _TRIAL_KIND
{
    TrialLeft,          /* left Shift only */
    TrialMixed,         /* left and right in turn */
    TrialOtherKey       /* press A between the 4th and 5th Shift */
} TRIAL_KIND;

typedef struct _TRIAL
{
    DWORD IntervalMs;
    TRIAL_KIND Kind;
    const char *Description;
} TRIAL;

static const TRIAL g_Trials[] =
{
    {  300, TrialLeft,     "left Shift, 0.3 s apart" },
    {  600, TrialLeft,     "left Shift, 0.6 s apart" },
    {  900, TrialLeft,     "left Shift, 0.9 s apart" },
    { 1200, TrialLeft,     "left Shift, 1.2 s apart" },
    { 1500, TrialLeft,     "left Shift, 1.5 s apart" },
    { 2000, TrialLeft,     "left Shift, 2.0 s apart" },
    { 3000, TrialLeft,     "left Shift, 3.0 s apart" },
    {  400, TrialMixed,    "LEFT, RIGHT, LEFT, RIGHT, LEFT Shift, 0.4 s apart" },
    {  400, TrialOtherKey, "left Shift x4, then the A key, then left Shift, 0.4 s apart" },
};

#define MAX_EVENTS 64

typedef struct _EVENT
{
    DWORD Vk;
    DWORD Time;
} EVENT;

static FILE *g_Log;
static STICKYKEYS g_Orig;
static volatile LONG g_Saved;
static EVENT g_Events[MAX_EVENTS];
static volatile LONG g_EventCount;
static DWORD g_LastDownVk;
static DWORD g_HookThreadId;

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

static BOOL
GetSticky(STICKYKEYS *Sk)
{
    ZeroMemory(Sk, sizeof(*Sk));
    Sk->cbSize = sizeof(*Sk);
    return SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof(*Sk), Sk, 0);
}

static DWORD
GetFlags(void)
{
    STICKYKEYS Sk;

    return GetSticky(&Sk) ? Sk.dwFlags : 0;
}

static BOOL
SetStickyFlags(DWORD dwFlags)
{
    STICKYKEYS Sk = g_Orig;

    Sk.cbSize = sizeof(Sk);
    Sk.dwFlags = dwFlags;
    return SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(Sk), &Sk, 0);
}

static void
Restore(void)
{
    if (InterlockedCompareExchange(&g_Saved, 0, 0))
        SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(g_Orig), &g_Orig, 0);
}

static BOOL WINAPI
CtrlHandler(DWORD Type)
{
    (void)Type;
    Restore();
    return FALSE;
}

/* Records physical key presses (not typematic repeats, not injected input). */
static LRESULT CALLBACK
HookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    const KBDLLHOOKSTRUCT *Kb = (const KBDLLHOOKSTRUCT *)lParam;

    if (Code == HC_ACTION && !(Kb->flags & LLKHF_INJECTED))
    {
        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)
        {
            if (Kb->vkCode != g_LastDownVk)
            {
                LONG n = g_EventCount;

                if (n < MAX_EVENTS)
                {
                    g_Events[n].Vk = Kb->vkCode;
                    g_Events[n].Time = Kb->time;
                    InterlockedIncrement(&g_EventCount);
                }
            }
            g_LastDownVk = Kb->vkCode;
        }
        else if (Kb->vkCode == g_LastDownVk)
        {
            g_LastDownVk = 0;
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
    Hook = SetWindowsHookExW(WH_KEYBOARD_LL, HookProc, GetModuleHandleW(NULL), 0);
    if (!Hook)
        Log("SetWindowsHookEx failed (%lu)\n", GetLastError());
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (Hook)
        UnhookWindowsHookEx(Hook);
    return 0;
}

static const char *
KeyName(DWORD Vk)
{
    switch (Vk)
    {
        case VK_LSHIFT: return "LShift";
        case VK_RSHIFT: return "RShift";
        case 'A':       return "A";
    }
    return "other";
}

static void
RunTrial(UINT Index)
{
    const TRIAL *Trial = &g_Trials[Index];
    DWORD Start, i, MaxGap = 0, PrevShift = 0;
    LONG n, Shifts = 0;
    BOOL bOn;
    char Line[16];

    SetStickyFlags(SKF_AVAILABLE | SKF_HOTKEYACTIVE);
    Log("\n[T%u] %s\n", Index + 1, Trial->Description);
    printf("Press Enter, then press the keys on each click (5 clicks)... ");
    fflush(stdout);
    fgets(Line, sizeof(Line), stdin);

    InterlockedExchange(&g_EventCount, 0);
    Sleep(1000);
    Start = GetTickCount();
    for (i = 0; i < 5; i++)
    {
        while (GetTickCount() - Start < i * Trial->IntervalMs)
            Sleep(1);
        if (Trial->Kind == TrialOtherKey && i == 4)
            printf("  (A first) ");
        printf("  CLICK %lu\n", i + 1);
        Beep(1000, 40);
    }
    /* Leave time for the last press, then for StickyKeys to switch. */
    Sleep(min(Trial->IntervalMs, 1500) + 700);

    bOn = (GetFlags() & SKF_STICKYKEYSON) != 0;

    n = g_EventCount;
    for (i = 0; i < (DWORD)n; i++)
    {
        BOOL bShift = g_Events[i].Vk == VK_LSHIFT || g_Events[i].Vk == VK_RSHIFT;

        Log("    %6lu ms  %s\n", g_Events[i].Time - g_Events[0].Time, KeyName(g_Events[i].Vk));
        if (!bShift)
            continue;
        if (Shifts && g_Events[i].Time - PrevShift > MaxGap)
            MaxGap = g_Events[i].Time - PrevShift;
        PrevShift = g_Events[i].Time;
        Shifts++;
    }
    Log("    SUMMARY T%u: %ld Shift presses, longest gap %lu ms, other keys %ld -> StickyKeys %s\n",
        Index + 1, Shifts, MaxGap, n - Shifts, bOn ? "TURNED ON" : "stayed off");

    /* Off again for the next trial. */
    SetStickyFlags(SKF_AVAILABLE | SKF_HOTKEYACTIVE);
}

int
main(void)
{
    HANDLE Hook;
    UINT i;

    g_Log = fopen("stickykeys_gap_probe_log.txt", "w");
    if (!GetSticky(&g_Orig))
    {
        Log("SPI_GETSTICKYKEYS failed (%lu)\n", GetLastError());
        return 1;
    }
    InterlockedExchange(&g_Saved, 1);
    SetConsoleCtrlHandler(CtrlHandler, TRUE);
    Log("stickykeys_gap_probe: original StickyKeys flags 0x%08lx (restored on exit)\n", g_Orig.dwFlags);

    Hook = CreateThread(NULL, 0, HookThread, NULL, 0, &g_HookThreadId);
    Sleep(300);

    for (i = 0; i < ARRAYSIZE(g_Trials); i++)
        RunTrial(i);

    Log("\nThe gap limit lies between the longest gap that TURNED ON and the shortest that stayed off.\n");
    PostThreadMessageW(g_HookThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Hook, 2000);
    Restore();
    if (g_Log)
        fclose(g_Log);
    return 0;
}
