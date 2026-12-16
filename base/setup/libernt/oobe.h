/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot setup declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

typedef struct _OOBE_APP
{
    WCHAR Name[128];
    WCHAR Url[512];
    WCHAR File[MAX_PATH];
    WCHAR Arguments[256];
    WCHAR Extract[64];
    WCHAR Package[64];
    WCHAR WindowsLicense[64];
    WCHAR Signer[128];
    WCHAR Sha256[65];
    ULONG SpaceMb;
    BOOL Msi;
    BOOL Present;
    BOOL Unattended;
    BOOL Selected;
    BOOL SoftwareGraphics;
    DWORD Result;
    ULONG LanguageCount;
    LANGID Languages[8];
} OOBE_APP, *POOBE_APP;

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
IsSoftwareGraphicsCleared(
    _In_reads_(Count) const OOBE_APP* Apps,
    _In_ ULONG Count);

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

BOOL
WaitForInternet(VOID);

#define PM_COMPONENT_CHANGED (WM_APP + 4)
#define PM_COMPONENT_LICENSE (WM_APP + 5)

typedef struct _OOBE_LICENSE
{
    PCWSTR Name;
    PCWSTR Folder;
    PCWSTR File;
    BOOL Accepted;
} OOBE_LICENSE, *POOBE_LICENSE;

BOOL
FindLicenseTerms(
    _In_ PCWSTR Folder,
    _In_ PCWSTR File,
    _In_ LANGID LangId,
    _Out_writes_(cchPath) PWSTR Path,
    _In_ SIZE_T cchPath);

VOID
AskLicense(
    _In_ HWND hwndOwner,
    _Inout_ POOBE_LICENSE License);

/* Downloads the chosen components in list order and installs each one as soon as it is downloaded. */
DWORD
InstallOobeApps(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ BOOL UnattendedOnly,
    _In_opt_ HWND Notify);

VOID
OobeResultText(
    _In_ DWORD Result,
    _Out_writes_(cchMessage) PWSTR Message,
    _In_ SIZE_T cchMessage,
    _Out_writes_(cchCode) PWSTR Code,
    _In_ SIZE_T cchCode);

extern POOBE_APP OobeApps;
extern ULONG OobeAppCount;
