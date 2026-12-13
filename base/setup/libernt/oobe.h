/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot setup declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

typedef struct _OOBE_APP
{
    WCHAR Section[128];
    WCHAR Name[128];
    WCHAR Url[512];
    WCHAR File[MAX_PATH];
    WCHAR Arguments[256];
    WCHAR Extract[64];
    WCHAR Package[64];
    WCHAR Signer[128];
    WCHAR Sha256[65];
    WCHAR Detect[MAX_PATH];
    WCHAR DetectReg[MAX_PATH];
    WCHAR DetectRegValue[64];
    ULONG SpaceMb;
    BOOL Msi;
    BOOL Present;
    BOOL Unattended;
    BOOL Selected;
    DWORD Result;
    ULONG LanguageCount;
    LANGID Languages[8];
} OOBE_APP, *POOBE_APP;

#define COMPONENT_PAGE_APPS     0
#define COMPONENT_PAGE_PROCESS  1
#define COMPONENT_PAGE_HISTORY  2

typedef struct _OOBE_PROGRESS
{
    HWND hwndActivity;
    HWND hwndItem;
    HWND hwndProgress;
} OOBE_PROGRESS, *POOBE_PROGRESS;

ULONG
LoadOobeApps(
    _Out_ POOBE_APP* Apps,
    _In_ BOOL IncludePresent);

VOID
SelectOobeAppsForLanguage(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ LANGID LangId);

BOOL
HasOobeAppDetection(
    _In_ const OOBE_APP* App);

BOOL
IsOobeAppDetected(
    _In_ const OOBE_APP* App);

BOOL
IsOobeInstallSuccess(
    _In_ DWORD Code);

DWORD
ConfirmOobeInstall(
    _In_ const OOBE_APP* App,
    _In_ DWORD Code);

BOOL
GetSystemDriveSpace(
    _Out_opt_ PULONGLONG TotalMb,
    _Out_ PULONGLONG FreeMb);

INT_PTR
CALLBACK
AppsPageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam);

INT_PTR
CALLBACK
AppsHistoryPageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam);

BOOL
WaitForInternet(VOID);

#define PM_COMPONENT_CHANGED (WM_APP + 4)

/* Downloads the chosen components in list order and installs each one as soon as it is downloaded. */
DWORD
InstallOobeApps(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ BOOL UnattendedOnly,
    _In_opt_ HWND Notify);

VOID
CancelOobeApps(VOID);

BOOL
IsOobeAppsCancelled(VOID);

VOID
FormatOobeResultText(
    _In_ DWORD Result,
    _In_opt_ PCWSTR FallbackMessage,
    _Out_writes_(cchMessage) PWSTR Message,
    _In_ SIZE_T cchMessage,
    _Out_writes_(cchCode) PWSTR Code,
    _In_ SIZE_T cchCode);

ULONG
FormatOobeFailedApps(
    _In_reads_opt_(AppCount) const OOBE_APP* Apps,
    _In_ ULONG AppCount,
    _In_ PCWSTR LineFormat,
    _In_opt_ PCWSTR FallbackMessage,
    _In_ PCWSTR Separator,
    _Out_writes_(cchText) PWSTR Text,
    _In_ SIZE_T cchText);

VOID
OobeResultText(
    _In_ DWORD Result,
    _Out_writes_(cchMessage) PWSTR Message,
    _In_ SIZE_T cchMessage,
    _Out_writes_(cchCode) PWSTR Code,
    _In_ SIZE_T cchCode);

extern POOBE_APP OobeApps;
extern ULONG OobeAppCount;
extern BOOL ShowAppsHistory;
