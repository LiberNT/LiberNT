/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     First-boot components: detection and confirmation of an installation
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <windows.h>
#include <strsafe.h>

#include "oobe.h"

static BOOL
CheckRegInstalledView(
    _In_ PCWSTR SubKey,
    _In_opt_ PCWSTR ValueName,
    _In_ REGSAM WowFlags)
{
    HKEY hKey;
    DWORD Installed = 0, Type = 0, Size = sizeof(Installed);
    LONG Error;
    BOOL Present;
    BOOL ExplicitValue = (ValueName != NULL && ValueName[0] != UNICODE_NULL);

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SubKey, 0, KEY_READ | WowFlags, &hKey) != ERROR_SUCCESS)
        return FALSE;

    Error = RegQueryValueExW(hKey, ExplicitValue ? ValueName : L"Installed", NULL, &Type, (LPBYTE)&Installed, &Size);
    if (Error == ERROR_SUCCESS && Type == REG_DWORD)
        Present = (Installed != 0);
    else
        Present = (!ExplicitValue && Error == ERROR_FILE_NOT_FOUND);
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
        return CheckRegInstalledView(App->DetectReg, App->DetectRegValue, KEY_WOW64_64KEY) ||
               CheckRegInstalledView(App->DetectReg, App->DetectRegValue, KEY_WOW64_32KEY);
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

VOID
FormatOobeResultText(
    _In_ DWORD Result,
    _In_opt_ PCWSTR FallbackMessage,
    _Out_writes_(cchMessage) PWSTR Message,
    _In_ SIZE_T cchMessage,
    _Out_writes_(cchCode) PWSTR Code,
    _In_ SIZE_T cchCode)
{
    DWORD Flags = FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK;
    SIZE_T Length;

    if (cchMessage == 0 || cchCode == 0)
        return;

    Message[0] = UNICODE_NULL;
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | Flags, NULL, Result, 0,
                        Message, (DWORD)cchMessage, NULL))
    {
        HMODULE hNtDll = GetModuleHandleW(L"ntdll.dll");

        if ((!hNtDll ||
             !FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | Flags, hNtDll, Result, 0,
                             Message, (DWORD)cchMessage, NULL)) &&
            FallbackMessage)
        {
            StringCchCopyW(Message, cchMessage, FallbackMessage);
        }
    }
    Length = wcslen(Message);
    while (Length && (Message[Length - 1] == L' ' || Message[Length - 1] == L'\r' || Message[Length - 1] == L'\n'))
        Message[--Length] = UNICODE_NULL;
    if (Result & 0x80000000)
        StringCchPrintfW(Code, cchCode, L"0x%08lx", Result);
    else
        StringCchPrintfW(Code, cchCode, L"%lu", Result);
}

ULONG
FormatOobeFailedApps(
    _In_reads_opt_(AppCount) const OOBE_APP* Apps,
    _In_ ULONG AppCount,
    _In_ PCWSTR LineFormat,
    _In_opt_ PCWSTR FallbackMessage,
    _In_ PCWSTR Separator,
    _Out_writes_(cchText) PWSTR Text,
    _In_ SIZE_T cchText)
{
    WCHAR Message[256];
    WCHAR Code[16];
    WCHAR Line[512];
    ULONG Index;
    ULONG FailedCount = 0;

    if (cchText == 0)
        return 0;

    Text[0] = UNICODE_NULL;
    if (!Apps || !LineFormat || !Separator)
        return 0;

    for (Index = 0; Index < AppCount; Index++)
    {
        if (!Apps[Index].Selected || Apps[Index].Result == ERROR_SUCCESS)
            continue;

        FormatOobeResultText(Apps[Index].Result, FallbackMessage,
                             Message, ARRAYSIZE(Message),
                             Code, ARRAYSIZE(Code));
        StringCchPrintfW(Line, ARRAYSIZE(Line), LineFormat, Apps[Index].Name, Message, Code);
        if (FailedCount > 0)
            StringCchCatW(Text, cchText, Separator);
        StringCchCatW(Text, cchText, Line);
        FailedCount++;
    }

    return FailedCount;
}
