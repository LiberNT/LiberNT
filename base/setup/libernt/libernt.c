/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setup entry point, installation steps and Setup data
 * COPYRIGHT:   Copyright 2008-2010 Matthias Kupfer <mkupfer@reactos.org>
 *              Copyright 2008-2009 Dmitry Chapyshev <dmitry@reactos.org>
 *              Copyright 2018-2024 Hermès Bélusca-Maïto <hermes.belusca-maito@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "libernt.h"
#include <winnls.h>
#include <tzlib.h>
#include <objbase.h>
#include <ndk/setypes.h>

#define DELAYIMP_INSECURE_WRITABLE_HOOKS
#include <delayimp.h>

#include "resource.h"
#include "host.h"

#define NDEBUG
#include <debug.h>

HANDLE ProcessHeap;
SETUPDATA SetupData;

PPARTENTRY InstallPartition = NULL;
static BOOLEAN InstallVolumeFormatted = FALSE;
#define InstallVolume (InstallPartition->Volume)

PPARTENTRY SystemPartition = NULL;
#define SystemVolume (SystemPartition->Volume)

UI_CONTEXT UiContext;
HCURSOR hWaitCursor;

static WCHAR FormatOutput[256];

typedef struct _COPYCONTEXT
{
    PSETUPDATA pSetupData;
    ULONG TotalOperations;
    ULONG CompletedOperations;
} COPYCONTEXT, *PCOPYCONTEXT;

static VOID
SetItemText(
    _In_ UINT uID,
    ...)
{
    WCHAR Format[256];
    WCHAR Text[512];
    va_list Args;

    Text[0] = UNICODE_NULL;
    if (uID && LoadStringW(SetupData.hInstance, uID, Format, ARRAYSIZE(Format)))
    {
        va_start(Args, uID);
        StringCchVPrintfW(Text, ARRAYSIZE(Text), Format, Args);
        va_end(Args);
    }
    SetWindowTextW(UiContext.hWndItem, Text);
}

static VOID
SetActivity(
    _In_ UINT uID)
{
    SetResText(GetDlgItem(UiContext.hwndDlg, IDC_ACTIVITY), uID);
    SetWindowTextW(UiContext.hWndItem, L"");
}

static VOID
SetMarquee(
    _In_ BOOL Enable)
{
    if (Enable)
    {
        UiContext.dwPbStyle = GetWindowLongPtrW(UiContext.hWndProgress, GWL_STYLE);
        SetWindowLongPtrW(UiContext.hWndProgress, GWL_STYLE, UiContext.dwPbStyle | PBS_MARQUEE);
        SendMessageW(UiContext.hWndProgress, PBM_SETMARQUEE, TRUE, 0);
    }
    else
    {
        SendMessageW(UiContext.hWndProgress, PBM_SETMARQUEE, FALSE, 0);
        SetWindowLongPtrW(UiContext.hWndProgress, GWL_STYLE, UiContext.dwPbStyle);
    }
}

static VOID
ReportStepFailure(
    _In_ UINT StepId,
    _In_ ULONG Status)
{
    WCHAR Step[256];
    WCHAR Text[512];

    if (!LoadStringW(SetupData.hInstance, StepId, Step, ARRAYSIZE(Step)))
        Step[0] = UNICODE_NULL;
    LoadPrintfW(Text, ARRAYSIZE(Text), IDS_INSTALL_STEP_FAILED, Step, Status);
    DPRINT1("Setup step %u failed with 0x%08lx\n", StepId, Status);
    SetupMessage(GetParent(UiContext.hwndDlg), TD_ERROR_ICON, TDCBF_CLOSE_BUTTON, IDCLOSE,
                 MAKEINTRESOURCEW(IDS_INSTALL_FAILED), Text);
}

static BOOLEAN
NTAPI
FormatCallback(
    _In_ CALLBACKCOMMAND Command,
    _In_ ULONG Modifier,
    _In_ PVOID Argument)
{
    if (Command == PROGRESS)
        SendMessageW(UiContext.hWndProgress, PBM_SETPOS, *(PULONG)Argument, 0);
    else if (Command == OUTPUT)
        StringCchPrintfW(FormatOutput, ARRAYSIZE(FormatOutput), L"%S", ((PTEXTOUTPUT)Argument)->Output);
    else if (Command == VOLUMEINUSE)
        StringCchPrintfW(FormatOutput, ARRAYSIZE(FormatOutput), L"0x%08lx", STATUS_SHARING_VIOLATION);
    return TRUE;
}

static BOOLEAN
NTAPI
ChkdskCallback(
    _In_ CALLBACKCOMMAND Command,
    _In_ ULONG Modifier,
    _In_ PVOID Argument)
{
    return TRUE;
}

static FSVOL_OP
CALLBACK
FsVolCallback(
    _In_opt_ PVOID Context,
    _In_ FSVOLNOTIFY FormatStatus,
    _In_ ULONG_PTR Param1,
    _In_ ULONG_PTR Param2)
{
    switch (FormatStatus)
    {
        case FSVOLNOTIFY_PARTITIONERROR:
            ReportStepFailure(IDS_PREPARE_PARTITIONS, (ULONG)Param1);
            return FSVOL_ABORT;

        case FSVOLNOTIFY_STARTQUEUE:
        case FSVOLNOTIFY_ENDQUEUE:
            return FSVOL_DOIT;

        case FSVOLNOTIFY_STARTSUBQUEUE:
            SetWindowTextW(UiContext.hWndItem, L"");
            if ((FSVOL_OP)Param1 == FSVOL_CHECK)
                SetMarquee(TRUE);
            return FSVOL_DOIT;

        case FSVOLNOTIFY_ENDSUBQUEUE:
            if ((FSVOL_OP)Param1 == FSVOL_CHECK)
                SetMarquee(FALSE);
            return 0;

        case FSVOLNOTIFY_FORMATERROR:
        {
            PFORMAT_VOLUME_INFO FmtInfo = (PFORMAT_VOLUME_INFO)Param1;
            WCHAR Reason[64];
            WCHAR Text[512];

            if (FormatOutput[0])
                StringCchCopyW(Reason, ARRAYSIZE(Reason), FormatOutput);
            else
                StringCchPrintfW(Reason, ARRAYSIZE(Reason), L"0x%08lx", FmtInfo->ErrorStatus);
            LoadPrintfW(Text, ARRAYSIZE(Text), IDS_FORMAT_FAILED,
                        FmtInfo->Volume->Info.DeviceName,
                        FmtInfo->FileSystemName ? FmtInfo->FileSystemName : L"",
                        Reason);
            SetupMessage(GetParent(UiContext.hwndDlg), TD_ERROR_ICON, TDCBF_CLOSE_BUTTON, IDCLOSE,
                         MAKEINTRESOURCEW(IDS_INSTALL_FAILED), Text);
            return FSVOL_ABORT;
        }

        case FSVOLNOTIFY_CHECKERROR:
        {
            PCHECK_VOLUME_INFO ChkInfo = (PCHECK_VOLUME_INFO)Param1;
            WCHAR Text[512];

            if (ChkInfo->ErrorStatus != STATUS_NOT_SUPPORTED)
            {
                LoadPrintfW(Text, ARRAYSIZE(Text), IDS_CHECK_FAILED,
                            ChkInfo->Volume->Info.DeviceName, ChkInfo->ErrorStatus);
                SetupMessage(GetParent(UiContext.hwndDlg), TD_WARNING_ICON, TDCBF_OK_BUTTON, IDOK,
                             NULL, Text);
            }
            return FSVOL_SKIP;
        }

        case FSVOLNOTIFY_STARTFORMAT:
        {
            PFORMAT_VOLUME_INFO FmtInfo = (PFORMAT_VOLUME_INFO)Param1;
            PVOL_CREATE_INFO VolCreate = FindVolumeFormatPlan(FmtInfo->Volume);

            if (!VolCreate || !*VolCreate->FileSystemName)
                return FSVOL_SKIP;

            if (FmtInfo->Volume->Info.DriveLetter)
            {
                SetItemText(IDS_FORMATTING_PROGRESS1, FmtInfo->Volume->Info.DriveLetter,
                            FmtInfo->Volume->Info.DeviceName, VolCreate->FileSystemName);
            }
            else
            {
                SetItemText(IDS_FORMATTING_PROGRESS2, FmtInfo->Volume->Info.DeviceName,
                            VolCreate->FileSystemName);
            }

            FormatOutput[0] = UNICODE_NULL;
            FmtInfo->FileSystemName = VolCreate->FileSystemName;
            FmtInfo->MediaFlag = VolCreate->MediaFlag;
            FmtInfo->Label = VolCreate->Label;
            FmtInfo->QuickFormat = VolCreate->QuickFormat;
            FmtInfo->ClusterSize = VolCreate->ClusterSize;
            FmtInfo->Callback = FormatCallback;
            if (InstallPartition && FmtInfo->Volume == InstallVolume)
                InstallVolumeFormatted = TRUE;

            SendMessageW(UiContext.hWndProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
            SendMessageW(UiContext.hWndProgress, PBM_SETPOS, 0, 0);
            return FSVOL_DOIT;
        }

        case FSVOLNOTIFY_ENDFORMAT:
        {
            PFORMAT_VOLUME_INFO FmtInfo = (PFORMAT_VOLUME_INFO)Param1;

            if (FmtInfo->FileSystemName)
                *(PWSTR)FmtInfo->FileSystemName = UNICODE_NULL;
            return 0;
        }

        case FSVOLNOTIFY_STARTCHECK:
        {
            PCHECK_VOLUME_INFO ChkInfo = (PCHECK_VOLUME_INFO)Param1;

            if (!FindVolumeFormatPlan(ChkInfo->Volume))
                return FSVOL_SKIP;

            if (ChkInfo->Volume->Info.DriveLetter)
            {
                SetItemText(IDS_CHECKING_PROGRESS1, ChkInfo->Volume->Info.DriveLetter,
                            ChkInfo->Volume->Info.DeviceName);
            }
            else
            {
                SetItemText(IDS_CHECKING_PROGRESS2, ChkInfo->Volume->Info.DeviceName);
            }

            ChkInfo->FixErrors = TRUE;
            ChkInfo->Verbose = FALSE;
            ChkInfo->CheckOnlyIfDirty = TRUE;
            ChkInfo->ScanDrive = FALSE;
            ChkInfo->Callback = ChkdskCallback;
            return FSVOL_DOIT;
        }

        case ChangeSystemPartition:
            if (InstallPartition && Param1 &&
                ((PPARTENTRY)Param1)->DiskEntry == InstallPartition->DiskEntry)
            {
                return FSVOL_DOIT;
            }
            return FSVOL_ABORT;

        default:
            return 0;
    }
}

static PCWSTR
GetFileName(
    _In_ PCWSTR Path)
{
    PCWSTR Name = wcsrchr(Path, L'\\');

    return Name ? Name + 1 : Path;
}

static UINT
CALLBACK
FileCopyCallback(
    PVOID Context,
    UINT Notification,
    UINT_PTR Param1,
    UINT_PTR Param2)
{
    PCOPYCONTEXT CopyContext = (PCOPYCONTEXT)Context;
    PFILEPATHS_W FilePathInfo = (PFILEPATHS_W)Param1;

    WaitForSingleObject(CopyContext->pSetupData->hHaltInstallEvent, INFINITE);
    if (CopyContext->pSetupData->bAbortInstall)
        return FILEOP_ABORT;

    switch (Notification)
    {
        case SPFILENOTIFY_STARTSUBQUEUE:
            CopyContext->TotalOperations = (ULONG)Param2;
            CopyContext->CompletedOperations = 0;
            SendMessageW(UiContext.hWndProgress, PBM_SETRANGE32, 0, CopyContext->TotalOperations);
            SendMessageW(UiContext.hWndProgress, PBM_SETSTEP, 1, 0);
            SendMessageW(UiContext.hWndProgress, PBM_SETPOS, 0, 0);
            break;

        case SPFILENOTIFY_STARTDELETE:
            SetItemText(IDS_DELETING, GetFileName(FilePathInfo->Target));
            break;

        case SPFILENOTIFY_STARTRENAME:
        {
            PCWSTR Source = GetFileName(FilePathInfo->Source);
            PCWSTR Target = GetFileName(FilePathInfo->Target);

            SetItemText(_wcsicmp(Source, Target) ? IDS_RENAMING : IDS_MOVING, Source, Target);
            break;
        }

        case SPFILENOTIFY_STARTCOPY:
            SetItemText(IDS_COPYING, GetFileName(FilePathInfo->Target));
            break;

        case SPFILENOTIFY_COPYERROR:
            DPRINT1("Skipping '%S' after copy error %lu\n", FilePathInfo->Target, FilePathInfo->Win32Error);
            return FILEOP_SKIP;

        case SPFILENOTIFY_ENDDELETE:
        case SPFILENOTIFY_ENDRENAME:
        case SPFILENOTIFY_ENDCOPY:
            CopyContext->CompletedOperations++;
            if (CopyContext->TotalOperations >> 1 == CopyContext->CompletedOperations)
                DPRINT1("CHECKPOINT:HALF_COPIED\n");
            SendMessageW(UiContext.hWndProgress, PBM_STEPIT, 0, 0);
            break;
    }

    return FILEOP_DOIT;
}

static VOID
__cdecl
RegistryStatus(IN REGISTRY_STATUS RegStatus, ...)
{
    static const UINT StringIDs[] =
    {
        IDS_REG_DONE,
        IDS_REG_REGHIVEUPDATE,
        IDS_REG_IMPORTFILE,
        IDS_REG_DISPLAYSETTINGSUPDATE,
        IDS_REG_LOCALESETTINGSUPDATE,
        IDS_REG_ADDKBLAYOUTS,
        IDS_REG_KEYBOARDSETTINGSUPDATE,
        IDS_REG_CODEPAGEINFOUPDATE,
    };
    WCHAR Format[256];
    WCHAR Text[512];
    va_list Args;

    Text[0] = UNICODE_NULL;
    if (RegStatus < ARRAYSIZE(StringIDs) &&
        LoadStringW(SetupData.hInstance, StringIDs[RegStatus], Format, ARRAYSIZE(Format)))
    {
        va_start(Args, RegStatus);
        StringCchVPrintfW(Text, ARRAYSIZE(Text), Format, Args);
        va_end(Args);
    }
    SetWindowTextW(UiContext.hWndItem, Text);
    SendMessageW(UiContext.hWndProgress, PBM_STEPIT, 0, 0);
}

static VOID
ShowConfigureProgress(
    _In_ PCWSTR Line)
{
    ULONG Phase;

    if (Line[0] == L'#')
    {
        Phase = wcstoul(&Line[1], NULL, 10);
        if (Phase >= 1 && Phase <= IDS_CONFIG_PHASE_LAST - IDS_CONFIG_PHASE_FIRST + 1)
        {
            SetResText(UiContext.hWndItem, IDS_CONFIG_PHASE_FIRST + Phase - 1);
            SendMessageW(UiContext.hWndProgress, PBM_SETPOS, Phase, 0);
        }
    }
    else
    {
        SetWindowTextW(UiContext.hWndItem, Line);
    }
}

static DWORD
RunTargetConfiguration(
    _In_ PCWSTR Settings)
{
    SECURITY_ATTRIBUTES SecurityAttributes = { sizeof(SecurityAttributes), NULL, TRUE };
    HANDLE hInputRead = NULL, hInputWrite = NULL;
    HANDLE hOutputRead = NULL, hOutputWrite = NULL;
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    WCHAR ApplicationName[MAX_PATH];
    WCHAR CommandLine[MAX_PATH + 16];
    WCHAR Output[512];
    DWORD cbOutput = 0, cbRead, Written, ExitCode = ERROR_GEN_FAILURE;
    PWCHAR LineEnd;
    BOOL Success;

    if (!GetSystemDirectoryW(ApplicationName, ARRAYSIZE(ApplicationName)) ||
        FAILED(StringCchCatW(ApplicationName, ARRAYSIZE(ApplicationName), L"\\setup.exe")) ||
        FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" -target", ApplicationName)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }

    if (!CreatePipe(&hInputRead, &hInputWrite, &SecurityAttributes, 0) ||
        !SetHandleInformation(hInputWrite, HANDLE_FLAG_INHERIT, 0) ||
        !CreatePipe(&hOutputRead, &hOutputWrite, &SecurityAttributes, 0) ||
        !SetHandleInformation(hOutputRead, HANDLE_FLAG_INHERIT, 0))
    {
        ExitCode = GetLastError();
        goto done;
    }

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    StartupInfo.hStdInput = hInputRead;
    StartupInfo.hStdOutput = hOutputWrite;
    StartupInfo.hStdError = hOutputWrite;

    Success = CreateProcessW(ApplicationName, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                             NULL, NULL, &StartupInfo, &ProcessInfo);
    CloseHandle(hInputRead);
    hInputRead = NULL;
    CloseHandle(hOutputWrite);
    hOutputWrite = NULL;
    if (!Success)
    {
        ExitCode = GetLastError();
        goto done;
    }

    WriteFile(hInputWrite, Settings, (DWORD)(wcslen(Settings) * sizeof(WCHAR)), &Written, NULL);
    CloseHandle(hInputWrite);
    hInputWrite = NULL;

    while (ReadFile(hOutputRead, (PBYTE)Output + cbOutput, sizeof(Output) - sizeof(WCHAR) - cbOutput, &cbRead, NULL) &&
           cbRead != 0)
    {
        cbOutput += cbRead;
        Output[cbOutput / sizeof(WCHAR)] = UNICODE_NULL;

        while ((LineEnd = wcschr(Output, L'\n')) != NULL)
        {
            *LineEnd = UNICODE_NULL;
            ShowConfigureProgress(Output);
            cbOutput -= (DWORD)((LineEnd + 1 - Output) * sizeof(WCHAR));
            MoveMemory(Output, LineEnd + 1, cbOutput + sizeof(WCHAR));
        }

        if (cbOutput >= sizeof(Output) - sizeof(WCHAR))
            cbOutput = 0;
    }

    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    if (!GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode))
        ExitCode = GetLastError();
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

done:
    if (hInputRead)
        CloseHandle(hInputRead);
    if (hInputWrite)
        CloseHandle(hInputWrite);
    if (hOutputRead)
        CloseHandle(hOutputRead);
    if (hOutputWrite)
        CloseHandle(hOutputWrite);

    return ExitCode;
}

typedef struct _UPGRADE_SECURITY_ITEMS
{
    PCWSTR VolumeRoot;
    SIZE_T RootLength;
    PFILESEC_ITEM Items;
    ULONG Count;
    ULONG Capacity;
    BOOLEAN Failed;
} UPGRADE_SECURITY_ITEMS, *PUPGRADE_SECURITY_ITEMS;

static VOID
NTAPI
CollectUpgradeTarget(
    _In_opt_ PVOID Context,
    _In_ PCWSTR Target,
    _In_ BOOLEAN Directory)
{
    PUPGRADE_SECURITY_ITEMS Collect = Context;
    PFILESEC_ITEM Grown;
    PWSTR Copy;
    SIZE_T Length;

    ASSERT(Collect != NULL);
    if (Collect->Failed || _wcsnicmp(Target, Collect->VolumeRoot, Collect->RootLength) != 0)
        return;

    if (Collect->Count == Collect->Capacity)
    {
        ULONG Capacity = Collect->Capacity ? Collect->Capacity * 2 : 1024;

        Grown = Collect->Items ? HeapReAlloc(ProcessHeap, 0, Collect->Items, Capacity * sizeof(*Grown))
                               : HeapAlloc(ProcessHeap, 0, Capacity * sizeof(*Grown));
        if (!Grown)
        {
            Collect->Failed = TRUE;
            return;
        }
        Collect->Items = Grown;
        Collect->Capacity = Capacity;
    }

    Length = wcslen(Target + Collect->RootLength) + 1;
    Copy = HeapAlloc(ProcessHeap, 0, Length * sizeof(WCHAR));
    if (!Copy)
    {
        Collect->Failed = TRUE;
        return;
    }
    StringCchCopyW(Copy, Length, Target + Collect->RootLength);

    ASSERT(Collect->Count < Collect->Capacity);
    Collect->Items[Collect->Count].Path = Copy;
    Collect->Items[Collect->Count].Directory = Directory;
    Collect->Count++;
}

/* The files the upgrade lays down get the image's security, as on a new installation */
static NTSTATUS
ApplyUpgradeFileSecurity(
    _In_ PUSETUP_DATA pSetupData)
{
    UPGRADE_SECURITY_ITEMS Collect = { 0 };
    NTSTATUS Status;
    ULONG Index;

    Collect.VolumeRoot = pSetupData->DestinationRootPath.Buffer;
    Collect.RootLength = wcslen(Collect.VolumeRoot);
    ASSERT(Collect.RootLength != 0 && Collect.VolumeRoot[Collect.RootLength - 1] == L'\\');

    CollectUpgradeTarget(&Collect, pSetupData->DestinationPath.Buffer, TRUE);
    Status = EnumerateUpgradeTargets(pSetupData, CollectUpgradeTarget, &Collect);
    if (NT_SUCCESS(Status) && Collect.Failed)
        Status = STATUS_NO_MEMORY;

    /* TODO: files the new image does not ship keep the security an older image gave them */
    if (NT_SUCCESS(Status))
    {
        Status = InstallApplyFileSecurityToItems(Collect.VolumeRoot,
                                                 pSetupData->InstallationDirectory,
                                                 Collect.Count,
                                                 Collect.Items);
    }

    for (Index = 0; Index < Collect.Count; Index++)
        HeapFree(ProcessHeap, 0, (PVOID)Collect.Items[Index].Path);
    if (Collect.Items)
        HeapFree(ProcessHeap, 0, Collect.Items);
    return Status;
}

static DWORD
ConfigureInstalledSystem(
    _In_ PSETUPDATA pSetupData)
{
    WCHAR SystemRoot[MAX_PATH];
    PWSTR Settings;
    SIZE_T cchSettings = 4096;
    SIZE_T cchKey;
    PCWSTR Directory = pSetupData->USetupData.InstallationDirectory;
    NTSTATUS Status;
    DWORD Error;

    StringCchPrintfW(SystemRoot, ARRAYSIZE(SystemRoot), L"C:%s%s",
                     (Directory[0] == L'\\') ? L"" : L"\\", Directory);
    cchKey = wcslen(SystemRoot);
    if (cchKey > 3 && SystemRoot[cchKey - 1] == L'\\')
        SystemRoot[cchKey - 1] = UNICODE_NULL;

    Settings = HeapAlloc(ProcessHeap, HEAP_ZERO_MEMORY, cchSettings * sizeof(WCHAR));
    if (!Settings)
        return ERROR_NOT_ENOUGH_MEMORY;

    if (FAILED(StringCchPrintfW(Settings, cchSettings,
                                L"MachineKey=%.*s\n"
                                L"UserKey=%.*s\n"
                                L"SystemVolume=%s\n"
                                L"SystemDrive=C:\n"
                                L"SystemRoot=%s\n"
                                L"ComputerName=%s\n"
                                L"UserName=%s\n"
                                L"Password=%s\n"
                                L"TimeZoneIndex=%lu\n"
                                L"AutoDaylight=%u\n"
                                L"Components=%u\n"
                                L"Upgrade=%u\n",
                                (int)(wcslen(REGISTRY_SETUP_MACHINE) - 1), REGISTRY_SETUP_MACHINE,
                                (int)(wcslen(REGISTRY_SETUP_USER) - 1), REGISTRY_SETUP_USER,
                                InstallVolume->Info.DeviceName,
                                SystemRoot,
                                pSetupData->bUpgrade ? L"" : pSetupData->ComputerName,
                                pSetupData->bUpgrade ? L"" : pSetupData->UserName,
                                pSetupData->bUpgrade ? L"" : pSetupData->Password,
                                pSetupData->TimeZoneIndex,
                                pSetupData->AutoDaylight ? 1 : 0,
                                /* 0 nothing (upgrade), 1 the components page, 2 the components marked
                                 * Unattended, silently (target.c ScheduleFirstBootComponents) */
                                pSetupData->bUpgrade ? 0 : (pSetupData->bUnattend ? 2 : 1),
                                pSetupData->bUpgrade ? 1 : 0)))
    {
        HeapFree(ProcessHeap, 0, Settings);
        return ERROR_BUFFER_OVERFLOW;
    }

    Status = MountTargetRegistry(&pSetupData->USetupData);
    if (NT_SUCCESS(Status))
    {
        Error = RunTargetConfiguration(Settings);
        UnmountTargetRegistry();
    }
    else
    {
        Error = RtlNtStatusToDosError(Status);
    }

    SecureZeroMemory(Settings, cchSettings * sizeof(WCHAR));
    HeapFree(ProcessHeap, 0, Settings);
    SecureZeroMemory(pSetupData->Password, sizeof(pSetupData->Password));

    if (Error == ERROR_SUCCESS)
    {
        if (pSetupData->bUpgrade)
        {
            Status = ApplyUpgradeFileSecurity(&pSetupData->USetupData);
        }
        else
        {
            Status = InstallApplyFileSecurity(pSetupData->USetupData.DestinationRootPath.Buffer,
                                              pSetupData->USetupData.InstallationDirectory,
                                              InstallVolumeFormatted);
        }
        if (!NT_SUCCESS(Status))
            Error = RtlNtStatusToDosError(Status);
    }

    return Error;
}

static DWORD
WINAPI
PrepareAndDoCopyThread(
    IN LPVOID Param)
{
    HWND hwndDlg = (HWND)Param;
    PSETUPDATA pSetupData = (PSETUPDATA)GetWindowLongPtrW(hwndDlg, GWLP_USERDATA);
    WCHAR PathBuffer[RTL_NUMBER_OF_FIELD(PARTENTRY, DeviceName) + 1];
    COPYCONTEXT CopyContext;
    ERROR_NUMBER ErrorNumber;
    BOOLEAN Success = FALSE;
    BOOLEAN BackupEnabled = FALSE, RestoreEnabled = FALSE;
    NTSTATUS Status;
    DWORD Error;

    SetSetupLanguage(pSetupData->DefaultLanguage);
    UiContext.hwndDlg = hwndDlg;
    UiContext.hWndItem = GetDlgItem(hwndDlg, IDC_ITEM);
    UiContext.hWndProgress = GetDlgItem(hwndDlg, IDC_PROCESSPROGRESS);
    UiContext.dwPbStyle = 0;

    EnableSetupCancel(GetParent(hwndDlg), FALSE);

    SetActivity(IDS_CONFIG_SYSTEM_PARTITION);
    if (!InitSystemPartition(pSetupData->PartitionList, InstallPartition, &SystemPartition,
                             FsVolCallback, NULL))
    {
        ReportStepFailure(IDS_CONFIG_SYSTEM_PARTITION, (ULONG)STATUS_UNSUCCESSFUL);
        goto Quit;
    }

    SetActivity(IDS_PREPARE_PARTITIONS);
    if (!FsVolCommitOpsQueue(pSetupData->PartitionList, SystemVolume, InstallVolume,
                             FsVolCallback, NULL))
    {
        goto Quit;
    }

    EnableSetupCancel(GetParent(hwndDlg), TRUE);

    Status = InitDestinationPaths(&pSetupData->USetupData, NULL, InstallVolume);
    if (!NT_SUCCESS(Status))
    {
        ReportStepFailure(IDS_PREPARE_FILES, Status);
        goto Quit;
    }

    if (pSetupData->bUpgrade)
    {
        RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &BackupEnabled);
        RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, TRUE, FALSE, &RestoreEnabled);
    }

    SetActivity(IDS_PREPARE_FILES);
    SetMarquee(TRUE);
    Success = pSetupData->bUpgrade ? PrepareUpgradeFileCopy(&pSetupData->USetupData, NULL)
                                   : PrepareFileCopy(&pSetupData->USetupData, NULL);
    SetMarquee(FALSE);
    if (!Success)
    {
        if (!pSetupData->bAbortInstall)
            ReportStepFailure(IDS_PREPARE_FILES, (ULONG)STATUS_UNSUCCESSFUL);
        goto Quit;
    }

    SetActivity(IDS_COPYING_FILES);
    CopyContext.pSetupData = pSetupData;
    CopyContext.TotalOperations = 0;
    CopyContext.CompletedOperations = 0;
    Success = DoFileCopy(&pSetupData->USetupData, FileCopyCallback, &CopyContext);
    if (pSetupData->bUpgrade)
    {
        RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, RestoreEnabled, FALSE, &RestoreEnabled);
        RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, BackupEnabled, FALSE, &BackupEnabled);
    }
    if (!Success)
    {
        if (!pSetupData->bAbortInstall)
            ReportStepFailure(IDS_COPYING_FILES, (ULONG)STATUS_UNSUCCESSFUL);
        goto Quit;
    }

    EnableSetupCancel(GetParent(hwndDlg), FALSE);
    Success = FALSE;

    SetActivity(IDS_CREATE_REGISTRY);
    SendMessageW(UiContext.hWndProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 8));
    SendMessageW(UiContext.hWndProgress, PBM_SETSTEP, 1, 0);
    SendMessageW(UiContext.hWndProgress, PBM_SETPOS, 0, 0);
    ErrorNumber = UpdateRegistry(&pSetupData->USetupData,
                                 !!pSetupData->bUpgrade,
                                 pSetupData->PartitionList,
                                 InstallVolume->Info.DriveLetter,
                                 pSetupData->SelectedLanguageId,
                                 RegistryStatus);
    if (ErrorNumber != NOT_AN_ERROR)
    {
        ReportStepFailure(IDS_CREATE_REGISTRY, (ULONG)ErrorNumber);
        goto Quit;
    }

    SetActivity(IDS_CONFIGURE_SYSTEM);
    SendMessageW(UiContext.hWndProgress, PBM_SETRANGE, 0,
                 MAKELPARAM(0, IDS_CONFIG_PHASE_LAST - IDS_CONFIG_PHASE_FIRST + 1));
    SendMessageW(UiContext.hWndProgress, PBM_SETPOS, 0, 0);
    Error = ConfigureInstalledSystem(pSetupData);
    if (Error != ERROR_SUCCESS)
    {
        ReportStepFailure(IDS_CONFIGURE_SYSTEM, Error);
        goto Quit;
    }

    SetActivity(IDS_INSTALL_BOOTLOADER);
    if (pSetupData->USetupData.BootLoaderLocation == 2 ||
        pSetupData->USetupData.BootLoaderLocation == 3)
    {
        RtlFreeUnicodeString(&pSetupData->USetupData.SystemRootPath);
        StringCchPrintfW(PathBuffer, ARRAYSIZE(PathBuffer), L"%s\\", SystemPartition->DeviceName);
        RtlCreateUnicodeString(&pSetupData->USetupData.SystemRootPath, PathBuffer);

        Status = InstallBootManagerAndBootEntries(pSetupData->USetupData.ArchType,
                                                  &pSetupData->USetupData.SystemRootPath,
                                                  &pSetupData->USetupData.SourceRootPath,
                                                  &pSetupData->USetupData.DestinationArcPath,
                                                  ((pSetupData->USetupData.BootLoaderLocation == 2) ? 1 : 0) |
                                                  (pSetupData->bWindowsFirst ? BOOT_OPTION_AFTER_WINDOWS : 0) |
                                                  (pSetupData->bUpgrade ? BOOT_OPTION_KEEP_ORDER : 0));
        if (Status != STATUS_SUCCESS)
        {
            ReportStepFailure(IDS_INSTALL_BOOTLOADER, Status);
            goto Quit;
        }

        if (pSetupData->bPrepared)
        {
            Status = RemoveHostSetupBoot(&pSetupData->USetupData.SystemRootPath);
            DPRINT1("Boot files of Setup started on Windows removed: 0x%08lx\n", Status);
        }
        if (pSetupData->bUpgrade)
        {
            Error = HostSetBootManagerFirst(pSetupData->bWindowsFirst);
            DPRINT1("%S Boot Manager starts first: %lu\n", pSetupData->bWindowsFirst ? L"Windows" : L"LiberNT", Error);
        }
    }

    Success = TRUE;

Quit:
    PostMessageW(hwndDlg, PM_INSTALL_DONE, Success, 0);
    return Success;
}

INT_PTR
CALLBACK
InstallPageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PSETUPDATA pSetupData = (PSETUPDATA)GetWindowLongPtrW(hwndDlg, GWLP_USERDATA);

    switch (uMsg)
    {
        case WM_INITDIALOG:
            pSetupData = (PSETUPDATA)lParam;
            SetWindowLongPtrW(hwndDlg, GWLP_USERDATA, (DWORD_PTR)pSetupData);
            SetDlgItemTextW(hwndDlg, IDC_ACTIVITY, L"");
            SetDlgItemTextW(hwndDlg, IDC_ITEM, L"");
            break;

        case WM_SETCURSOR:
            if (!hWaitCursor)
                break;
            SetCursor(hWaitCursor);
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, TRUE);
            return TRUE;

        case SPN_SETACTIVE:
            if (pSetupData->bUpgrade)
                SetupFrameSetTitle(hwndDlg, IDS_UPGRADE_PROCESSTITLE, IDS_UPGRADE_PROCESSSUBTITLE);
            SetupFrameShowButtons(hwndDlg, FALSE, FALSE, TRUE);
            PostMessageW(hwndDlg, PM_INSTALL_START, 0, 0);
            return TRUE;

        case SPN_KILLACTIVE:
        {
            DWORD dwStatus;

            if (InterlockedFlagsTestAndSet8(&pSetupData->bStopInstall, SETUP_PAGE_SWITCHING))
                return TRUE;
            if (!pSetupData->hInstallThread)
                return TRUE;

            dwStatus = WaitForSingleObject(pSetupData->hInstallThread, 0);
            if (dwStatus == WAIT_TIMEOUT)
            {
                HCURSOR hOldCursor;

                hWaitCursor = LoadCursor(NULL, IDC_WAIT);
                hOldCursor = SetCursor(hWaitCursor);
                ShowCursor(TRUE);

                for (;;)
                {
                    MSG msg;

                    dwStatus = MsgWaitForMultipleObjects(1, &pSetupData->hInstallThread, FALSE, INFINITE,
                                                         QS_ALLINPUT | QS_ALLPOSTMESSAGE);
                    if (dwStatus != (WAIT_OBJECT_0 + 1))
                        break;

                    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
                    {
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                }

                ShowCursor(FALSE);
                SetCursor(hOldCursor);
                hWaitCursor = NULL;
            }

            CloseHandle(pSetupData->hInstallThread);
            pSetupData->hInstallThread = NULL;
            CloseHandle(pSetupData->hHaltInstallEvent);
            pSetupData->hHaltInstallEvent = NULL;
            return TRUE;
        }

        case SPN_QUERYCANCEL:
        {
            INT nRet;

            if (pSetupData->bStopInstall)
            {
                nRet = IDYES;
            }
            else
            {
                ResetEvent(pSetupData->hHaltInstallEvent);
                nRet = SetupMessage(GetParent(hwndDlg), TD_WARNING_ICON,
                                    TDCBF_YES_BUTTON | TDCBF_NO_BUTTON, IDNO,
                                    MAKEINTRESOURCEW(IDS_ABORTSETUP2), MAKEINTRESOURCEW(IDS_ABORTSETUP));
                if (nRet == IDYES)
                    InterlockedOr8((PCHAR)&pSetupData->bStopInstall, SETUP_ABORT_INSTALL);
                SetEvent(pSetupData->hHaltInstallEvent);
            }

            if ((nRet == IDYES) && !pSetupData->bPageSwitching &&
                !InterlockedFlagsTestAndSet8(&pSetupData->bStopInstall, SETUP_IS_CANCELLING))
            {
                PostMessageW(hwndDlg, PM_INSTALL_DONE, FALSE, 0);
            }

            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }

        case SPN_WIZBACK:
        case SPN_WIZNEXT:
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, -1);
            return TRUE;

        case PM_INSTALL_START:
        {
            HWND hWndParent = GetParent(hwndDlg);

            ASSERT(pSetupData->hInstallThread == NULL);
            InvalidateRect(hWndParent, NULL, FALSE);
            UpdateWindow(hWndParent);

            pSetupData->bStopInstall = FALSE;
            pSetupData->bInstalled = FALSE;
            pSetupData->hHaltInstallEvent = CreateEventW(NULL, TRUE, TRUE, NULL);
            if (pSetupData->hHaltInstallEvent)
            {
                pSetupData->hInstallThread = CreateThread(NULL, 0, PrepareAndDoCopyThread,
                                                          (PVOID)hwndDlg, 0, NULL);
            }
            if (!pSetupData->hInstallThread)
            {
                if (pSetupData->hHaltInstallEvent)
                    CloseHandle(pSetupData->hHaltInstallEvent);
                pSetupData->hHaltInstallEvent = NULL;
                InterlockedOr8((PCHAR)&pSetupData->bStopInstall, SETUP_ABORT_INSTALL);
                SendMessageW(hwndDlg, PM_INSTALL_DONE, FALSE, 0);
            }
            break;
        }

        case PM_INSTALL_DONE:
        {
            HWND hWndParent = GetParent(hwndDlg);
            BOOL Success = !!wParam;

            if (!Success && !pSetupData->bStopInstall)
            {
                EnableSetupCancel(hWndParent, TRUE);
                InterlockedOr8((PCHAR)&pSetupData->bStopInstall, SETUP_ABORT_INSTALL);
                break;
            }

            EnableSetupCancel(hWndParent, FALSE);

            if (!Success)
                InterlockedOr8((PCHAR)&pSetupData->bStopInstall, SETUP_ABORT_INSTALL);
            else if (pSetupData->bAbortInstall)
                Success = FALSE;

            if (!Success)
                InterlockedOr8((PCHAR)&pSetupData->bStopInstall, SETUP_IS_CANCELLING);
            pSetupData->bInstalled = Success;
            SetupFrameGoTo(hwndDlg, SETUP_PAGE_DONE);
            break;
        }

        default:
            break;
    }

    return FALSE;
}

static VOID
LoadUnattendedAccountSettings(
    _Inout_ PSETUPDATA pSetupData)
{
    PUSETUP_DATA Unattend = &pSetupData->USetupData;
    WCHAR Value[MAX_PATH];

    /* CheckUnattendedSetup read these from the unattend.inf that enabled the unattended setup, which is
     * not always the one next to this program: a removable or CD drive can carry it */
    if (*Unattend->UnattendComputerName && IsValidSetupComputerName(Unattend->UnattendComputerName))
    {
        StringCchCopyW(Value, ARRAYSIZE(Value), Unattend->UnattendComputerName);
        CharUpperW(Value);
        StringCchCopyW(pSetupData->ComputerName, ARRAYSIZE(pSetupData->ComputerName), Value);
    }

    StringCchCopyW(Value, ARRAYSIZE(Value), *Unattend->UnattendUserName ? Unattend->UnattendUserName : L"User");
    if (IsValidSetupUserName(Value))
        StringCchCopyW(pSetupData->UserName, ARRAYSIZE(pSetupData->UserName), Value);

    StringCchCopyW(pSetupData->Password, ARRAYSIZE(pSetupData->Password), Unattend->UnattendUserPassword);
    SecureZeroMemory(Unattend->UnattendUserPassword, sizeof(Unattend->UnattendUserPassword));

    if (Unattend->UnattendTimeZoneIndex >= 0)
        pSetupData->TimeZoneIndex = (DWORD)Unattend->UnattendTimeZoneIndex;
    pSetupData->AutoDaylight = Unattend->UnattendDisableAutoDaylightTimeSet <= 0;
}

static BOOL
SelectListEntryById(
    _In_opt_ PGENERIC_LIST List,
    _In_ PCWSTR Id)
{
    PGENERIC_LIST_ENTRY Entry;

    if (!List)
        return FALSE;

    for (Entry = GetFirstListEntry(List); Entry; Entry = GetNextListEntry(Entry))
    {
        PGENENTRY Data = (PGENENTRY)GetListEntryData(Entry);

        if (Data && Data->Id && _wcsicmp(Data->Id, Id) == 0)
        {
            SetCurrentListEntry(List, Entry);
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
ReadInstalledLanguage(
    _In_ PCWSTR HivePath,
    _Out_writes_(cchLocale) PWSTR Locale,
    _In_ DWORD cchLocale,
    _Out_writes_(cchLayout) PWSTR Layout,
    _In_ DWORD cchLayout)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR Copy[MAX_PATH];
    WCHAR Log[MAX_PATH];
    BOOLEAN Restore, Backup;
    DWORD cbData;
    BOOL Found = FALSE;

    if (!GetTempPathW(ARRAYSIZE(TempPath), TempPath) ||
        !GetTempFileNameW(TempPath, L"hiv", 0, Copy))
    {
        return FALSE;
    }

    if (CopyFileW(HivePath, Copy, FALSE))
    {
        RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, TRUE, FALSE, &Restore);
        RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &Backup);
        if (RegLoadKeyW(HKEY_USERS, L"LiberNTSetupDetect", Copy) == ERROR_SUCCESS)
        {
            cbData = cchLocale * sizeof(WCHAR);
            Found = RegGetValueW(HKEY_USERS, L"LiberNTSetupDetect\\Control Panel\\International", L"Locale",
                                 RRF_RT_REG_SZ, NULL, Locale, &cbData) == ERROR_SUCCESS;
            cbData = cchLayout * sizeof(WCHAR);
            if (RegGetValueW(HKEY_USERS, L"LiberNTSetupDetect\\Keyboard Layout\\Preload", L"1",
                             RRF_RT_REG_SZ, NULL, Layout, &cbData) != ERROR_SUCCESS)
            {
                *Layout = UNICODE_NULL;
            }
            RegUnLoadKeyW(HKEY_USERS, L"LiberNTSetupDetect");
        }
        RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, Backup, FALSE, &Backup);
        RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, Restore, FALSE, &Restore);
    }

    DeleteFileW(Copy);
    if (SUCCEEDED(StringCchPrintfW(Log, ARRAYSIZE(Log), L"%s.LOG1", Copy)))
        DeleteFileW(Log);
    return Found;
}

static LCID
GetFirmwareLanguage(VOID)
{
    CHAR Ascii[LOCALE_NAME_MAX_LENGTH];
    WCHAR Name[LOCALE_NAME_MAX_LENGTH];
    BOOLEAN Enabled;
    DWORD Size, Index;

    RtlAdjustPrivilege(SE_SYSTEM_ENVIRONMENT_PRIVILEGE, TRUE, FALSE, &Enabled);
    Size = GetFirmwareEnvironmentVariableW(L"PlatformLang", L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}",
                                           Ascii, sizeof(Ascii) - 1);
    RtlAdjustPrivilege(SE_SYSTEM_ENVIRONMENT_PRIVILEGE, Enabled, FALSE, &Enabled);

    for (Index = 0; Index < Size && Ascii[Index]; Index++)
        Name[Index] = (WCHAR)(UCHAR)Ascii[Index];
    Name[Index] = UNICODE_NULL;
    DPRINT1("Firmware language '%S'\n", Name);

    return Index ? LocaleNameToLCID(Name, 0) : 0;
}

static VOID
GetLocaleKeyboardLayout(
    _In_ PSETUPDATA pSetupData,
    _In_ LCID Lcid,
    _Out_writes_(cchLayout) PWSTR Layout,
    _In_ SIZE_T cchLayout)
{
    WCHAR Keyboards[256];
    PWSTR Colon, End;

    if (GetLocaleInfoW(Lcid, LOCALE_SKEYBOARDSTOINSTALL, Keyboards, ARRAYSIZE(Keyboards)) &&
        (Colon = wcschr(Keyboards, L':')) != NULL)
    {
        End = wcschr(Colon, L';');
        if (End)
            *End = UNICODE_NULL;
        StringCchCopyW(Layout, cchLayout, Colon + 1);
        if (SelectListEntryById(pSetupData->USetupData.LayoutList, Layout))
            return;
    }

    StringCchPrintfW(Layout, cchLayout, L"%08lX", (ULONG)LANGIDFROMLCID(Lcid));
}

static VOID
DetectLanguageDefaults(
    _Inout_ PSETUPDATA pSetupData)
{
    PLIST_ENTRY Entry;
    PVOLENTRY Volume;
    WCHAR Path[MAX_PATH];
    WCHAR Locale[ARRAYSIZE(pSetupData->DefaultLanguage)];
    WCHAR Layout[ARRAYSIZE(pSetupData->DefaultKBLayout)];
    LCID Lcid = 0;

    for (Entry = pSetupData->PartitionList->VolumesList.Flink;
         Entry != &pSetupData->PartitionList->VolumesList && Lcid == 0;
         Entry = Entry->Flink)
    {
        Volume = CONTAINING_RECORD(Entry, VOLENTRY, ListEntry);
        if (SUCCEEDED(StringCchPrintfW(Path, ARRAYSIZE(Path),
                                       L"\\\\?\\GLOBALROOT%s\\Windows\\System32\\config\\DEFAULT",
                                       Volume->Info.DeviceName)) &&
            ReadInstalledLanguage(Path, Locale, ARRAYSIZE(Locale), Layout, ARRAYSIZE(Layout)))
        {
            Lcid = wcstoul(Locale, NULL, 16);
            DPRINT1("Installed language %S, keyboard %S on %S\n", Locale, Layout, Volume->Info.DeviceName);
        }
    }

    if (Lcid == 0)
    {
        Lcid = GetFirmwareLanguage();
        *Layout = UNICODE_NULL;
    }
    if (Lcid == 0)
        return;

    StringCchPrintfW(Locale, ARRAYSIZE(Locale), L"%08lX", Lcid);
    if (!*Layout || !SelectListEntryById(pSetupData->USetupData.LayoutList, Layout))
        GetLocaleKeyboardLayout(pSetupData, Lcid, Layout, ARRAYSIZE(Layout));

    ApplyLanguageChoice(pSetupData, Locale, Layout);
    if (!LoadKeyboardLayoutW(pSetupData->DefaultKBLayout, KLF_ACTIVATE | KLF_SETFORPROCESS))
        DPRINT1("LoadKeyboardLayoutW(%S) failed, error %lu\n", pSetupData->DefaultKBLayout, GetLastError());
}

static BOOL
LoadSetupData(
    _Inout_ PSETUPDATA pSetupData)
{
    pSetupData->PartitionList = CreatePartitionList();
    if (!pSetupData->PartitionList)
    {
        DPRINT1("Could not enumerate available disks; failing installation\n");
        return FALSE;
    }

    pSetupData->USetupData.ComputerList = CreateComputerTypeList(pSetupData->USetupData.SetupInf);
    pSetupData->USetupData.DisplayList = CreateDisplayDriverList(pSetupData->USetupData.SetupInf);
    pSetupData->USetupData.KeyboardList = CreateKeyboardDriverList(pSetupData->USetupData.SetupInf);
    pSetupData->USetupData.LanguageList = CreateLanguageList(pSetupData->USetupData.SetupInf,
                                                             pSetupData->DefaultLanguage);

    if (!pSetupData->bUnattend)
    {
        StringCchPrintfW(pSetupData->USetupData.LocaleID, ARRAYSIZE(pSetupData->USetupData.LocaleID),
                         L"%08lx", GetUserDefaultLCID());
    }

    StringCchCopyW(pSetupData->DefaultLanguage, ARRAYSIZE(pSetupData->DefaultLanguage),
                   pSetupData->USetupData.LocaleID);
    pSetupData->SelectedLanguageId = pSetupData->DefaultLanguage;
    pSetupData->USetupData.LanguageId = (LANGID)(wcstoul(pSetupData->SelectedLanguageId, NULL, 16) & 0xFFFF);

    pSetupData->USetupData.LayoutList = CreateKeyboardLayoutList(pSetupData->USetupData.SetupInf,
                                                                 pSetupData->SelectedLanguageId,
                                                                 pSetupData->DefaultKBLayout);
    if (!pSetupData->bUnattend)
        GetKeyboardLayoutNameW(pSetupData->DefaultKBLayout);

    GenerateComputerName(pSetupData->ComputerName);
    pSetupData->TimeZoneIndex = (ULONG)-1;
    GetTimeZoneListIndex(&pSetupData->TimeZoneIndex);
    pSetupData->AutoDaylight = TRUE;
    if (pSetupData->bUnattend)
        LoadUnattendedAccountSettings(pSetupData);

    SelectListEntryById(pSetupData->USetupData.LanguageList, pSetupData->DefaultLanguage);
    SelectListEntryById(pSetupData->USetupData.LayoutList,
                        pSetupData->bUnattend ? pSetupData->DefaultLanguage : pSetupData->DefaultKBLayout);
    if (!pSetupData->bUnattend)
        DetectLanguageDefaults(pSetupData);

    return TRUE;
}

static ULONG
CreateChoicesFromList(
    _In_opt_ PGENERIC_LIST List,
    _In_ BOOL LocaleNames,
    _Out_ PSETUP_CHOICE* Choices)
{
    PGENERIC_LIST_ENTRY Entry;
    PSETUP_CHOICE Items;
    ULONG Total, Count = 0, Index;

    *Choices = NULL;
    Total = List ? GetNumberOfListEntries(List) : 0;
    if (Total == 0)
        return 0;

    Items = HeapAlloc(ProcessHeap, HEAP_ZERO_MEMORY, Total * sizeof(*Items));
    if (!Items)
        return 0;

    for (Entry = GetFirstListEntry(List); Entry && Count < Total; Entry = GetNextListEntry(Entry))
    {
        PGENENTRY Data = (PGENENTRY)GetListEntryData(Entry);

        if (!Data || !Data->Id)
            continue;
        for (Index = 0; Index < Count; Index++)
        {
            if (_wcsicmp(Items[Index].Id, Data->Id) == 0)
                break;
        }
        if (Index < Count)
            continue;

        StringCchCopyW(Items[Count].Id, ARRAYSIZE(Items[Count].Id), Data->Id);
        if (!LocaleNames ||
            !GetLocaleInfoW(wcstoul(Data->Id, NULL, 16), LOCALE_SLOCALIZEDDISPLAYNAME,
                            Items[Count].Name, ARRAYSIZE(Items[Count].Name)))
        {
            StringCchCopyW(Items[Count].Name, ARRAYSIZE(Items[Count].Name), Data->Value ? Data->Value : Data->Id);
        }
        Count++;
    }

    *Choices = Items;
    return Count;
}

VOID
LoadLanguageChoices(
    _Inout_ PSETUPDATA pSetupData)
{
    if (pSetupData->Locales)
        HeapFree(ProcessHeap, 0, pSetupData->Locales);
    if (pSetupData->Layouts)
        HeapFree(ProcessHeap, 0, pSetupData->Layouts);

    pSetupData->LocaleCount = CreateChoicesFromList(pSetupData->USetupData.LanguageList, TRUE,
                                                    &pSetupData->Locales);
    pSetupData->LayoutCount = CreateChoicesFromList(pSetupData->USetupData.LayoutList, FALSE,
                                                    &pSetupData->Layouts);
}

VOID
ApplyLanguageChoice(
    _Inout_ PSETUPDATA pSetupData,
    _In_ PCWSTR LocaleId,
    _In_ PCWSTR LayoutId)
{
    WCHAR Locale[ARRAYSIZE(pSetupData->DefaultLanguage)];
    WCHAR Layout[ARRAYSIZE(pSetupData->DefaultKBLayout)];

    StringCchCopyW(Locale, ARRAYSIZE(Locale), LocaleId);
    StringCchCopyW(Layout, ARRAYSIZE(Layout), LayoutId);

    if (SelectListEntryById(pSetupData->USetupData.LanguageList, Locale))
    {
        StringCchCopyW(pSetupData->DefaultLanguage, ARRAYSIZE(pSetupData->DefaultLanguage), Locale);
        StringCchCopyW(pSetupData->USetupData.LocaleID, ARRAYSIZE(pSetupData->USetupData.LocaleID), Locale);
        pSetupData->SelectedLanguageId = pSetupData->DefaultLanguage;
        pSetupData->USetupData.LanguageId = (LANGID)(wcstoul(Locale, NULL, 16) & 0xFFFF);
    }

    if (SelectListEntryById(pSetupData->USetupData.LayoutList, Layout))
        StringCchCopyW(pSetupData->DefaultKBLayout, ARRAYSIZE(pSetupData->DefaultKBLayout), Layout);

    DPRINT1("Setup language %S, keyboard %S\n", pSetupData->DefaultLanguage, pSetupData->DefaultKBLayout);
}

static DWORD
CALLBACK
HotkeyThread(
    LPVOID Parameter)
{
    ATOM Hotkey = GlobalAddAtomW(L"Setup Shift+F10 Hotkey");
    MSG msg;

    if (!RegisterHotKey(NULL, Hotkey, MOD_SHIFT, VK_F10))
        DPRINT1("RegisterHotKey failed with %lu\n", GetLastError());

    while (GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.hwnd == NULL && msg.message == WM_HOTKEY && msg.wParam == Hotkey)
        {
            WCHAR CmdLine[] = L"cmd.exe";
            STARTUPINFOW si = { sizeof(si) };
            PROCESS_INFORMATION pi;

            if (CreateProcessW(NULL, CmdLine, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi))
            {
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
        }
    }

    UnregisterHotKey(NULL, Hotkey);
    GlobalDeleteAtom(Hotkey);
    return 0;
}

static DECLSPEC_NORETURN VOID
SetupLibMissing(
    _In_ PCWSTR DllName)
{
    WCHAR Text[MAX_PATH + 128];

    LoadPrintfW(Text, ARRAYSIZE(Text), IDS_SETUPLIB_MISSING, DllName);
    SetupMessage(NULL, TD_ERROR_ICON, TDCBF_CLOSE_BUTTON, IDCLOSE, NULL, Text);
    ExitProcess(ERROR_MOD_NOT_FOUND);
}

static FARPROC
WINAPI
SetupDelayHook(
    unsigned dliNotify,
    PDelayLoadInfo pdli)
{
    WCHAR DllPath[MAX_PATH];
    HMODULE Module;
    PWCHAR Name;
    DWORD Length;

    ASSERT(pdli != NULL);
    ASSERT(pdli->szDll != NULL);

    if (dliNotify == dliNotePreLoadLibrary && _stricmp(pdli->szDll, "setuplib.dll") == 0)
    {
        Length = GetModuleFileNameW(NULL, DllPath, ARRAYSIZE(DllPath));
        if (Length && Length < ARRAYSIZE(DllPath) && (Name = wcsrchr(DllPath, L'\\')) != NULL &&
            SUCCEEDED(StringCchCopyW(Name, ARRAYSIZE(DllPath) - (Name - DllPath), L"\\system32\\setuplib.dll")))
        {
            Module = LoadLibraryW(DllPath);
            if (!Module)
                SetupLibMissing(DllPath);
            return (FARPROC)Module;
        }
    }
    else if (dliNotify == dliFailLoadLib)
    {
        if (!MultiByteToWideChar(CP_ACP, 0, pdli->szDll, -1, DllPath, ARRAYSIZE(DllPath)))
            DllPath[0] = UNICODE_NULL;
        SetupLibMissing(DllPath);
    }

    return NULL;
}

PfnDliHook __pfnDliNotifyHook2 = SetupDelayHook;
PfnDliHook __pfnDliFailureHook2 = SetupDelayHook;

static BOOL
IsStartedFromImageRoot(VOID)
{
    WCHAR Path[MAX_PATH];
    PWCHAR Name;
    DWORD Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));

    return Length && Length < ARRAYSIZE(Path) && (Name = wcsrchr(Path, L'\\')) != NULL &&
           SUCCEEDED(StringCchCopyW(Name, ARRAYSIZE(Path) - (Name - Path), L"\\loader\\media.bcd")) &&
           GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
IsSetupAlreadyRunning(
    _In_ HINSTANCE hInstance)
{
    WCHAR Caption[128];
    HANDLE hMutex;
    HWND hWnd;

    hMutex = CreateMutexW(NULL, FALSE, L"Global\\__LiberNT_Setup__");
    if (!hMutex && GetLastError() == ERROR_PATH_NOT_FOUND)
        hMutex = CreateMutexW(NULL, FALSE, L"__LiberNT_Setup__");
    if (!hMutex || GetLastError() != ERROR_ALREADY_EXISTS)
        return FALSE;

    if (LoadStringW(hInstance, IDS_CAPTION, Caption, ARRAYSIZE(Caption)) &&
        (hWnd = FindWindowW(L"#32770", Caption)) != NULL)
    {
        hWnd = GetLastActivePopup(hWnd);
        ShowWindow(hWnd, SW_SHOWNA);
        SwitchToThisWindow(hWnd, TRUE);
    }

    CloseHandle(hMutex);
    return TRUE;
}

static VOID
RestartComputer(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE hToken;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &hToken))
    {
        Privileges.PrivilegeCount = 1;
        Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &Privileges.Privileges[0].Luid))
            AdjustTokenPrivileges(hToken, FALSE, &Privileges, 0, NULL, NULL);
        CloseHandle(hToken);
    }

    ExitWindowsEx(EWX_REBOOT, SHTDN_REASON_MAJOR_OPERATINGSYSTEM |
                              SHTDN_REASON_MINOR_INSTALLATION |
                              SHTDN_REASON_FLAG_PLANNED);
}


/*
 * Development hook: load the F2FS driver from the installation media into the live environment.
 *
 * The live image boots from a RAM disk without the driver, so a volume formatted as F2FS could not be
 * mounted to receive the installation.  Registering the service through the service control manager in the
 * (in-RAM) registry and starting it is enough for the running session; nothing is persisted.
 */
/* User-mode ntdll registry and driver entry points the setup uses below; the wizard's headers do not
 * declare them, and an implicit declaration of these shapes is not acceptable. */
NTSYSAPI NTSTATUS NTAPI NtLoadDriver(PUNICODE_STRING DriverServiceName);

/*
 * Registers the F2FS driver the way the kernel wants to find it, then asks the kernel to load it.
 *
 * `NtLoadDriver` resolves its image through a service key: the kernel reads
 * `HKLM\System\CurrentControlSet\Services\<name>\ImagePath` itself.  The live image has no Service Control
 * Manager at all (`OpenSCManagerW` -> ERROR_PATH_NOT_FOUND, measured), which is why every SCM attempt answered
 * `0x61`: nothing had registered the key.  The live hive is in RAM and writable, so the key is created here and
 * the load retried.  A driver that loads brings the F2FS volume up **mounted**, which is what the installer
 * needs before it can select the volume at all.  F2FS_REGISTER_AND_LOAD
 */
#if DBG
/*
 * Whether the driver's volume device exists: a successful open of `\\Device\\F2fsVolume0` means the kernel has
 * the driver loaded and bound a volume.  Used only for the load report above.
 */
static
BOOLEAN
OpenF2fsVolumeProbe(VOID)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"\\Device\\F2fsVolume0");
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Handle, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &Iosb,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (NT_SUCCESS(Status))
    {
        CloseHandle(Handle);
        return TRUE;
    }
    return FALSE;
}
#endif

/*
 * `NtLoadDriver` requires SeLoadDriverPrivilege; without it the call answers STATUS_PRIVILEGE_NOT_HELD and the
 * driver is never touched (which is what a report of `0x00000061` looks like once the severity bits are lost).
 * The privilege is enabled for this process before the call and the outcome is reported, so the next failure is
 * a different number rather than the same one.
 */
static
VOID
EnableLoadDriverPrivilege(VOID)
{
    HANDLE Token = NULL;
    TOKEN_PRIVILEGES Privileges;
    LUID Luid;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
        return;
    if (LookupPrivilegeValueW(NULL, L"SeLoadDriverPrivilege", &Luid))
    {
        Privileges.PrivilegeCount = 1;
        Privileges.Privileges[0].Luid = Luid;
        Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL);
    }
    CloseHandle(Token);
}

static ULONG
RegisterAndLoadF2fsDriver(
    _In_ PCWSTR ServiceName,
    _In_ PCWSTR ImagePath)
{
    WCHAR KeyPath[300];
    WCHAR Path[300];
    HKEY Key = NULL;
    DWORD Disposition = 0;
    DWORD Type = 1, Start = 3, ErrorControl = 1;
    LONG Error;
    NTSTATUS Status;
    UNICODE_STRING DriverPath;

    /*
     * The registry side uses the Win32 API on purpose: this binary already writes the fmifs provider key that
     * way, so the path is known to work here, while the hand-declared `NtCreateKey`/`NtSetValueKey` pair
     * answered `0x61` for the second attempt as well as the first -- a status of 0x61 is not a registry error
     * at all, which is what a wrong prototype looks like.
     */
    StringCchPrintfW(KeyPath, ARRAYSIZE(KeyPath),
                     L"SYSTEM\\CurrentControlSet\\Services\\%s", ServiceName);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, KeyPath, 0, NULL, REG_OPTION_VOLATILE,
                            KEY_ALL_ACCESS, NULL, &Key, &Disposition);
    if (Error != ERROR_SUCCESS)
        return (ULONG)Error;

    {
        UNICODE_STRING Value;
        Value.Buffer = (PWSTR)ImagePath;
        Value.Length = (USHORT)(wcslen(ImagePath) * sizeof(WCHAR));
        Value.MaximumLength = Value.Length;
        Error = RegSetValueExW(Key, L"ImagePath", 0, REG_EXPAND_SZ, (const BYTE *)ImagePath,
                               Value.Length + sizeof(WCHAR));
    }
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, L"Type", 0, REG_DWORD, (const BYTE *)&Type, sizeof(Type));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, L"Start", 0, REG_DWORD, (const BYTE *)&Start, sizeof(Start));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, L"ErrorControl", 0, REG_DWORD, (const BYTE *)&ErrorControl,
                               sizeof(ErrorControl));
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS)
        return (ULONG)Error;

    EnableLoadDriverPrivilege();

    StringCchPrintfW(Path, ARRAYSIZE(Path),
                     L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\%s", ServiceName);
    RtlInitUnicodeString(&DriverPath, Path);
    Status = NtLoadDriver(&DriverPath);
    return (ULONG)Status;
}

int WINAPI
wWinMain(
    HINSTANCE hInst,
    HINSTANCE hPrevInstance,
    LPWSTR lpszCmdLine,
    int nCmdShow)
{
    INITCOMMONCONTROLSEX iccx;
    HANDLE hHotkeyThread;
    HRESULT hrCom;
    ULONG Error;
    ULONG UpgradeResult = ERROR_GEN_FAILURE;

    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    SetupData.bUpgradeOnly = (wcsstr(lpszCmdLine, L"/upgrade") != NULL);
    if (IsSetupAlreadyRunning(hInst))
        return SetupData.bUpgradeOnly ? ERROR_ALREADY_EXISTS : 0;

    /*
     * Bring the F2FS driver up in the live session before anything looks at a disk: a volume the kernel has not
     * mounted cannot be selected by the installer.  The service key is created in the in-RAM registry and
     * `NtLoadDriver` is called on it.  A failure is not fatal: the driver may already have been loaded from the
     * boot hive (boot/bootdata/hivesys.inf), and the load report is a debug channel, not something a user reads.
     */
    {
        static const WCHAR *Images[] =
        {
            L"\\SystemRoot\\system32\\drivers\\f2fs.sys",
            L"\\??\\C:\\reactos\\system32\\drivers\\f2fs.sys",
        };
        UINT Index;
        ULONG Status = 0;

        for (Index = 0; Index < ARRAYSIZE(Images); Index++)
        {
            Status = RegisterAndLoadF2fsDriver(L"f2fs", Images[Index]);
            DPRINT1("f2fs.sys: NtLoadDriver(%S) -> 0x%08lx\n", Images[Index], Status);
            if (Status == 0)
                break;
        }
#if DBG
        DPRINT1("f2fs.sys: volume device present: %s\n", OpenF2fsVolumeProbe() ? "yes" : "no");
#endif
    }

    ProcessHeap = GetProcessHeap();
    SetupData.hInstance = hInst;

    iccx.dwSize = sizeof(iccx);
    iccx.dwICC = ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_UPDOWN_CLASS | ICC_BAR_CLASSES;
    InitCommonControlsEx(&iccx);

    if (HostIsWindows())
    {
        Error = (ULONG)RunHostSetup(&SetupData, lpszCmdLine);
        if (SetupData.bMustReboot)
            RestartComputer();
        return (int)Error;
    }

    /* TODO: upgrade the running installation from the image instead of sending the user to LiberNT Update */
    if (IsStartedFromImageRoot())
    {
        SetupMessage(NULL, TD_INFORMATION_ICON, TDCBF_CLOSE_BUTTON, IDCLOSE, NULL,
                     MAKEINTRESOURCEW(IDS_SETUP_ON_LIBERNT));
        return ERROR_NOT_SUPPORTED;
    }

    Error = InitializeSetup(&SetupData.USetupData, NULL, &SpFileExports, &SpInfExports);
    if (Error != ERROR_SUCCESS)
    {
        SetupMessage(NULL, TD_ERROR_ICON, TDCBF_CLOSE_BUTTON, IDCLOSE,
                     MAKEINTRESOURCEW(IDS_INSTALL_FAILED), MAKEINTRESOURCEW(IDS_NO_TXTSETUP_SIF));
        goto Quit;
    }

    SetupData.bUnattend = CheckUnattendedSetup(&SetupData.USetupData);
    if (!LoadSetupData(&SetupData))
        goto Quit;
    PlanPreparedInstall(&SetupData);
    SetSetupLanguage(SetupData.DefaultLanguage);

    if (wcsstr(lpszCmdLine, L"--selftest") || SetupData.USetupData.SelfTest)
    {
        Error = RunSetupSelfTest(&SetupData);
        FinishSetup(&SetupData.USetupData);
        return (int)Error;
    }

    if ((SetupData.bUpgradeOnly || SetupData.USetupData.Upgrade) && FindUpgradeTargets(&SetupData) == 0)
    {
        DPRINT1("No LiberNT installation to upgrade\n");
        FinishSetup(&SetupData.USetupData);
        return ERROR_NOT_FOUND;
    }
    if (SetupData.bUnattend && SetupData.USetupData.Upgrade && !SelectUnattendedUpgrade(&SetupData))
    {
        DPRINT1("The LiberNT installation cannot be upgraded unattended\n");
        FinishSetup(&SetupData.USetupData);
        return ERROR_NOT_READY;
    }

    hHotkeyThread = CreateThread(NULL, 0, HotkeyThread, NULL, 0, NULL);
    hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    RunSetupWizard(&SetupData);
    UpgradeResult = !SetupData.bUpgrade ? ERROR_CANCELLED : SetupData.bInstalled ? ERROR_SUCCESS : ERROR_INSTALL_FAILURE;

    if (SUCCEEDED(hrCom))
        CoUninitialize();
    if (hHotkeyThread)
    {
        PostThreadMessageW(GetThreadId(hHotkeyThread), WM_QUIT, 0, 0);
        CloseHandle(hHotkeyThread);
    }

Quit:
    FinishSetup(&SetupData.USetupData);
    if (SetupData.bMustReboot)
        RestartComputer();
    return SetupData.bUpgradeOnly ? (int)UpgradeResult : 0;
}
