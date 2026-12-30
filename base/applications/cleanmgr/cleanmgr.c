/*
 * PROJECT:     LiberNT Disk Cleanup
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Command line and the order of the steps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cleanmgr.h"

typedef enum _ACTION
{
    ActionClean,
    ActionSettings,
    ActionRunProfile,
    ActionTuneUp,
    ActionUpgradeFiles,
    ActionUsage
} ACTION;

typedef struct _OPTIONS
{
    ACTION Action;
    ULONG Profile;
    DWORD Mode;
    BOOL Prompt;
    WCHAR Drive;
} OPTIONS, *POPTIONS;

HINSTANCE Instance;

static BOOL
MatchSwitch(PCWSTR Argument, PCWSTR Name, PCWSTR *Value)
{
    SIZE_T Length = wcslen(Name);

    if (*Argument != L'/' && *Argument != L'-')
        return FALSE;
    Argument++;
    if (_wcsnicmp(Argument, Name, Length) || (Argument[Length] && Argument[Length] != L':'))
        return FALSE;
    *Value = Argument[Length] ? &Argument[Length + 1] : NULL;
    return TRUE;
}

static VOID
ParseCommandLine(POPTIONS Options)
{
    PCWSTR Value;
    PWSTR *Arguments;
    INT Count, i;

    Options->Action = ActionClean;
    Options->Profile = NO_PROFILE;
    Options->Mode = 0;
    Options->Prompt = TRUE;
    Options->Drive = UNICODE_NULL;

    Arguments = CommandLineToArgvW(GetCommandLineW(), &Count);
    if (!Arguments)
        return;
    for (i = 1; i < Count; i++)
    {
        if (MatchSwitch(Arguments[i], L"?", &Value))
        {
            Options->Action = ActionUsage;
        }
        else if (MatchSwitch(Arguments[i], L"d", &Value))
        {
            if (!Value && i + 1 < Count)
                Value = Arguments[++i];
            if (Value && *Value)
                Options->Drive = towupper(*Value);
        }
        else if (MatchSwitch(Arguments[i], L"sageset", &Value))
        {
            Options->Action = ActionSettings;
            Options->Profile = Value ? wcstoul(Value, NULL, 10) : 0;
        }
        else if (MatchSwitch(Arguments[i], L"sagerun", &Value))
        {
            Options->Action = ActionRunProfile;
            Options->Profile = Value ? wcstoul(Value, NULL, 10) : 0;
        }
        else if (MatchSwitch(Arguments[i], L"tuneup", &Value))
        {
            Options->Action = ActionTuneUp;
            Options->Profile = Value ? wcstoul(Value, NULL, 10) : 0;
        }
        else if (MatchSwitch(Arguments[i], L"lowdisk", &Value))
        {
            Options->Mode |= EVCF_OUTOFDISKSPACE;
        }
        else if (MatchSwitch(Arguments[i], L"verylowdisk", &Value))
        {
            Options->Mode |= EVCF_OUTOFDISKSPACE;
            Options->Prompt = FALSE;
        }
        else if (MatchSwitch(Arguments[i], L"autoclean", &Value))
        {
            Options->Action = ActionUpgradeFiles;
        }
    }
    if (Options->Profile == NO_PROFILE && Options->Action != ActionClean)
        Options->Profile = 0;
    LocalFree(Arguments);
}

static BOOL
IsUsableDrive(PCWSTR Root)
{
    UINT Type = GetDriveTypeW(Root);

    return (Type == DRIVE_FIXED || Type == DRIVE_REMOVABLE) &&
           GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, NULL, 0);
}

static VOID
InitializeCleanup(PCLEANUP Cleanup, WCHAR Drive, DWORD Mode, ULONG Profile)
{
    ZeroMemory(Cleanup, sizeof(*Cleanup));
    StringCchPrintfW(Cleanup->Root, _countof(Cleanup->Root), L"%c:\\", Drive);
    GetDriveName(Cleanup->Root, Cleanup->DriveName, _countof(Cleanup->DriveName), NULL);
    Cleanup->Mode = Mode;
    Cleanup->Profile = Profile;
}

/* Runs a routine on the handler thread without a window, and returns when it is over */
static VOID
RunSilently(PCLEANUP Cleanup, PCLEANUP_ROUTINE Routine)
{
    HANDLE Done = CreateEventW(NULL, TRUE, FALSE, NULL);

    if (!Done)
        return;
    if (QueueToHandlers(Routine, Cleanup, NULL) && QueueToHandlers(SignalDone, Cleanup, Done))
        WaitForSingleObject(Done, INFINITE);
    CloseHandle(Done);
}

static VOID
FinishCleanup(PCLEANUP Cleanup)
{
    RunSilently(Cleanup, UnloadHandlers);
}

static VOID
EditProfile(WCHAR Drive, ULONG Profile)
{
    CLEANUP Cleanup;

    InitializeCleanup(&Cleanup, Drive, EVCF_SETTINGSMODE, Profile);
    RunSilently(&Cleanup, LoadHandlers);
    if (ShowCleanupSheet(&Cleanup))
        SaveSelection(&Cleanup);
    FinishCleanup(&Cleanup);
}

static VOID
CleanDrive(WCHAR Drive, DWORD Mode, ULONG Profile, BOOL Prompt)
{
    CLEANUP Cleanup;

    InitializeCleanup(&Cleanup, Drive, Mode, Profile);
    if (RunWithProgress(&Cleanup, NULL, IDD_SCAN, LoadHandlers) && (!Prompt || ShowCleanupSheet(&Cleanup)))
    {
        if (Prompt && !(Mode & EVCF_OUTOFDISKSPACE))
            SaveSelection(&Cleanup);
        RunWithProgress(&Cleanup, NULL, IDD_CLEAN, PurgeHandlers);
    }
    FinishCleanup(&Cleanup);
}

static VOID
RunProfile(ULONG Profile)
{
    WCHAR Root[] = L"A:\\";

    for (; Root[0] <= L'Z'; Root[0]++)
        if (GetDriveTypeW(Root) == DRIVE_FIXED && IsUsableDrive(Root))
            CleanDrive(Root[0], 0, Profile, FALSE);
}

static VOID
CleanUpgradeFiles(WCHAR Drive)
{
    CLEANUP Cleanup;

    InitializeCleanup(&Cleanup, Drive, 0, 0);
    Cleanup.UpgradeOnly = TRUE;
    RunSilently(&Cleanup, LoadHandlers);
    RunSilently(&Cleanup, PurgeHandlers);
    FinishCleanup(&Cleanup);
}

static VOID
CleanChosenDrive(POPTIONS Options)
{
    WCHAR Root[4] = L"C:\\";

    if (Options->Drive)
    {
        Root[0] = Options->Drive;
        if (IsUsableDrive(Root))
        {
            CleanDrive(Root[0], Options->Mode, NO_PROFILE, Options->Prompt);
            return;
        }
        if (!Options->Prompt)
            return;
        ShowBadDrive(Root);
    }
    if (SelectDrive(Root))
        CleanDrive(Root[0], Options->Mode, NO_PROFILE, Options->Prompt);
}

INT WINAPI
wWinMain(HINSTANCE Module, HINSTANCE Previous, PWSTR CommandLine, INT Show)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_TAB_CLASSES };
    WCHAR Windows[MAX_PATH];
    OPTIONS Options;
    HRESULT hr;

    Instance = Module;
    ParseCommandLine(&Options);
    if (Options.Action == ActionUsage)
    {
        ShowUsage();
        return 0;
    }

    SetErrorMode(SEM_FAILCRITICALERRORS);
    InitCommonControlsEx(&Controls);
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (!StartHandlerThread())
        return 0;
    GetSystemWindowsDirectoryW(Windows, _countof(Windows));

    switch (Options.Action)
    {
        case ActionSettings:
        case ActionTuneUp:
            EditProfile(Windows[0], Options.Profile);
            if (Options.Action == ActionTuneUp)
                RunProfile(Options.Profile);
            break;

        case ActionRunProfile:
            RunProfile(Options.Profile);
            break;

        case ActionUpgradeFiles:
            CleanUpgradeFiles(Windows[0]);
            break;

        default:
            CleanChosenDrive(&Options);
            break;
    }

    StopHandlerThread();
    if (SUCCEEDED(hr))
        CoUninitialize();
    return 0;
}
