/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot setup declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

typedef struct _OOBE_APP
{
    WCHAR Section[64];
    WCHAR ReplacedBy[64];
    WCHAR Requires[64];
    WCHAR Name[128];
    WCHAR Url[512];
    WCHAR File[MAX_PATH];
    WCHAR Arguments[256];
    WCHAR Extract[64];
    WCHAR Package[64];
    WCHAR WindowsLicense[64];
    WCHAR Terms[64];
    WCHAR Contracts[32];
    WCHAR Signer[128];
    WCHAR Sha256[65];
    ULONG SpaceMb;
    BOOL Msi;
    BOOL Present;
    BOOL Unattended;
    BOOL Selected;
    BOOL SelectionChanged;
    BOOL TermsAccepted;
    ULONG LanguageCount;
    LANGID Languages[8];
    BOOL SoftwareGraphics;
    BOOL RestartRequired;
    DWORD Result;
    ULONG RemoveCount;
    WCHAR Removes[2][39];
    BOOL ProductsRemoved;
    struct _OOBE_APP* Substitute;
} OOBE_APP, *POOBE_APP;

typedef struct _OOBE_PROGRESS
{
    HWND hwndActivity;
    HWND hwndItem;
    HWND hwndProgress;
} OOBE_PROGRESS, *POOBE_PROGRESS;

typedef struct _OOBE_INPUT_PLAN
{
    WCHAR PrimaryProfile[96];
    WCHAR SecondaryProfile[96];
} OOBE_INPUT_PLAN, *POOBE_INPUT_PLAN;

DWORD
BuildMonoContracts(
    _In_ PCWSTR MonoLibrary,
    _In_ PCWSTR Sources,
    _In_ PCWSTR Output);

DWORD
InstallMonoContracts(
    _In_ PCWSTR Folder);

ULONG
LoadOobeApps(
    _Out_ POOBE_APP* Apps,
    _In_ BOOL IncludePresent);

VOID
SelectOobeAppsForLanguage(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ LANGID LangId);

LANGID
ParseOobeTipLanguage(
    _In_opt_ PCWSTR ChoiceId);

VOID
NormalizeOobeLayoutOrTip(
    _In_ LANGID UiLang,
    _In_opt_ PCWSTR ChoiceId,
    _Out_writes_(cchProfile) PWSTR Profile,
    _In_ SIZE_T cchProfile);

VOID
BuildOobeInputPlan(
    _In_ LANGID UiLang,
    _In_opt_ PCWSTR PrimaryChoice,
    _In_opt_ PCWSTR SecondaryChoice,
    _Out_ POOBE_INPUT_PLAN Plan);

BOOL
IsSoftwareGraphicsCleared(
    _In_reads_(Count) const OOBE_APP* Apps,
    _In_ ULONG Count);

/* Two components are rivals when one of them replaces the other: at most one of them can be installed. */
BOOL
AreOobeAppsRivals(
    _In_ const OOBE_APP* First,
    _In_ const OOBE_APP* Second);

/* The component to install when App, which replaces it, was not installed; NULL when it is still there. */
POOBE_APP
FindOobeAppSubstitute(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ const OOBE_APP* App);

POOBE_APP
FindOobeAppRequirement(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ const OOBE_APP* App);

ULONG
DropOobeAppsWithoutRequirement(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count);

VOID
SelectOobeAppRequirements(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count);

BOOL
IsOobeAppChosen(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ ULONG Index,
    _In_ BOOL UnattendedOnly);

BOOL
IsOobeAppRequirementMet(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ const OOBE_APP* App);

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
#define PM_COMPONENT_RENAMED (WM_APP + 6)

typedef struct _OOBE_LICENSE
{
    PCWSTR Name;
    PCWSTR Folder;
    PCWSTR File;
    UINT IntroText;
    UINT ConfirmText;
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

/* FALSE when the user declined the terms of a chosen component, which is then no longer chosen. */
BOOL
AskOobeAppTerms(
    _In_ HWND hwndOwner,
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count);

/* Downloads the chosen components in list order and installs each one as soon as it is downloaded. */
DWORD
InstallOobeApps(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ BOOL UnattendedOnly,
    _In_opt_ HWND Notify);

DWORD
OobeNormalizeInstallResult(
    _Inout_ POOBE_APP App,
    _In_ DWORD Code);

VOID
OobeResultText(
    _In_ DWORD Result,
    _Out_writes_(cchMessage) PWSTR Message,
    _In_ SIZE_T cchMessage,
    _Out_writes_(cchCode) PWSTR Code,
    _In_ SIZE_T cchCode);

extern POOBE_APP OobeApps;
extern ULONG OobeAppCount;
