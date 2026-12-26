/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     StickyKeys, FilterKeys, ToggleKeys and MouseKeys for hardware input
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>
DBG_DEFAULT_CHANNEL(UserInput);

typedef struct _ACCESS_MODIFIER
{
    WORD Vk;
    WORD Scan;
    BOOL Extended;
    DWORD Latched;
    DWORD Locked;
} ACCESS_MODIFIER;

static const ACCESS_MODIFIER AccessModifiers[] =
{
    { VK_LSHIFT, 0x2A, FALSE, SKF_LSHIFTLATCHED, SKF_LSHIFTLOCKED },
    { VK_RSHIFT, 0x36, TRUE, SKF_RSHIFTLATCHED, SKF_RSHIFTLOCKED },
    { VK_LCONTROL, 0x1D, FALSE, SKF_LCTLLATCHED, SKF_LCTLLOCKED },
    { VK_RCONTROL, 0x1D, TRUE, SKF_RCTLLATCHED, SKF_RCTLLOCKED },
    { VK_LMENU, 0x38, FALSE, SKF_LALTLATCHED, SKF_LALTLOCKED },
    { VK_RMENU, 0x38, TRUE, SKF_RALTLATCHED, SKF_RALTLOCKED },
    { VK_LWIN, 0x5B, TRUE, SKF_LWINLATCHED, SKF_LWINLOCKED },
    { VK_RWIN, 0x5C, TRUE, SKF_RWINLATCHED, SKF_RWINLOCKED },
};

#define ACCESS_KEY_INDEX(Input) \
    (((Input)->wScan & 0x7F) | (((Input)->dwFlags & KEYEVENTF_EXTENDEDKEY) ? 0x80 : 0))

static BOOL gAccessKeyDown[256];
static BOOL gAccessKeyDelivered[256];
static BOOL gStickyPressed[_countof(AccessModifiers)];
static BOOL gStickyChord[_countof(AccessModifiers)];
static BOOL gStickyCycled[_countof(AccessModifiers)];

static UINT gFilterLastUpKey;
static DWORD gFilterLastUpTime;
static BOOL gFilterPending;
static KEYBDINPUT gFilterPendingInput;
static UINT_PTR gFilterTimer;

/* FIXME: Assumes Windows 11 generates Repeat Keys repeats instead of thinning the keyboard's; unverified */
static UINT_PTR gFilterRepeatTimer;
static BOOL gFilterRepeatArmed;
static BOOL gFilterRepeating;
static KEYBDINPUT gFilterRepeatInput;
static DWORD gFilterRepeatDue;

/* FIXME: Placeholder MouseKeys tick period; the Windows 11 value is unmeasured */
#define MOUSEKEYS_TICK_MS 20

/* FIXME: Placeholder step for a single press; the Windows 11 value is unmeasured */
#define MOUSEKEYS_TAP_STEP 1

static const struct { UINT Key; SHORT Dx; SHORT Dy; } MouseKeysMoves[] =
{
    { 0x47, -1, -1 }, { 0x48, 0, -1 }, { 0x49, 1, -1 }, { 0x4B, -1, 0 },
    { 0x4D, 1, 0 }, { 0x4F, -1, 1 }, { 0x50, 0, 1 }, { 0x51, 1, 1 },
};

static DWORD gMouseKeysStartTime;
static DWORD gMouseKeysLastTime;
static UINT gMouseKeysMoveKey;
static UINT gMouseKeysMoveIndex;
static BOOL gMouseKeysHeld;
static ULONG gMouseKeysRemainder;
static UINT_PTR gMouseKeysTimer;
static BOOL gMouseKeysTimerArmed;

#define STICKY_LATCHED_MASK 0xFF000000
#define STICKY_LOCKED_MASK  0x00FF0000

static DWORD gStickyReported;

#define STICKY_HOTKEY_PRESSES 5
/* FIXME: Placeholder pause that restarts the Shift count; the Windows 11 value is unmeasured */
#define STICKY_HOTKEY_GAP_MS  1000

static UINT gStickyHotkeyCount;
static DWORD gStickyHotkeyLastTime;
static BOOL gStickyHotkeyArmed;

#define ACCESS_INDEX_LSHIFT 0x2A
#define ACCESS_INDEX_LALT   0x38

static BOOL gMouseHotkeyArmed;

#define MOUSEKEYS_STATE_MASK (MKF_MOUSEKEYSON | MKF_MOUSEMODE | MKF_LEFTBUTTONSEL | MKF_RIGHTBUTTONSEL | \
                              MKF_LEFTBUTTONDOWN | MKF_RIGHTBUTTONDOWN)

static DWORD gMouseKeysReported;
static DWORD gFilterKeysReported;

typedef struct _ACCESS_HOLD_HOTKEY
{
    WORD Vk;
    DWORD HoldMs;
    VOID (*Toggle)(VOID);
    TIMERPROC TimerProc;
    UINT_PTR Timer;
    BOOL TimerArmed;
    BOOL Held;
    DWORD DownTime;
} ACCESS_HOLD_HOTKEY;

static VOID FilterHotkeyToggle(VOID);
static VOID ToggleHotkeyToggle(VOID);
static VOID CALLBACK FilterHotkeyTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime);
static VOID CALLBACK ToggleHotkeyTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime);

static ACCESS_HOLD_HOTKEY gFilterHotkey = { VK_RSHIFT, 8000, FilterHotkeyToggle, FilterHotkeyTimer };
/* FIXME: TOGGLEKEYS documents eight seconds for Num Lock; Windows 11 may use a shorter hold */
static ACCESS_HOLD_HOTKEY gToggleHotkey = { VK_NUMLOCK, 8000, ToggleHotkeyToggle, ToggleHotkeyTimer };

static VOID AccessDeliver(KEYBDINPUT *pKbdInput);
static VOID AccessRequestUserMode(UINT SpiAction, WORD Request);

/*
 * RIT timer callbacks run inside ProcessTimers, which holds TimerLock. Input injected there can call a
 * low-level hook, which leaves the user lock to wait for the hook's thread, and that thread waits for
 * TimerLock in PostTimerMessages: a deadlock. The callbacks only record that they fired, and
 * UserAccessRunTimers does the work once ProcessTimers has released TimerLock.
 */
#define ACCESS_TIMER_MOUSEKEYS     0x01
#define ACCESS_TIMER_FILTER_SLOW   0x02
#define ACCESS_TIMER_FILTER_REPEAT 0x04
#define ACCESS_TIMER_FILTER_HOTKEY 0x08
#define ACCESS_TIMER_TOGGLE_HOTKEY 0x10

static ULONG gAccessTimersFired;

static
VOID
AccessTimerFired(ULONG Timer)
{
    ASSERT(UserIsEnteredExclusive());
    gAccessTimersFired |= Timer;
}

static
VOID
AccessSound(UINT uType)
{
    if (hwndSAS)
        UserPostMessage(hwndSAS, WM_LOGONNOTIFY, LN_MESSAGE_BEEP, uType);
}

static
VOID
StickyNotifyState(VOID)
{
    DWORD State = gspv.stickykeys.dwFlags & (SKF_STICKYKEYSON | STICKY_LATCHED_MASK | STICKY_LOCKED_MASK);

    ASSERT(UserIsEnteredExclusive());
    ASSERT(((State & STICKY_LATCHED_MASK) >> 8 & (State & STICKY_LOCKED_MASK)) == 0);

    if (State == gStickyReported)
        return;
    gStickyReported = State;
    co_IntShellHookNotify(HSHELL_ACCESSIBILITYSTATE, ACCESS_STICKYKEYS, 0);
}

static
VOID
MouseKeysNotifyState(VOID)
{
    DWORD State = gspv.mousekeys.dwFlags & MOUSEKEYS_STATE_MASK;

    ASSERT(UserIsEnteredExclusive());

    if (State == gMouseKeysReported)
        return;
    gMouseKeysReported = State;
    co_IntShellHookNotify(HSHELL_ACCESSIBILITYSTATE, ACCESS_MOUSEKEYS, 0);
}

static
VOID
FilterNotifyState(VOID)
{
    DWORD State = gspv.filterkeys.dwFlags & FKF_FILTERKEYSON;

    ASSERT(UserIsEnteredExclusive());

    if (State == gFilterKeysReported)
        return;
    gFilterKeysReported = State;
    co_IntShellHookNotify(HSHELL_ACCESSIBILITYSTATE, ACCESS_FILTERKEYS, 0);
}

static
VOID
StickySendModifier(UINT Index, BOOL bUp)
{
    KEYBDINPUT KbdInput;

    RtlZeroMemory(&KbdInput, sizeof(KbdInput));
    KbdInput.wVk = AccessModifiers[Index].Vk;
    KbdInput.wScan = AccessModifiers[Index].Scan;
    KbdInput.dwFlags = (AccessModifiers[Index].Extended ? KEYEVENTF_EXTENDEDKEY : 0) | (bUp ? KEYEVENTF_KEYUP : 0);
    UserSendKeyboardInput(&KbdInput, FALSE);
}

static
INT
StickyFindModifier(WORD wVk)
{
    UINT i;

    for (i = 0; i < _countof(AccessModifiers); i++)
    {
        if (AccessModifiers[i].Vk == wVk)
            return (INT)i;
    }
    return -1;
}

static
VOID
StickyRelease(BOOL bLocked)
{
    UINT i;

    for (i = 0; i < _countof(AccessModifiers); i++)
    {
        DWORD State = gspv.stickykeys.dwFlags & (AccessModifiers[i].Latched | AccessModifiers[i].Locked);

        if (!State || (!bLocked && (State & AccessModifiers[i].Locked)))
            continue;
        gspv.stickykeys.dwFlags &= ~State;
        if (!gStickyPressed[i])
            StickySendModifier(i, TRUE);
    }
}

static
VOID
StickyProcess(KEYBDINPUT *pKbdInput)
{
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;
    INT Index = StickyFindModifier(pKbdInput->wVk);
    DWORD Latched, Locked;
    UINT i;

    if (Index < 0)
    {
        UserSendKeyboardInput(pKbdInput, FALSE);
        if (!bUp)
        {
            for (i = 0; i < _countof(AccessModifiers); i++)
            {
                if (gStickyPressed[i])
                    gStickyChord[i] = TRUE;
            }
            StickyRelease(FALSE);
        }
        return;
    }

    Latched = AccessModifiers[Index].Latched;
    Locked = AccessModifiers[Index].Locked;
    if (!bUp)
    {
        if (gStickyPressed[Index])
        {
            if (!(gspv.stickykeys.dwFlags & (Latched | Locked)) && !gStickyCycled[Index])
                UserSendKeyboardInput(pKbdInput, FALSE);
            return;
        }
        gStickyPressed[Index] = TRUE;
        gStickyChord[Index] = FALSE;
        gStickyCycled[Index] = FALSE;
        for (i = 0; i < _countof(AccessModifiers); i++)
        {
            if (i != (UINT)Index && gStickyPressed[i])
            {
                gStickyChord[i] = TRUE;
                gStickyChord[Index] = TRUE;
            }
        }
        if (gspv.stickykeys.dwFlags & Latched)
        {
            gStickyCycled[Index] = TRUE;
            gspv.stickykeys.dwFlags &= ~Latched;
            if (gspv.stickykeys.dwFlags & SKF_TRISTATE)
            {
                gspv.stickykeys.dwFlags |= Locked;
            }
            else
            {
                StickySendModifier((UINT)Index, TRUE);
            }
            if (gspv.stickykeys.dwFlags & SKF_AUDIBLEFEEDBACK)
                AccessSound((gspv.stickykeys.dwFlags & Locked) ? MB_ICONASTERISK : MB_OK);
            return;
        }
        if (gspv.stickykeys.dwFlags & Locked)
        {
            gStickyCycled[Index] = TRUE;
            gspv.stickykeys.dwFlags &= ~Locked;
            StickySendModifier((UINT)Index, TRUE);
            if (gspv.stickykeys.dwFlags & SKF_AUDIBLEFEEDBACK)
                AccessSound(MB_OK);
            return;
        }
        UserSendKeyboardInput(pKbdInput, FALSE);
        return;
    }

    gStickyPressed[Index] = FALSE;
    if (gStickyCycled[Index])
        return;
    if (gStickyChord[Index])
    {
        UserSendKeyboardInput(pKbdInput, FALSE);
        if (gspv.stickykeys.dwFlags & SKF_TWOKEYSOFF)
        {
            StickyRelease(TRUE);
            gspv.stickykeys.dwFlags &= ~SKF_STICKYKEYSON;
        }
        return;
    }
    gspv.stickykeys.dwFlags |= Latched;
    if (gspv.stickykeys.dwFlags & SKF_AUDIBLEFEEDBACK)
        AccessSound(MB_OK);
}

static
VOID
MouseKeysSend(DWORD dwFlags, LONG dx, LONG dy)
{
    MOUSEINPUT mi;

    RtlZeroMemory(&mi, sizeof(mi));
    mi.dx = dx;
    mi.dy = dy;
    mi.dwFlags = dwFlags;
    if (gpdeskInputDesktop && gpdeskInputDesktop->pDeskInfo)
        gpdeskInputDesktop->pDeskInfo->LastInputWasMouse = TRUE;
    UserSendMouseInput(&mi, FALSE);
}

static
BOOL
MouseKeysButton(UINT Key, BOOL bUp, BOOL bRepeat)
{
    DWORD Selected, Down = 0, Up = 0;

    switch (Key)
    {
        case 0x80 | 0x35:
        case 0x37:
        case 0x4A:
            if (!bUp)
            {
                Selected = Key == 0x4A ? MKF_RIGHTBUTTONSEL :
                           Key == 0x37 ? MKF_LEFTBUTTONSEL | MKF_RIGHTBUTTONSEL : MKF_LEFTBUTTONSEL;
                gspv.mousekeys.dwFlags = (gspv.mousekeys.dwFlags & ~(MKF_LEFTBUTTONSEL | MKF_RIGHTBUTTONSEL)) | Selected;
            }
            return TRUE;
        case 0x4C:
        case 0x4E:
        case 0x52:
        case 0x53:
            break;
        default:
            return FALSE;
    }
    if (bUp || bRepeat)
        return TRUE;

    Selected = gspv.mousekeys.dwFlags & (MKF_LEFTBUTTONSEL | MKF_RIGHTBUTTONSEL);
    if (!Selected)
        Selected = MKF_LEFTBUTTONSEL;
    if (Selected & MKF_LEFTBUTTONSEL)
    {
        Down |= MOUSEEVENTF_LEFTDOWN;
        Up |= MOUSEEVENTF_LEFTUP;
    }
    if (Selected & MKF_RIGHTBUTTONSEL)
    {
        Down |= MOUSEEVENTF_RIGHTDOWN;
        Up |= MOUSEEVENTF_RIGHTUP;
    }

    switch (Key)
    {
        case 0x4C:
            MouseKeysSend(Down, 0, 0);
            MouseKeysSend(Up, 0, 0);
            break;
        case 0x4E:
            MouseKeysSend(Down, 0, 0);
            MouseKeysSend(Up, 0, 0);
            MouseKeysSend(Down, 0, 0);
            MouseKeysSend(Up, 0, 0);
            break;
        case 0x52:
            MouseKeysSend(Down, 0, 0);
            gspv.mousekeys.dwFlags |= ((Selected & MKF_LEFTBUTTONSEL) ? MKF_LEFTBUTTONDOWN : 0) |
                                      ((Selected & MKF_RIGHTBUTTONSEL) ? MKF_RIGHTBUTTONDOWN : 0);
            break;
        case 0x53:
            Up = ((gspv.mousekeys.dwFlags & MKF_LEFTBUTTONDOWN) ? MOUSEEVENTF_LEFTUP : 0) |
                 ((gspv.mousekeys.dwFlags & MKF_RIGHTBUTTONDOWN) ? MOUSEEVENTF_RIGHTUP : 0);
            if (Up)
                MouseKeysSend(Up, 0, 0);
            gspv.mousekeys.dwFlags &= ~(MKF_LEFTBUTTONDOWN | MKF_RIGHTBUTTONDOWN);
            break;
    }
    return TRUE;
}

static
VOID
MouseKeysStopMotion(VOID)
{
    gMouseKeysMoveKey = 0;
    gMouseKeysHeld = FALSE;
    gMouseKeysRemainder = 0;
}

static
BOOL
MouseKeysMotionActive(VOID)
{
    return gMouseKeysMoveKey != 0 && gMouseKeysHeld &&
           (gspv.mousekeys.dwFlags & (MKF_MOUSEKEYSON | MKF_MOUSEMODE)) == (MKF_MOUSEKEYSON | MKF_MOUSEMODE) &&
           gAccessKeyDown[gMouseKeysMoveKey];
}

static
VOID
CALLBACK
MouseKeysTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    AccessTimerFired(ACCESS_TIMER_MOUSEKEYS);
}

static
VOID
MouseKeysTick(VOID)
{
    DWORD Now = EngGetTickCount32(), TimeToMax, Elapsed, Delta;
    ULONG Speed, Step;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(gMouseKeysTimerArmed);

    gMouseKeysTimerArmed = FALSE;
    if (!MouseKeysMotionActive())
    {
        MouseKeysStopMotion();
        return;
    }
    ASSERT(gMouseKeysMoveIndex < _countof(MouseKeysMoves));
    ASSERT(MouseKeysMoves[gMouseKeysMoveIndex].Key == gMouseKeysMoveKey);

    TimeToMax = max(gspv.mousekeys.iTimeToMaxSpeed, 1);
    Elapsed = min(Now - gMouseKeysStartTime, TimeToMax);
    Speed = 10 + (ULONG)(((ULONGLONG)(max(gspv.mousekeys.iMaxSpeed, 10) - 10) * Elapsed) / TimeToMax);
    if ((gspv.mousekeys.dwFlags & MKF_MODIFIERS) && IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL))
        Speed *= max(gspv.mousekeys.iCtrlSpeed, 1);

    Delta = min(Now - gMouseKeysLastTime, 100);
    gMouseKeysLastTime = Now;

    if ((gspv.mousekeys.dwFlags & MKF_MODIFIERS) && IS_KEY_DOWN(gafAsyncKeyState, VK_SHIFT))
    {
        /* FIXME: Placeholder Shift slow-mode rate of one pixel per tick */
        Step = 1;
        gMouseKeysRemainder = 0;
    }
    else
    {
        gMouseKeysRemainder += Speed * Delta;
        Step = gMouseKeysRemainder / 1000;
        gMouseKeysRemainder %= 1000;
    }

    if (Step)
    {
        MouseKeysSend(MOUSEEVENTF_MOVE,
                      MouseKeysMoves[gMouseKeysMoveIndex].Dx * (LONG)Step,
                      MouseKeysMoves[gMouseKeysMoveIndex].Dy * (LONG)Step);
    }

    gMouseKeysTimer = IntSetTimer(NULL, gMouseKeysTimer, MOUSEKEYS_TICK_MS, MouseKeysTimer,
                                  TMRF_RIT | TMRF_ONESHOT);
    gMouseKeysTimerArmed = gMouseKeysTimer != 0;
    if (!gMouseKeysTimerArmed)
        MouseKeysStopMotion();
}

static
BOOL
MouseKeysProcess(KEYBDINPUT *pKbdInput, UINT Key, BOOL bRepeat)
{
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;
    UINT i;

    ASSERT(UserIsEnteredExclusive());

    if (!(gspv.mousekeys.dwFlags & MKF_MOUSEKEYSON))
        return FALSE;
    if (((gspv.mousekeys.dwFlags & MKF_REPLACENUMBERS) != 0) != IS_KEY_LOCKED(gafAsyncKeyState, VK_NUMLOCK))
    {
        gspv.mousekeys.dwFlags &= ~MKF_MOUSEMODE;
        MouseKeysStopMotion();
        return FALSE;
    }
    gspv.mousekeys.dwFlags |= MKF_MOUSEMODE;
    if (MouseKeysButton(Key, bUp, bRepeat))
        return TRUE;

    for (i = 0; i < _countof(MouseKeysMoves); i++)
    {
        if (MouseKeysMoves[i].Key == Key)
            break;
    }
    if (i == _countof(MouseKeysMoves))
        return FALSE;

    if (bUp)
    {
        if (Key == gMouseKeysMoveKey)
            MouseKeysStopMotion();
        return TRUE;
    }

    if (!bRepeat)
    {
        gMouseKeysMoveKey = Key;
        gMouseKeysMoveIndex = i;
        gMouseKeysHeld = FALSE;
        gMouseKeysRemainder = 0;
        gMouseKeysStartTime = EngGetTickCount32();
        MouseKeysSend(MOUSEEVENTF_MOVE, MouseKeysMoves[i].Dx * MOUSEKEYS_TAP_STEP,
                      MouseKeysMoves[i].Dy * MOUSEKEYS_TAP_STEP);
        return TRUE;
    }

    if (Key == gMouseKeysMoveKey && !gMouseKeysHeld)
    {
        gMouseKeysHeld = TRUE;
        gMouseKeysLastTime = EngGetTickCount32();
        if (!gMouseKeysTimerArmed)
        {
            gMouseKeysTimer = IntSetTimer(NULL, gMouseKeysTimer, MOUSEKEYS_TICK_MS, MouseKeysTimer,
                                          TMRF_RIT | TMRF_ONESHOT);
            gMouseKeysTimerArmed = gMouseKeysTimer != 0;
            if (!gMouseKeysTimerArmed)
                gMouseKeysHeld = FALSE;
        }
    }
    return TRUE;
}

static
BOOL
FilterRepeatControl(VOID)
{
    return (gspv.filterkeys.dwFlags & FKF_FILTERKEYSON) && !gspv.filterkeys.iBounceMSec;
}

static
BOOL
FilterNoRepeat(VOID)
{
    /* FIXME: Zero repeat values are documented as invalid without Bounce keys; no repeat is a placeholder */
    return FilterRepeatControl() && !gspv.filterkeys.iRepeatMSec;
}

static VOID CALLBACK FilterRepeatTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime);

static
VOID
FilterRepeatArm(DWORD Elapse)
{
    gFilterRepeatTimer = IntSetTimer(NULL, gFilterRepeatTimer, max(Elapse, 1), FilterRepeatTimer,
                                     TMRF_RIT | TMRF_ONESHOT);
    gFilterRepeatArmed = gFilterRepeatTimer != 0;
    if (!gFilterRepeatArmed)
        gFilterRepeating = FALSE;
}

static
VOID
FilterRepeatStart(const KEYBDINPUT *pKbdInput)
{
    ASSERT(!(pKbdInput->dwFlags & KEYEVENTF_KEYUP));

    if (!FilterRepeatControl() || FilterNoRepeat())
        return;
    gFilterRepeatInput = *pKbdInput;
    gFilterRepeating = TRUE;
    gFilterRepeatDue = EngGetTickCount32() + gspv.filterkeys.iDelayMSec;
    if (!gFilterRepeatArmed)
        FilterRepeatArm(gspv.filterkeys.iDelayMSec);
}

static
VOID
CALLBACK
FilterRepeatTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    AccessTimerFired(ACCESS_TIMER_FILTER_REPEAT);
}

static
VOID
FilterRepeatTick(VOID)
{
    DWORD Now = EngGetTickCount32();
    UINT Key;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(gFilterRepeatArmed);

    gFilterRepeatArmed = FALSE;
    if (!gFilterRepeating)
        return;
    Key = ACCESS_KEY_INDEX(&gFilterRepeatInput);
    if (!FilterRepeatControl() || FilterNoRepeat() || !gAccessKeyDown[Key])
    {
        gFilterRepeating = FALSE;
        return;
    }
    /* RIT timers cannot be killed: a stale tick waits for the newer key's due time */
    if ((LONG)(gFilterRepeatDue - Now) > 0)
    {
        FilterRepeatArm(gFilterRepeatDue - Now);
        return;
    }

    AccessDeliver(&gFilterRepeatInput);
    gFilterRepeatDue = Now + gspv.filterkeys.iRepeatMSec;
    FilterRepeatArm(gspv.filterkeys.iRepeatMSec);
}

static
VOID
CALLBACK
FilterSlowKeysTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    AccessTimerFired(ACCESS_TIMER_FILTER_SLOW);
}

static
VOID
FilterSlowKeysTick(VOID)
{
    KEYBDINPUT KbdInput;
    UINT Key;

    if (!gFilterPending)
        return;
    gFilterPending = FALSE;
    KbdInput = gFilterPendingInput;
    Key = ACCESS_KEY_INDEX(&KbdInput);
    if (!(gspv.filterkeys.dwFlags & FKF_FILTERKEYSON) || !gAccessKeyDown[Key])
        return;
    if (gspv.filterkeys.dwFlags & FKF_CLICKON)
        AccessSound(MB_OK);
    AccessDeliver(&KbdInput);
    FilterRepeatStart(&KbdInput);
}

static
BOOL
FilterProcess(KEYBDINPUT *pKbdInput, UINT Key, BOOL bRepeat)
{
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;
    DWORD Now = EngGetTickCount32();

    if (!(gspv.filterkeys.dwFlags & FKF_FILTERKEYSON))
        return FALSE;

    if (gFilterPending && ACCESS_KEY_INDEX(&gFilterPendingInput) == Key)
    {
        if (bUp)
            gFilterPending = FALSE;
        return TRUE;
    }

    if (bUp)
    {
        if (gFilterRepeating && ACCESS_KEY_INDEX(&gFilterRepeatInput) == Key)
            gFilterRepeating = FALSE;
        gFilterLastUpKey = Key;
        gFilterLastUpTime = Now;
        return FALSE;
    }

    if (!bRepeat)
    {
        gFilterRepeating = FALSE;
        if (gspv.filterkeys.iBounceMSec)
            return Key == gFilterLastUpKey && Now - gFilterLastUpTime < gspv.filterkeys.iBounceMSec;
        if (gspv.filterkeys.dwFlags & FKF_CLICKON)
            AccessSound(MB_OK);
        if (gspv.filterkeys.iWaitMSec)
        {
            gFilterPendingInput = *pKbdInput;
            gFilterTimer = IntSetTimer(NULL, gFilterTimer, gspv.filterkeys.iWaitMSec, FilterSlowKeysTimer,
                                       TMRF_RIT | TMRF_ONESHOT);
            gFilterPending = gFilterTimer != 0;
            return gFilterPending;
        }
        FilterRepeatStart(pKbdInput);
        return FALSE;
    }

    return FilterRepeatControl();
}

static
VOID
AccessDeliver(KEYBDINPUT *pKbdInput)
{
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;
    WORD wVk = pKbdInput->wVk;
    UINT Key = ACCESS_KEY_INDEX(pKbdInput);

    if (bUp && !gAccessKeyDelivered[Key])
        return;
    gAccessKeyDelivered[Key] = !bUp;
    if (gspv.stickykeys.dwFlags & SKF_STICKYKEYSON)
    {
        StickyProcess(pKbdInput);
        StickyNotifyState();
    }
    else
    {
        UserSendKeyboardInput(pKbdInput, FALSE);
    }

    if (!bUp && (gspv.togglekeys.dwFlags & TKF_TOGGLEKEYSON) &&
        (wVk == VK_CAPITAL || wVk == VK_NUMLOCK || wVk == VK_SCROLL))
    {
        AccessRequestUserMode(SPI_SETTOGGLEKEYS,
                              IS_KEY_LOCKED(gafAsyncKeyState, wVk) ? LN_ACCESS_TONE_ON : LN_ACCESS_TONE_OFF);
    }
}

static
VOID
AccessRequestUserMode(UINT SpiAction, WORD Request)
{
    /* Raw input thread: HKCU writes and WM_SETTINGCHANGE go through winlogon to sethc.exe */
    ASSERT(SpiAction == SPI_SETSTICKYKEYS || SpiAction == SPI_SETMOUSEKEYS ||
           SpiAction == SPI_SETFILTERKEYS || SpiAction == SPI_SETTOGGLEKEYS);
    ASSERT(Request == LN_ACCESS_CONFIRM || Request == LN_ACCESS_SAVE ||
           (SpiAction == SPI_SETTOGGLEKEYS && (Request == LN_ACCESS_TONE_ON || Request == LN_ACCESS_TONE_OFF)));

    if (hwndSAS)
        UserPostMessage(hwndSAS, WM_LOGONNOTIFY, LN_ACCESSIBILITY, MAKELPARAM(SpiAction, Request));
}

static
VOID
AccessHotkeySwitch(UINT SpiAction, DWORD *pdwFlags, DWORD OnFlag, DWORD ConfirmFlag)
{
    ASSERT(UserIsEnteredExclusive());

    /* FIXME: No *_HOTKEYSOUND siren; whether Windows 11 confirms turning a feature off is unverified */
    if (!(*pdwFlags & OnFlag) && (*pdwFlags & ConfirmFlag))
    {
        AccessRequestUserMode(SpiAction, LN_ACCESS_CONFIRM);
        return;
    }
    *pdwFlags ^= OnFlag;
    UserAccessSettingsChanged();
    AccessRequestUserMode(SpiAction, LN_ACCESS_SAVE);
}

static
VOID
StickyHotkeyToggle(VOID)
{
    ASSERT(UserIsEnteredExclusive());

    TRACE("StickyKeys hotkey, currently %s\n", (gspv.stickykeys.dwFlags & SKF_STICKYKEYSON) ? "on" : "off");
    AccessHotkeySwitch(SPI_SETSTICKYKEYS, &gspv.stickykeys.dwFlags, SKF_STICKYKEYSON, SKF_CONFIRMHOTKEY);
}

static
VOID
StickyHotkeyProcess(KEYBDINPUT *pKbdInput, BOOL bRepeat)
{
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;
    BOOL bShift = pKbdInput->wVk == VK_LSHIFT || pKbdInput->wVk == VK_RSHIFT || pKbdInput->wVk == VK_SHIFT;
    DWORD Now;

    ASSERT(gStickyHotkeyCount < STICKY_HOTKEY_PRESSES);
    ASSERT(!gStickyHotkeyArmed || gStickyHotkeyCount == 0);

    if (bRepeat)
        return;
    if (!bShift)
    {
        if (!bUp)
        {
            gStickyHotkeyCount = 0;
            gStickyHotkeyArmed = FALSE;
        }
        return;
    }

    if (bUp)
    {
        /* At the release: switching at the press would latch the Shift whose release follows */
        if (!gStickyHotkeyArmed)
            return;
        gStickyHotkeyArmed = FALSE;
        if ((gspv.stickykeys.dwFlags & (SKF_AVAILABLE | SKF_HOTKEYACTIVE)) == (SKF_AVAILABLE | SKF_HOTKEYACTIVE))
            StickyHotkeyToggle();
        return;
    }

    Now = EngGetTickCount32();
    if (gStickyHotkeyCount && Now - gStickyHotkeyLastTime > STICKY_HOTKEY_GAP_MS)
        gStickyHotkeyCount = 0;
    gStickyHotkeyLastTime = Now;
    gStickyHotkeyArmed = FALSE;
    if (++gStickyHotkeyCount < STICKY_HOTKEY_PRESSES)
        return;
    gStickyHotkeyCount = 0;
    gStickyHotkeyArmed = TRUE;
}

static
VOID
MouseHotkeyToggle(VOID)
{
    ASSERT(UserIsEnteredExclusive());

    TRACE("MouseKeys hotkey, currently %s\n", (gspv.mousekeys.dwFlags & MKF_MOUSEKEYSON) ? "on" : "off");
    AccessHotkeySwitch(SPI_SETMOUSEKEYS, &gspv.mousekeys.dwFlags, MKF_MOUSEKEYSON, MKF_CONFIRMHOTKEY);
}

static
VOID
MouseHotkeyProcess(KEYBDINPUT *pKbdInput, BOOL bRepeat)
{
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;

    if (bRepeat)
        return;
    if (pKbdInput->wVk != VK_NUMLOCK)
    {
        if (!bUp)
            gMouseHotkeyArmed = FALSE;
        return;
    }

    if (!bUp)
    {
        /* FIXME: Key order, and whether Num Lock still toggles, are unverified against Windows 11 */
        gMouseHotkeyArmed = gAccessKeyDown[ACCESS_INDEX_LSHIFT] && gAccessKeyDown[ACCESS_INDEX_LALT];
        return;
    }
    if (!gMouseHotkeyArmed)
        return;
    gMouseHotkeyArmed = FALSE;
    if ((gspv.mousekeys.dwFlags & (MKF_AVAILABLE | MKF_HOTKEYACTIVE)) == (MKF_AVAILABLE | MKF_HOTKEYACTIVE))
        MouseHotkeyToggle();
}

static
VOID
FilterHotkeyToggle(VOID)
{
    ASSERT(UserIsEnteredExclusive());

    if ((gspv.filterkeys.dwFlags & (FKF_AVAILABLE | FKF_HOTKEYACTIVE)) != (FKF_AVAILABLE | FKF_HOTKEYACTIVE))
        return;
    TRACE("FilterKeys hotkey, currently %s\n", (gspv.filterkeys.dwFlags & FKF_FILTERKEYSON) ? "on" : "off");
    AccessHotkeySwitch(SPI_SETFILTERKEYS, &gspv.filterkeys.dwFlags, FKF_FILTERKEYSON, FKF_CONFIRMHOTKEY);
}

static
VOID
ToggleHotkeyToggle(VOID)
{
    ASSERT(UserIsEnteredExclusive());

    if ((gspv.togglekeys.dwFlags & (TKF_AVAILABLE | TKF_HOTKEYACTIVE)) != (TKF_AVAILABLE | TKF_HOTKEYACTIVE))
        return;
    TRACE("ToggleKeys hotkey, currently %s\n", (gspv.togglekeys.dwFlags & TKF_TOGGLEKEYSON) ? "on" : "off");
    AccessHotkeySwitch(SPI_SETTOGGLEKEYS, &gspv.togglekeys.dwFlags, TKF_TOGGLEKEYSON, TKF_CONFIRMHOTKEY);
}

static
VOID
HoldHotkeyArm(ACCESS_HOLD_HOTKEY *Hotkey, DWORD Elapse)
{
    Hotkey->Timer = IntSetTimer(NULL, Hotkey->Timer, Elapse, Hotkey->TimerProc, TMRF_RIT | TMRF_ONESHOT);
    Hotkey->TimerArmed = Hotkey->Timer != 0;
    if (!Hotkey->TimerArmed)
        Hotkey->Held = FALSE;
}

static
VOID
HoldHotkeyTick(ACCESS_HOLD_HOTKEY *Hotkey)
{
    DWORD Elapsed;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Hotkey->TimerArmed);

    Hotkey->TimerArmed = FALSE;
    if (!Hotkey->Held)
        return;

    Elapsed = EngGetTickCount32() - Hotkey->DownTime;
    /* RIT timers cannot be killed: a stale tick waits for the rest of a newer hold */
    if (Elapsed < Hotkey->HoldMs)
    {
        HoldHotkeyArm(Hotkey, Hotkey->HoldMs - Elapsed);
        return;
    }

    Hotkey->Held = FALSE;
    Hotkey->Toggle();
}

static
VOID
CALLBACK
FilterHotkeyTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    AccessTimerFired(ACCESS_TIMER_FILTER_HOTKEY);
}

static
VOID
CALLBACK
ToggleHotkeyTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    AccessTimerFired(ACCESS_TIMER_TOGGLE_HOTKEY);
}

static
VOID
HoldHotkeyProcess(ACCESS_HOLD_HOTKEY *Hotkey, KEYBDINPUT *pKbdInput, BOOL bRepeat)
{
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;

    ASSERT(!Hotkey->Held || Hotkey->TimerArmed);

    if (bRepeat)
        return;
    if (pKbdInput->wVk != Hotkey->Vk)
    {
        if (!bUp)
            Hotkey->Held = FALSE;
        return;
    }
    if (bUp)
    {
        Hotkey->Held = FALSE;
        return;
    }

    /* FIXME: No warning sounds during the hold; cancelling on another key is unverified */
    Hotkey->Held = TRUE;
    Hotkey->DownTime = EngGetTickCount32();
    if (!Hotkey->TimerArmed)
        HoldHotkeyArm(Hotkey, Hotkey->HoldMs);
}

/* Called by the raw input thread after ProcessTimers, with the user lock held and TimerLock released */
VOID
NTAPI
UserAccessRunTimers(VOID)
{
    ULONG Fired;

    ASSERT(UserIsEnteredExclusive());

    Fired = gAccessTimersFired;
    gAccessTimersFired = 0;
    if (Fired & ACCESS_TIMER_FILTER_HOTKEY)
        HoldHotkeyTick(&gFilterHotkey);
    if (Fired & ACCESS_TIMER_TOGGLE_HOTKEY)
        HoldHotkeyTick(&gToggleHotkey);
    if (Fired & ACCESS_TIMER_FILTER_SLOW)
        FilterSlowKeysTick();
    if (Fired & ACCESS_TIMER_FILTER_REPEAT)
        FilterRepeatTick();
    if (Fired & ACCESS_TIMER_MOUSEKEYS)
        MouseKeysTick();
}

VOID
NTAPI
UserAccessKeyboardInput(KEYBDINPUT *pKbdInput)
{
    UINT Key = ACCESS_KEY_INDEX(pKbdInput);
    BOOL bUp = (pKbdInput->dwFlags & KEYEVENTF_KEYUP) != 0;
    BOOL bRepeat = !bUp && gAccessKeyDown[Key];
    BOOL bConsumed;

    ASSERT(UserIsEnteredExclusive());

    bConsumed = MouseKeysProcess(pKbdInput, Key, bRepeat);
    MouseKeysNotifyState();
    if (!bConsumed)
        bConsumed = FilterProcess(pKbdInput, Key, bRepeat);
    gAccessKeyDown[Key] = !bUp;
    if (!bConsumed)
        AccessDeliver(pKbdInput);
    StickyHotkeyProcess(pKbdInput, bRepeat);
    MouseHotkeyProcess(pKbdInput, bRepeat);
    HoldHotkeyProcess(&gFilterHotkey, pKbdInput, bRepeat);
    HoldHotkeyProcess(&gToggleHotkey, pKbdInput, bRepeat);
}

VOID
NTAPI
UserAccessMouseButtonUp(VOID)
{
    if (gspv.stickykeys.dwFlags & SKF_STICKYKEYSON)
    {
        StickyRelease(FALSE);
        StickyNotifyState();
    }
}

VOID
NTAPI
UserAccessSettingsChanged(VOID)
{
    if (!(gspv.stickykeys.dwFlags & SKF_STICKYKEYSON))
        StickyRelease(TRUE);
    StickyNotifyState();
    if (!(gspv.filterkeys.dwFlags & FKF_FILTERKEYSON))
        gFilterPending = FALSE;
    if (!FilterRepeatControl() || FilterNoRepeat())
        gFilterRepeating = FALSE;
    FilterNotifyState();
    if (!(gspv.mousekeys.dwFlags & MKF_MOUSEKEYSON))
    {
        gspv.mousekeys.dwFlags &= ~(MKF_LEFTBUTTONDOWN | MKF_RIGHTBUTTONDOWN | MKF_MOUSEMODE);
        MouseKeysStopMotion();
    }
    MouseKeysNotifyState();
}
