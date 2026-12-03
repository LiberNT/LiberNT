/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     StickyKeys, MouseKeys, FilterKeys and ToggleKeys driven by hardware keyboard input
 * COPYRIGHT:   Copyright 2026 Prashanth Kamath <prashanth_kamath_2001@hotmail.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include "KbdAccess.h"

#ifndef KEY_MAKE
#define KEY_MAKE  0
#define KEY_BREAK 1
#endif

#define SC_LSHIFT  0x2A
#define SC_RSHIFT  0x36
#define SC_LALT    0x38
#define SC_NUMLOCK 0x45
#define SC_NUM6    0x4D
#define SC_NUM2    0x50
#define SC_F13     0x64
#define SC_LCTRL   0x1D

static const GUID KeyboardClass = {0x4d36e96b, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR FixtureIds[] = KBDACCESS_HARDWARE_ID L"\0";

/* SendInput skips the accessibility features, so keys come from a kbdclass port fixture */
static HANDLE g_Fixture = INVALID_HANDLE_VALUE;
static DWORD g_MouseKeysMode = MAXDWORD;
static ULONG g_NumLockTaps;

typedef union _ACCESS_SETTINGS
{
    STICKYKEYS Sticky;
    MOUSEKEYS Mouse;
    FILTERKEYS Filter;
    TOGGLEKEYS Toggle;
} ACCESS_SETTINGS;

typedef struct _FEATURE
{
    UINT Get;
    UINT Set;
    UINT cbSize;
} FEATURE;

static const FEATURE Sticky = { SPI_GETSTICKYKEYS, SPI_SETSTICKYKEYS, sizeof(STICKYKEYS) };
static const FEATURE Mouse = { SPI_GETMOUSEKEYS, SPI_SETMOUSEKEYS, sizeof(MOUSEKEYS) };
static const FEATURE Filter = { SPI_GETFILTERKEYS, SPI_SETFILTERKEYS, sizeof(FILTERKEYS) };
static const FEATURE Toggle = { SPI_GETTOGGLEKEYS, SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS) };

static DWORD *
Flags(ACCESS_SETTINGS *Settings)
{
    return &Settings->Sticky.dwFlags;
}

static BOOL
GetFeature(const FEATURE *Feature, ACCESS_SETTINGS *Settings)
{
    ZeroMemory(Settings, sizeof(*Settings));
    Settings->Sticky.cbSize = Feature->cbSize;
    return SystemParametersInfoW(Feature->Get, Feature->cbSize, Settings, 0);
}

static DWORD
GetFlags(const FEATURE *Feature)
{
    ACCESS_SETTINGS Settings;

    return GetFeature(Feature, &Settings) ? *Flags(&Settings) : 0;
}

static BOOL
SetFlags(const FEATURE *Feature, DWORD dwFlags)
{
    ACCESS_SETTINGS Settings;

    if (!GetFeature(Feature, &Settings))
        return FALSE;
    *Flags(&Settings) = dwFlags;
    return SystemParametersInfoW(Feature->Set, Feature->cbSize, &Settings, 0);
}

static BOOL
WaitFlags(const FEATURE *Feature, DWORD Mask, DWORD Expected, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    while ((GetFlags(Feature) & Mask) != Expected)
    {
        if (GetTickCount() - Start > Timeout)
            return FALSE;
        Sleep(10);
    }
    return TRUE;
}

static BOOL
SendKeys(const KBDACCESS_KEY *Keys, DWORD Count)
{
    DWORD Returned;

    return DeviceIoControl(g_Fixture, IOCTL_KBDACCESS_SEND, (PVOID)Keys, Count * sizeof(*Keys), NULL, 0, &Returned,
                           NULL);
}

static BOOL
Key(USHORT ScanCode, USHORT Flags)
{
    KBDACCESS_KEY Event = { ScanCode, Flags };

    if (ScanCode == SC_NUMLOCK && Flags == KEY_MAKE)
        g_NumLockTaps++;
    return SendKeys(&Event, 1);
}

static BOOL
Tap(USHORT ScanCode)
{
    BOOL Ok = Key(ScanCode, KEY_MAKE) && Key(ScanCode, KEY_BREAK);

    Sleep(100);
    return Ok;
}

static volatile LONG g_SawProbe;
static volatile LONG g_F13Downs;
static DWORD g_HookThreadId;

static LRESULT CALLBACK
ProbeHook(int Code, WPARAM wParam, LPARAM lParam)
{
    const KBDLLHOOKSTRUCT *Kb = (const KBDLLHOOKSTRUCT *)lParam;

    if (Code == HC_ACTION && Kb->vkCode == VK_F13 && !(Kb->flags & LLKHF_INJECTED))
    {
        InterlockedExchange(&g_SawProbe, 1);
        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)
            InterlockedIncrement(&g_F13Downs);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD WINAPI
HookThread(PVOID Param)
{
    HHOOK Hook;
    MSG Msg;

    UNREFERENCED_PARAMETER(Param);
    Hook = SetWindowsHookExW(WH_KEYBOARD_LL, ProbeHook, GetModuleHandleW(NULL), 0);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (Hook)
        UnhookWindowsHookEx(Hook);
    return 0;
}

static BOOL
WaitFixtureReady(void)
{
    DWORD Start = GetTickCount(), Connected = 0, Returned;

    while (g_Fixture == INVALID_HANDLE_VALUE && GetTickCount() - Start < 10000)
    {
        g_Fixture = CreateFileW(KBDACCESS_USER_PATH, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (g_Fixture == INVALID_HANDLE_VALUE)
            Sleep(50);
    }
    if (g_Fixture == INVALID_HANDLE_VALUE)
        return FALSE;

    while (GetTickCount() - Start < 10000)
    {
        if (DeviceIoControl(g_Fixture, IOCTL_KBDACCESS_CONNECTED, NULL, 0, &Connected, sizeof(Connected), &Returned,
                            NULL) && Connected)
        {
            break;
        }
        Sleep(50);
    }
    if (!Connected)
        return FALSE;

    while (!g_SawProbe && GetTickCount() - Start < 15000)
        Tap(SC_F13);
    return g_SawProbe != 0;
}

static BOOL
AddFixture(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PCWSTR InfPath)
{
    BOOL Success, Reboot = FALSE;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestKbdAccess", &KeyboardClass,
                                       L"Kmtest accessibility keyboard fixture", NULL, DICD_GENERATE_ID, Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_HARDWAREID, (const BYTE *)FixtureIds,
                                                sizeof(FixtureIds));
    ok(Success, "Setting the hardware ID failed: %lu\n", GetLastError());
    if (Success)
        Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, Device);
    ok(Success, "Registering the fixture devnode failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = UpdateDriverForPlugAndPlayDevicesW(NULL, FixtureIds, InfPath,
                                                 INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
    ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
    return TRUE;
}

static VOID
WriteInitialLeds(void)
{
    DWORD Leds = 0;
    HKEY Key;

    if (GetKeyState(VK_CAPITAL) & 1)
        Leds |= 4;
    if (GetKeyState(VK_NUMLOCK) & 1)
        Leds |= 2;
    if (GetKeyState(VK_SCROLL) & 1)
        Leds |= 1;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, KBDACCESS_SERVICE_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) ==
        ERROR_SUCCESS)
    {
        RegSetValueExW(Key, KBDACCESS_INITIAL_LEDS, 0, REG_DWORD, (const BYTE *)&Leds, sizeof(Leds));
        RegCloseKey(Key);
    }
}

static VOID
Baseline(void)
{
    SetFlags(&Sticky, SKF_AVAILABLE);
    SetFlags(&Mouse, MKF_AVAILABLE);
    SetFlags(&Filter, FKF_AVAILABLE);
    SetFlags(&Toggle, TKF_AVAILABLE);
}

static VOID
TestStickyLatchAndLock(void)
{
    Baseline();
    ok(SetFlags(&Sticky, SKF_AVAILABLE | SKF_STICKYKEYSON | SKF_TRISTATE), "Cannot turn StickyKeys on\n");

    Tap(SC_LSHIFT);
    ok(WaitFlags(&Sticky, SKF_LSHIFTLATCHED | SKF_LSHIFTLOCKED, SKF_LSHIFTLATCHED, 1000),
       "Left Shift pressed once is not latched (flags 0x%08lx)\n", GetFlags(&Sticky));
    Tap(SC_F13);
    ok(WaitFlags(&Sticky, SKF_LSHIFTLATCHED | SKF_LSHIFTLOCKED, 0, 1000),
       "The latch is not released by the next key (flags 0x%08lx)\n", GetFlags(&Sticky));

    Tap(SC_LSHIFT);
    Tap(SC_LSHIFT);
    ok(WaitFlags(&Sticky, SKF_LSHIFTLATCHED | SKF_LSHIFTLOCKED, SKF_LSHIFTLOCKED, 1000),
       "Left Shift pressed twice is not locked (flags 0x%08lx)\n", GetFlags(&Sticky));
    Tap(SC_F13);
    ok(WaitFlags(&Sticky, SKF_LSHIFTLOCKED, SKF_LSHIFTLOCKED, 300), "The lock does not survive another key\n");
    Tap(SC_LSHIFT);
    ok(WaitFlags(&Sticky, SKF_LSHIFTLATCHED | SKF_LSHIFTLOCKED, 0, 1000),
       "Left Shift pressed a third time does not unlock (flags 0x%08lx)\n", GetFlags(&Sticky));
}

static VOID
TestStickyHotkey(void)
{
    UINT i;

    Baseline();
    ok(SetFlags(&Sticky, SKF_AVAILABLE | SKF_HOTKEYACTIVE), "Cannot set up the StickyKeys shortcut\n");
    /* Another key restarts the count, so Shift presses of the previous test do not count */
    Tap(SC_F13);
    for (i = 0; i < 5; i++)
        Tap(SC_LSHIFT);
    ok(WaitFlags(&Sticky, SKF_STICKYKEYSON, SKF_STICKYKEYSON, 2000), "Shift pressed five times did not turn StickyKeys on\n");

    for (i = 0; i < 5; i++)
        Tap(SC_LSHIFT);
    ok(WaitFlags(&Sticky, SKF_STICKYKEYSON | SKF_LSHIFTLATCHED | SKF_LSHIFTLOCKED, 0, 2000),
       "Shift pressed five times did not turn StickyKeys off and release Shift (flags 0x%08lx)\n", GetFlags(&Sticky));

    for (i = 0; i < 4; i++)
        Tap(SC_LSHIFT);
    /* FIXME: Pins LiberNT's placeholder rules for what restarts the Shift count */
    Sleep(1600);
    Tap(SC_LSHIFT);
    Sleep(500);
    ok(!(GetFlags(&Sticky) & SKF_STICKYKEYSON), "Five Shift presses with a 1.6 s pause turned StickyKeys on\n");
    for (i = 0; i < 4; i++)
        Tap(SC_LSHIFT);
    ok(WaitFlags(&Sticky, SKF_STICKYKEYSON, SKF_STICKYKEYSON, 2000),
       "The press after the pause did not start a new count of five\n");
    SetFlags(&Sticky, SKF_AVAILABLE | SKF_HOTKEYACTIVE);

    for (i = 0; i < 4; i++)
        Tap(SC_LSHIFT);
    Tap(SC_F13);
    Tap(SC_LSHIFT);
    Sleep(500);
    ok(!(GetFlags(&Sticky) & SKF_STICKYKEYSON), "Five Shift presses around another key turned StickyKeys on\n");
    SetFlags(&Sticky, SKF_AVAILABLE | SKF_HOTKEYACTIVE);

    Tap(SC_F13);
    for (i = 0; i < 5; i++)
        Tap(i % 2 ? SC_RSHIFT : SC_LSHIFT);
    ok(WaitFlags(&Sticky, SKF_STICKYKEYSON, SKF_STICKYKEYSON, 2000),
       "Left and right Shift pressed five times in turn did not turn StickyKeys on\n");
    SetFlags(&Sticky, SKF_AVAILABLE | SKF_HOTKEYACTIVE);

    ok(SetFlags(&Sticky, SKF_AVAILABLE), "Cannot turn the shortcut off\n");
    for (i = 0; i < 5; i++)
        Tap(SC_LSHIFT);
    Sleep(500);
    ok(!(GetFlags(&Sticky) & SKF_STICKYKEYSON), "Shift pressed five times turned StickyKeys on without SKF_HOTKEYACTIVE\n");
}

static BOOL
WaitCursor(LONG X, LONG Y, BOOL bMoreX, BOOL bMoreY, DWORD Timeout)
{
    DWORD Start = GetTickCount();
    POINT Pt;

    do
    {
        GetCursorPos(&Pt);
        if ((bMoreX ? Pt.x > X : Pt.x == X) && (bMoreY ? Pt.y > Y : Pt.y == Y))
            return TRUE;
        Sleep(10);
    } while (GetTickCount() - Start < Timeout);
    return FALSE;
}

static VOID
TestMouseKeysMove(void)
{
    POINT Pt;
    DWORD Mode = 0;

    Baseline();
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2);
    Sleep(100);

    /* The global Num Lock state cannot be read reliably here: try both modes */
    ok(SetFlags(&Mouse, MKF_AVAILABLE | MKF_MOUSEKEYSON), "Cannot turn MouseKeys on\n");
    GetCursorPos(&Pt);
    Tap(SC_NUM6);
    if (!WaitCursor(Pt.x, Pt.y, TRUE, FALSE, 500))
    {
        Mode = MKF_REPLACENUMBERS;
        ok(SetFlags(&Mouse, MKF_AVAILABLE | MKF_MOUSEKEYSON | Mode), "Cannot set MKF_REPLACENUMBERS\n");
        GetCursorPos(&Pt);
        Tap(SC_NUM6);
        ok(WaitCursor(Pt.x, Pt.y, TRUE, FALSE, 1000), "Keypad 6 did not move the pointer right in either Num Lock mode\n");
    }
    ok(GetFlags(&Mouse) & MKF_MOUSEMODE, "MKF_MOUSEMODE is not reported while the keypad moves the pointer\n");

    GetCursorPos(&Pt);
    Tap(SC_NUM2);
    ok(WaitCursor(Pt.x, Pt.y, FALSE, TRUE, 1000), "Keypad 2 did not move the pointer down\n");
    if (GetFlags(&Mouse) & MKF_MOUSEMODE)
        g_MouseKeysMode = Mode;

    ok(SetFlags(&Mouse, MKF_AVAILABLE | MKF_MOUSEKEYSON | (Mode ^ MKF_REPLACENUMBERS)), "Cannot switch modes\n");
    GetCursorPos(&Pt);
    Tap(SC_NUM6);
    Sleep(300);
    ok(WaitCursor(Pt.x, Pt.y, FALSE, FALSE, 0), "Keypad 6 moved the pointer in the digit mode\n");

    SetFlags(&Mouse, MKF_AVAILABLE);
}

#define TYPEMATIC_DELAY_MS 250

static LONG
HoldRight(DWORD HoldMs, DWORD RateMs, USHORT Modifier, LONG *AtSecond, UINT Seconds)
{
    DWORD Start, Elapsed, NextRepeat;
    POINT Start0, Pt;
    UINT Sampled = 0;

    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 8, GetSystemMetrics(SM_CYSCREEN) / 2);
    Sleep(100);
    GetCursorPos(&Start0);

    if (Modifier)
        Key(Modifier, KEY_MAKE);
    Key(SC_NUM6, KEY_MAKE);
    Start = GetTickCount();
    NextRepeat = TYPEMATIC_DELAY_MS;
    while ((Elapsed = GetTickCount() - Start) < HoldMs)
    {
        if (Elapsed >= NextRepeat)
        {
            Key(SC_NUM6, KEY_MAKE);
            NextRepeat += RateMs;
        }
        if (Sampled < Seconds && Elapsed >= (Sampled + 1) * 1000)
        {
            GetCursorPos(&Pt);
            AtSecond[Sampled++] = Pt.x - Start0.x;
        }
        Sleep(5);
    }
    Key(SC_NUM6, KEY_BREAK);
    if (Modifier)
        Key(Modifier, KEY_BREAK);
    Sleep(100);
    GetCursorPos(&Pt);
    return Pt.x - Start0.x;
}

static BOOL
SetMouseKeys(DWORD dwFlags, DWORD MaxSpeed, DWORD TimeToMaxSpeed)
{
    ACCESS_SETTINGS Settings;

    if (!GetFeature(&Mouse, &Settings))
        return FALSE;
    Settings.Mouse.dwFlags = dwFlags;
    Settings.Mouse.iMaxSpeed = MaxSpeed;
    Settings.Mouse.iTimeToMaxSpeed = TimeToMaxSpeed;
    return SystemParametersInfoW(SPI_SETMOUSEKEYS, sizeof(MOUSEKEYS), &Settings, 0);
}

static VOID
TestMouseKeysAcceleration(void)
{
    LONG At[3] = { 0 }, Fast, Slow, Low, High, Plain, Ctrl, Shift;
    DWORD Base;
    POINT Before, After;

    if (g_MouseKeysMode == MAXDWORD)
    {
        skip(FALSE, "The keypad did not move the pointer; no acceleration test\n");
        return;
    }
    Baseline();
    Base = MKF_AVAILABLE | MKF_MOUSEKEYSON | g_MouseKeysMode;

    ok(SetMouseKeys(Base, 200, 2000), "Cannot set up MouseKeys\n");
    HoldRight(3000, 33, 0, At, 3);
    trace("Held 3 s: %ld, %ld, %ld pixels after 1, 2, 3 s\n", At[0], At[1], At[2]);
    ok(At[0] > 0, "The pointer did not move during the first second\n");
    ok(At[1] - At[0] > At[0], "The pointer did not speed up: %ld pixels in the first second, %ld in the second\n",
       At[0], At[1] - At[0]);

    /* FIXME: Assumes Windows 11 drives MouseKeys motion from a timer; unverified */
    Fast = HoldRight(2000, 33, 0, At, 0);
    Slow = HoldRight(2000, 500, 0, At, 0);
    trace("Held 2 s: %ld pixels with repeats every 33 ms, %ld with repeats every 500 ms\n", Fast, Slow);
    ok(Slow * 4 >= Fast * 3 && Fast * 4 >= Slow * 3,
       "The distance depends on the keyboard repeat rate: %ld pixels at 33 ms, %ld at 500 ms\n", Fast, Slow);

    ok(SetMouseKeys(Base, 100, 1000), "Cannot set the maximum speed\n");
    Low = HoldRight(2500, 33, 0, At, 0);
    ok(SetMouseKeys(Base, 300, 1000), "Cannot set the maximum speed\n");
    High = HoldRight(2500, 33, 0, At, 0);
    trace("Held 2.5 s: %ld pixels at iMaxSpeed 100, %ld at 300\n", Low, High);
    ok(High * 2 > Low * 3, "iMaxSpeed 300 went %ld pixels, not clearly more than %ld at 100\n", High, Low);

    ok(SetMouseKeys(Base | MKF_MODIFIERS, 150, 1000), "Cannot turn MKF_MODIFIERS on\n");
    Plain = HoldRight(1500, 33, 0, At, 0);
    Ctrl = HoldRight(1500, 33, SC_LCTRL, At, 0);
    Shift = HoldRight(1500, 33, SC_LSHIFT, At, 0);
    trace("Held 1.5 s: %ld pixels plain, %ld with Ctrl, %ld with Shift\n", Plain, Ctrl, Shift);
    ok(Ctrl > Plain, "Ctrl did not speed the pointer up (%ld pixels against %ld)\n", Ctrl, Plain);
    ok(Shift < Plain, "Shift did not slow the pointer down (%ld pixels against %ld)\n", Shift, Plain);

    GetCursorPos(&Before);
    Sleep(300);
    GetCursorPos(&After);
    ok(Before.x == After.x && Before.y == After.y, "The pointer kept moving after the key was released\n");

    SetFlags(&Mouse, MKF_AVAILABLE);
}

static VOID
MouseHotkey(void)
{
    Key(SC_LALT, KEY_MAKE);
    Key(SC_LSHIFT, KEY_MAKE);
    Key(SC_NUMLOCK, KEY_MAKE);
    Key(SC_NUMLOCK, KEY_BREAK);
    Key(SC_LSHIFT, KEY_BREAK);
    Key(SC_LALT, KEY_BREAK);
    Sleep(100);
}

static VOID
TestMouseKeysHotkey(void)
{
    Baseline();
    ok(SetFlags(&Mouse, MKF_AVAILABLE | MKF_HOTKEYACTIVE), "Cannot set up the MouseKeys shortcut\n");
    MouseHotkey();
    ok(WaitFlags(&Mouse, MKF_MOUSEKEYSON, MKF_MOUSEKEYSON, 2000),
       "Left Alt+Left Shift+Num Lock did not turn MouseKeys on\n");
    MouseHotkey();
    ok(WaitFlags(&Mouse, MKF_MOUSEKEYSON, 0, 2000), "Left Alt+Left Shift+Num Lock did not turn MouseKeys off\n");
}

static VOID
Hold(USHORT ScanCode, DWORD HoldMs)
{
    Key(ScanCode, KEY_MAKE);
    Sleep(HoldMs);
    Key(ScanCode, KEY_BREAK);
    Sleep(100);
}

static VOID
TestFilterKeysHotkey(void)
{
    Baseline();
    ok(SetFlags(&Filter, FKF_AVAILABLE | FKF_HOTKEYACTIVE), "Cannot set up the FilterKeys shortcut\n");

    Hold(SC_RSHIFT, 3000);
    ok(!(GetFlags(&Filter) & FKF_FILTERKEYSON), "Right Shift held for three seconds turned FilterKeys on\n");

    Hold(SC_RSHIFT, 8500);
    ok(WaitFlags(&Filter, FKF_FILTERKEYSON, FKF_FILTERKEYSON, 1000),
       "Right Shift held for eight seconds did not turn FilterKeys on\n");

    SetFlags(&Filter, FKF_AVAILABLE);
}

static VOID
HoldWithRepeats(USHORT ScanCode, DWORD HoldMs, DWORD RateMs)
{
    DWORD Start, Elapsed, NextRepeat = TYPEMATIC_DELAY_MS;

    Key(ScanCode, KEY_MAKE);
    Start = GetTickCount();
    while ((Elapsed = GetTickCount() - Start) < HoldMs)
    {
        if (Elapsed >= NextRepeat)
        {
            Key(ScanCode, KEY_MAKE);
            NextRepeat += RateMs;
        }
        Sleep(5);
    }
    Key(ScanCode, KEY_BREAK);
    Sleep(300);
}

static BOOL
SetFilterKeys(DWORD dwFlags, DWORD Wait, DWORD Delay, DWORD Repeat, DWORD Bounce)
{
    ACCESS_SETTINGS Settings;

    if (!GetFeature(&Filter, &Settings))
        return FALSE;
    Settings.Filter.dwFlags = dwFlags;
    Settings.Filter.iWaitMSec = Wait;
    Settings.Filter.iDelayMSec = Delay;
    Settings.Filter.iRepeatMSec = Repeat;
    Settings.Filter.iBounceMSec = Bounce;
    return SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &Settings, 0);
}

static VOID
TestRepeatKeys(void)
{
    LONG NoKeyboardRepeats, FastKeyboardRepeats;

    Baseline();
    /* FIXME: Assumes Windows 11 generates Repeat Keys repeats; unverified */
    ok(SetFilterKeys(FKF_AVAILABLE | FKF_FILTERKEYSON, 300, 300, 200, 0), "Cannot set up Repeat Keys\n");

    InterlockedExchange(&g_F13Downs, 0);
    Hold(SC_F13, 1500);
    Sleep(200);
    NoKeyboardRepeats = InterlockedCompareExchange(&g_F13Downs, 0, 0);

    InterlockedExchange(&g_F13Downs, 0);
    HoldWithRepeats(SC_F13, 1500, 33);
    FastKeyboardRepeats = InterlockedCompareExchange(&g_F13Downs, 0, 0);

    trace("Held 1.5 s: %ld key downs with no keyboard repeats, %ld with repeats every 33 ms\n",
          NoKeyboardRepeats, FastKeyboardRepeats);
    ok(NoKeyboardRepeats >= 4 && NoKeyboardRepeats <= 8,
       "Expected about 6 key downs without keyboard repeats, got %ld\n", NoKeyboardRepeats);
    ok(FastKeyboardRepeats >= 4 && FastKeyboardRepeats <= 8,
       "Expected about 6 key downs with fast keyboard repeats, got %ld\n", FastKeyboardRepeats);

    /* FIXME: Pins LiberNT's placeholder for zero repeat values */
    ok(SetFilterKeys(FKF_AVAILABLE | FKF_FILTERKEYSON, 300, 0, 0, 0), "Cannot set No repeat\n");
    InterlockedExchange(&g_F13Downs, 0);
    HoldWithRepeats(SC_F13, 1500, 33);
    ok(InterlockedCompareExchange(&g_F13Downs, 0, 0) == 1, "No repeat let %ld key downs through, expected 1\n",
       InterlockedCompareExchange(&g_F13Downs, 0, 0));

    SetFlags(&Filter, FKF_AVAILABLE);
}

static VOID
TestToggleKeysHotkey(void)
{
    Baseline();
    ok(SetFlags(&Toggle, TKF_AVAILABLE | TKF_HOTKEYACTIVE), "Cannot set up the ToggleKeys shortcut\n");

    Hold(SC_NUMLOCK, 3000);
    ok(!(GetFlags(&Toggle) & TKF_TOGGLEKEYSON), "Num Lock held for three seconds turned ToggleKeys on\n");

    Hold(SC_NUMLOCK, 8500);
    ok(WaitFlags(&Toggle, TKF_TOGGLEKEYSON, TKF_TOGGLEKEYSON, 1000),
       "Num Lock held for eight seconds did not turn ToggleKeys on\n");
    SetFlags(&Toggle, TKF_AVAILABLE);
}

START_TEST(KbdAccess)
{
    ACCESS_SETTINGS Saved[4];
    const FEATURE *Features[4] = { &Sticky, &Mouse, &Filter, &Toggle };
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    HDEVINFO Devices;
    WCHAR InfPath[MAX_PATH];
    PWSTR Filename;
    HANDLE Hook;
    BOOL Registered = FALSE;
    DWORD Length;
    UINT i;

    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    Filename = (Length && Length < RTL_NUMBER_OF(InfPath)) ? wcsrchr(InfPath, L'\\') : NULL;
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_kbdaccess.inf") > RTL_NUMBER_OF(InfPath))
    {
        skip(FALSE, "Cannot build the fixture INF path\n");
        return;
    }
    wcscpy(Filename + 1, L"kmtest_kbdaccess.inf");

    for (i = 0; i < 4; i++)
    {
        if (!GetFeature(Features[i], &Saved[i]))
        {
            skip(FALSE, "Cannot read the accessibility settings\n");
            return;
        }
    }

    Hook = CreateThread(NULL, 0, HookThread, NULL, 0, &g_HookThreadId);
    WriteInitialLeds();

    Devices = SetupDiCreateDeviceInfoList(&KeyboardClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        goto Restore;
    Registered = AddFixture(Devices, &Device, InfPath);
    if (Registered && WaitFixtureReady())
    {
        TestStickyLatchAndLock();
        TestStickyHotkey();
        TestMouseKeysMove();
        TestMouseKeysAcceleration();
        TestMouseKeysHotkey();
        TestFilterKeysHotkey();
        TestRepeatKeys();
        TestToggleKeysHotkey();

        Baseline();
        if (g_NumLockTaps & 1)
            Tap(SC_NUMLOCK);
    }
    else if (Registered)
    {
        ok(FALSE, "The fixture keyboard did not reach win32k\n");
    }

    if (g_Fixture != INVALID_HANDLE_VALUE)
        CloseHandle(g_Fixture);
    g_Fixture = INVALID_HANDLE_VALUE;
    if (Registered)
        ok(SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device), "Removing the fixture failed: %lu\n", GetLastError());
    SetupDiDestroyDeviceInfoList(Devices);

Restore:
    for (i = 0; i < 4; i++)
    {
        ok(SystemParametersInfoW(Features[i]->Set, Features[i]->cbSize, &Saved[i], SPIF_UPDATEINIFILE | SPIF_SENDCHANGE),
           "Cannot restore setting %u\n", i);
    }
    if (Hook)
    {
        PostThreadMessageW(g_HookThreadId, WM_QUIT, 0, 0);
        WaitForSingleObject(Hook, 5000);
        CloseHandle(Hook);
    }
}
