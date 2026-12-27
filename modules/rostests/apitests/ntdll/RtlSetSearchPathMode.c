/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise the native process search mode and its Win32 wrapper
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *SET_MODE)(ULONG);

START_TEST(RtlSetSearchPathMode)
{
    const ULONG Enable = BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE;
    const ULONG Disable = BASE_SEARCH_PATH_DISABLE_SAFE_SEARCHMODE;
    const ULONG Permanent = BASE_SEARCH_PATH_PERMANENT;
    SET_MODE SetMode = (SET_MODE)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlSetSearchPathMode");

    ok(SetMode != NULL, "RtlSetSearchPathMode is missing\n");
    if (!SetMode)
        return;

    ok_hex(SetMode(0), STATUS_INVALID_PARAMETER);
    ok_hex(SetMode(Enable | Disable), STATUS_INVALID_PARAMETER);
    ok_hex(SetMode(Disable | Permanent), STATUS_INVALID_PARAMETER);
    ok_hex(SetMode(Permanent), STATUS_INVALID_PARAMETER);
    ok_hex(SetMode(Enable | 0x80), STATUS_INVALID_PARAMETER);
    ok_hex(SetMode(Enable), STATUS_SUCCESS);
    ok_hex(SetMode(Disable), STATUS_SUCCESS);
    ok_hex(SetMode(Enable | Permanent), STATUS_SUCCESS);
    SetLastError(0xdeadbeef);
    ok(!SetSearchPathMode(Disable), "Win32 disabled permanent safe mode\n");
    ok_hex(GetLastError(), ERROR_ACCESS_DENIED);
    ok_hex(SetMode(Disable), STATUS_ACCESS_DENIED);
    ok_hex(SetMode(Enable), STATUS_ACCESS_DENIED);
    ok_hex(SetMode(Enable | Permanent), STATUS_SUCCESS);
}
