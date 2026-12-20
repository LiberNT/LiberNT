/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power modes are overlays on the active plan, reported as the effective power mode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>
#include <powersetting.h>

typedef DWORD (WINAPI *PGET_OVERLAY)(GUID *Overlay);
typedef DWORD (WINAPI *PSET_OVERLAY)(GUID Overlay);

static const GUID OverlayNone = {0};
static const GUID OverlayEfficiency = {0x961cc777, 0x2547, 0x4f9d, {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a}};
static const GUID OverlayPerformance = {0xded574b5, 0x45a0, 0x4f42, {0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38}};
static const GUID OverlayDeprecated = {0x3af9b8d9, 0x7c97, 0x431d, {0xad, 0x78, 0x34, 0xa8, 0xbf, 0xea, 0x43, 0x9f}};
static const GUID OverlayUnknown = {0x12345678, 1, 2, {3, 4, 5, 6, 7, 8, 9, 10}};
static const GUID Balanced = {0x381b4222, 0xf694, 0x41f0, {0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e}};

static HANDLE ModeEvent;
static volatile LONG LastMode = -1;

static VOID CALLBACK ModeChanged(EFFECTIVE_POWER_MODE Mode, VOID *Context)
{
    UNREFERENCED_PARAMETER(Context);
    InterlockedExchange(&LastMode, (LONG)Mode);
    SetEvent(ModeEvent);
}

/* Waits up to a second for the effective power mode to read the expected value */
static LONG WaitMode(LONG Expected)
{
    DWORD Start = GetTickCount();

    while ((LastMode != Expected) && (GetTickCount() - Start < 1000))
        WaitForSingleObject(ModeEvent, 50);
    return LastMode;
}

static BOOL ReadOverlayValue(BOOL Ac, WCHAR *Buffer, DWORD Size)
{
    HKEY Key;
    DWORD Type, Bytes = Size;
    LONG Error;

    Buffer[0] = UNICODE_NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Power\\User\\PowerSchemes", 0, KEY_READ, &Key))
        return FALSE;
    Error = RegQueryValueExW(Key, Ac ? L"ActiveOverlayAcPowerScheme" : L"ActiveOverlayDcPowerScheme", NULL, &Type,
                             (BYTE *)Buffer, &Bytes);
    RegCloseKey(Key);
    return (Error == ERROR_SUCCESS) && (Type == REG_SZ);
}

static void CheckOverlay(PSET_OVERLAY Set, PGET_OVERLAY Actual, PGET_OVERLAY Effective, const GUID *Overlay,
                         LONG Mode, PCWSTR Stored)
{
    WCHAR Value[64];
    GUID Read;

    ok_long(Set(*Overlay), ERROR_SUCCESS);
    memset(&Read, 0xcc, sizeof(Read));
    ok_long(Actual(&Read), ERROR_SUCCESS);
    ok(IsEqualGUID(&Read, Overlay), "The actual overlay is %s, expected %s\n", wine_dbgstr_guid(&Read), wine_dbgstr_guid(Overlay));
    memset(&Read, 0xcc, sizeof(Read));
    ok_long(Effective(&Read), ERROR_SUCCESS);
    ok(IsEqualGUID(&Read, Overlay), "The effective overlay is %s, expected %s\n", wine_dbgstr_guid(&Read), wine_dbgstr_guid(Overlay));
    ok_long(WaitMode(Mode), Mode);
    ok(ReadOverlayValue(TRUE, Value, sizeof(Value)), "No ActiveOverlayAcPowerScheme value\n");
    ok(!_wcsicmp(Value, Stored), "ActiveOverlayAcPowerScheme is %ls, expected %ls\n", Value, Stored);
}

START_TEST(PowerOverlay)
{
    HMODULE Prof = GetModuleHandleW(L"powrprof.dll");
    PGET_OVERLAY Actual = (PGET_OVERLAY)GetProcAddress(Prof, "PowerGetActualOverlayScheme");
    PGET_OVERLAY Effective = (PGET_OVERLAY)GetProcAddress(Prof, "PowerGetEffectiveOverlayScheme");
    PSET_OVERLAY Set = (PSET_OVERLAY)GetProcAddress(Prof, "PowerSetActiveOverlayScheme");
    SYSTEM_POWER_STATUS Status;
    GUID *Scheme = NULL, Original, Read;
    void *Handle = NULL;

    ok(Actual && Effective && Set, "Overlay exports are missing\n");
    if (!Actual || !Effective || !Set)
        return;
    if (!GetSystemPowerStatus(&Status) || (Status.ACLineStatus != AC_LINE_ONLINE))
    {
        skip("Not on AC power\n");
        return;
    }
    if ((PowerGetActiveScheme(NULL, &Scheme) != ERROR_SUCCESS) || !IsEqualGUID(Scheme, &Balanced))
    {
        skip("The active plan is not Balanced\n");
        LocalFree(Scheme);
        return;
    }
    LocalFree(Scheme);

    ok_long(Actual(NULL), ERROR_INVALID_PARAMETER);
    ok_long(Effective(NULL), ERROR_INVALID_PARAMETER);
    ok_long(Actual(&Original), ERROR_SUCCESS);

    ModeEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok_hex(PowerRegisterForEffectivePowerModeNotifications(EFFECTIVE_POWER_MODE_V2, ModeChanged, NULL, &Handle), S_OK);

    CheckOverlay(Set, Actual, Effective, &OverlayNone, EffectivePowerModeBalanced, L"00000000-0000-0000-0000-000000000000");
    CheckOverlay(Set, Actual, Effective, &OverlayPerformance, EffectivePowerModeMaxPerformance, L"ded574b5-45a0-4f42-8737-46345c09c238");
    CheckOverlay(Set, Actual, Effective, &OverlayEfficiency, EffectivePowerModeBetterBattery, L"961cc777-2547-4f9d-8174-7d86181b8a7a");
    CheckOverlay(Set, Actual, Effective, &OverlayNone, EffectivePowerModeBalanced, L"00000000-0000-0000-0000-000000000000");

    ok_long(Set(OverlayUnknown), ERROR_INVALID_PARAMETER);
    ok_long(Actual(&Read), ERROR_SUCCESS);
    ok(IsEqualGUID(&Read, &OverlayNone), "An unknown overlay replaced %s\n", wine_dbgstr_guid(&Read));

    CheckOverlay(Set, Actual, Effective, &OverlayDeprecated, EffectivePowerModeHighPerformance, L"3af9b8d9-7c97-431d-ad78-34a8bfea439f");

    ok_long(Set(Original), ERROR_SUCCESS);
    if (Handle)
        PowerUnregisterFromEffectivePowerModeNotifications(Handle);
    CloseHandle(ModeEvent);
}
