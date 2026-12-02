/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     First-boot components: detection and confirmation of an installation
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <windows.h>

#include "oobe.h"

static BOOL
CheckRegInstalledView(
    _In_ PCWSTR SubKey,
    _In_ REGSAM WowFlags)
{
    HKEY hKey;
    DWORD Installed = 0, Type = 0, Size = sizeof(Installed);
    LONG Error;
    BOOL Present;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SubKey, 0, KEY_READ | WowFlags, &hKey) != ERROR_SUCCESS)
        return FALSE;

    Error = RegQueryValueExW(hKey, L"Installed", NULL, &Type, (LPBYTE)&Installed, &Size);
    if (Error == ERROR_SUCCESS && Type == REG_DWORD)
        Present = (Installed != 0);
    else
        Present = (Error == ERROR_FILE_NOT_FOUND);
    RegCloseKey(hKey);
    return Present;
}

BOOL
HasOobeAppDetection(
    _In_ const OOBE_APP* App)
{
    return App->Detect[0] != UNICODE_NULL || App->DetectReg[0] != UNICODE_NULL;
}

BOOL
IsOobeAppDetected(
    _In_ const OOBE_APP* App)
{
    if (App->Detect[0])
        return GetFileAttributesW(App->Detect) != INVALID_FILE_ATTRIBUTES;
    if (App->DetectReg[0])
        return CheckRegInstalledView(App->DetectReg, KEY_WOW64_64KEY) ||
               CheckRegInstalledView(App->DetectReg, KEY_WOW64_32KEY);
    return FALSE;
}

BOOL
IsOobeInstallSuccess(
    _In_ DWORD Code)
{
    return Code == ERROR_SUCCESS ||
           Code == ERROR_SUCCESS_REBOOT_REQUIRED ||
           Code == ERROR_SUCCESS_REBOOT_INITIATED ||
           Code == ERROR_PRODUCT_VERSION;
}

DWORD
ConfirmOobeInstall(
    _In_ const OOBE_APP* App,
    _In_ DWORD Code)
{
    if (!IsOobeInstallSuccess(Code))
        return Code;

    /* A restart may still have to put the detected files in place */
    if (Code == ERROR_SUCCESS_REBOOT_REQUIRED || Code == ERROR_SUCCESS_REBOOT_INITIATED)
        return ERROR_SUCCESS;

    if (HasOobeAppDetection(App) && !IsOobeAppDetected(App))
        return ERROR_INSTALL_FAILURE;

    return ERROR_SUCCESS;
}
