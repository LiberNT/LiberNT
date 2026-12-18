/*
 * PROJECT:     LiberNT Robocopy
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copies folders, only what changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "robocopy.h"

#define RC_TICKS_PER_MINUTE 600000000ULL

static BOOL
RcHasPrivilege(_In_ PCWSTR Name)
{
    RcEnablePrivilege(Name);
    return GetLastError() == ERROR_SUCCESS;
}

static BOOL
RcCheckOptions(VOID)
{
    if (Options.On[OptMt] && Options.On[OptIpg])
    {
        RcPrintResource(IDS_MT_IPG);
        return FALSE;
    }
    if (Options.On[OptLfsm] && (Options.On[OptMt] || Options.On[OptEfsraw]))
    {
        RcPrintResource(IDS_MT_LFSM);
        return FALSE;
    }
    if (Options.On[OptMt] && Options.On[OptEfsraw])
    {
        RcPrintResource(IDS_MT_EFSRAW);
        return FALSE;
    }
    return TRUE;
}

static BOOL
RcTakePrivileges(VOID)
{
    BOOL Backup = RcHasPrivilege(SE_BACKUP_NAME);

    if (!(RcHasPrivilege(SE_RESTORE_NAME) && Backup) && (Options.On[OptBackup] || Options.On[OptRestartBackup]))
    {
        RcPrintResource(IDS_NO_BACKUP_RIGHT);
        return FALSE;
    }
    if ((Options.CopyFlags & COPY_AUDITING) && !RcHasPrivilege(SE_SECURITY_NAME))
    {
        RcPrintResource(IDS_NO_AUDIT_RIGHT);
        return FALSE;
    }
    if (Options.CopyFlags & COPY_OWNER)
        RcEnablePrivilege(SE_TAKE_OWNERSHIP_NAME);
    if (Options.On[OptSl])
        RcEnablePrivilege(SE_CREATE_SYMBOLIC_LINK_NAME);
    return TRUE;
}

static BOOL
RcGetVolumeRoot(_In_ PCWSTR Path, _Out_writes_(Size) PWSTR Root, _In_ DWORD Size)
{
    PCWSTR End = Path + 2;

    if (GetVolumePathNameW(Path, Root, Size))
        return TRUE;
    if (wcsncmp(Path, L"\\\\", 2))
        return FALSE;
    End += wcscspn(End, L"\\");
    if (*End)
        End += 1 + wcscspn(End + 1, L"\\");
    return _snwprintf(Root, Size, L"%.*s\\", (int)(End - Path), Path) > 0;
}

static WCHAR
RcFolderMark(_In_opt_ PCWSTR Path, _In_ UINT Verb)
{
    DWORD Error = ERROR_SUCCESS, Flags;
    WCHAR *Root;
    SIZE_T Size;

    if (!Path)
        return L'-';
    Size = wcslen(Path) + 2;
    Root = RcAlloc(Size * sizeof(WCHAR));
    if (!RcGetVolumeRoot(Path, Root, (DWORD)Size) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, NULL, 0))
    {
        Error = GetLastError();
    }
    free(Root);
    if (!Error)
        return L':';
    RcPrintError(Error, Verb, Path);
    RcWrite(L"\n");
    return L'=';
}

static VOID
RcPrintList(_In_ UINT Title, _In_ const RC_LIST *List)
{
    ULONG Index;

    if (!List->Count)
        return;
    RcPrintResource(Title, List->Items[0]);
    for (Index = 1; Index < List->Count; ++Index)
        RcPrint(L"\t    %s\n", List->Items[Index]);
    RcWrite(L"\t    \n");
}

static VOID
RcPrintHeader(_In_ BOOL Complete)
{
    static PWSTR All[] = { L"*.*" };
    static const RC_LIST Everything = { All, 1 };
    WCHAR Source = L'-', Dest = L'-';

    RcPrintResource(IDS_BANNER);
    RcPrintTime(IDS_STARTED);
    if (Complete && !Options.On[OptQuit])
    {
        Source = RcFolderMark(Options.Source, IDS_VERB_SOURCE_FS);
        Dest = RcFolderMark(Options.Dest, IDS_VERB_DEST_FS);
    }
    RcPrintResource(IDS_SOURCE, Source, Options.Source ? Options.Source : L"");
    RcPrintResource(IDS_DEST, Dest, Options.Dest ? Options.Dest : L"");
    if (Complete)
    {
        RcPrintList(IDS_FILES, Options.Files.Count ? &Options.Files : &Everything);
        RcPrintList(IDS_EXC_FILES, &Options.ExcludedFiles);
        RcPrintList(IDS_EXC_DIRS, &Options.ExcludedDirs);
    }
    else
    {
        RcPrintResource(IDS_FILES, L"");
    }
    RcPrintOptionsLine(Complete);
    RcPrintResource(IDS_RULE);
}

VOID
RcWaitForHours(VOID)
{
    ULONG Now, Wait;
    SYSTEMTIME Time;
    BOOL Open;

    if (!Options.On[OptRh])
        return;
    GetLocalTime(&Time);
    Now = Time.wHour * 100 + Time.wMinute;
    if (Options.HoursFrom < Options.HoursUntil)
        Open = Now >= Options.HoursFrom && Now < Options.HoursUntil;
    else
        Open = Now >= Options.HoursFrom || Now < Options.HoursUntil;
    if (Open)
        return;
    Wait = (Options.HoursFrom / 100 * 60 + Options.HoursFrom % 100 + 24 * 60 - Time.wHour * 60 - Time.wMinute) %
           (24 * 60);
    RcLock();
    RcPrintResource(IDS_HOURS, Time.wHour, Time.wMinute, Options.HoursFrom / 100, Options.HoursFrom % 100);
    Sleep(Wait * 60000 - Time.wSecond * 1000 - Time.wMilliseconds);
    RcPrintResource(IDS_HOURS_DONE);
    RcUnlock();
}

static ULONG
RcCountChanges(_In_reads_bytes_(Size) const VOID *Buffer, _In_ DWORD Size)
{
    const FILE_NOTIFY_INFORMATION *Change = Buffer;
    ULONG Count = 1;

    if (!Size)
        return 1;
    for (; Change->NextEntryOffset; ++Count)
        Change = (const FILE_NOTIFY_INFORMATION *)((const UCHAR *)Change + Change->NextEntryOffset);
    return Count;
}

static BOOL
RcWaitForChanges(VOID)
{
    const DWORD Filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_ATTRIBUTES |
                         FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SECURITY;
    ULONG Minutes = Options.On[OptMot] ? Options.Number[OptMot] : 1;
    ULONG Changes = Options.On[OptMon] ? Options.Number[OptMon] : 1;
    ULONGLONG Start = RcTicks(), Elapsed;
    DWORD Size, Wait, Buffer[0x1000];
    PWSTR System = RcSystemPath(Options.Source);
    OVERLAPPED Overlapped = { 0 };
    ULONG Seen = 0;
    HANDLE Folder;
    BOOL Success;

    RcPrintResource(IDS_MONITOR, Minutes, Changes);
    Folder = CreateFileW(System, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    free(System);
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Success = Folder != INVALID_HANDLE_VALUE && Overlapped.hEvent;
    while (Success)
    {
        ResetEvent(Overlapped.hEvent);
        Success = ReadDirectoryChangesW(Folder, Buffer, sizeof(Buffer), Options.On[OptSubfolders], Filter, NULL,
                                        &Overlapped, NULL);
        while (Success)
        {
            Elapsed = RcTicks() - Start;
            if (Seen >= Changes && Elapsed >= Minutes * RC_TICKS_PER_MINUTE)
                break;
            Wait = INFINITE;
            if (Elapsed < Minutes * RC_TICKS_PER_MINUTE)
                Wait = (DWORD)min((Minutes * RC_TICKS_PER_MINUTE - Elapsed) / 10000 + 1, INFINITE - 1);
            if (WaitForSingleObject(Overlapped.hEvent, Wait) == WAIT_OBJECT_0)
            {
                Success = GetOverlappedResult(Folder, &Overlapped, &Size, FALSE);
                if (Success)
                    Seen += RcCountChanges(Buffer, Size);
                break;
            }
        }
        if (Seen >= Changes && RcTicks() - Start >= Minutes * RC_TICKS_PER_MINUTE)
            break;
    }
    Size = Success ? ERROR_SUCCESS : GetLastError();
    if (Folder != INVALID_HANDLE_VALUE)
    {
        if (CancelIo(Folder))
            GetOverlappedResult(Folder, &Overlapped, &Wait, TRUE);
        CloseHandle(Folder);
    }
    if (Overlapped.hEvent)
        CloseHandle(Overlapped.hEvent);
    if (Success)
    {
        RcPrintResource(IDS_MONITOR_DONE, (ULONG)((RcTicks() - Start) / RC_TICKS_PER_MINUTE), Seen);
        return TRUE;
    }
    RcWrite(L"\n");
    RcPrintError(Size, IDS_VERB_SOURCE, Options.Source);
    return FALSE;
}

static int
RcRunPass(VOID)
{
    ULONGLONG Start = RcTicks();
    int Code = 0;

    RcWaitForHours();
    if (!RcCopyTree())
        return RC_FATAL;
    if (Options.Threads)
        Stats.Ticks[CountCopied] = RcTicks() - Start;
    if (!Options.On[OptNjs])
        RcPrintSummary(RcTicks() - Start);
    if (Stats.Files[CountCopied])
        Code |= RC_COPIED;
    if (Stats.Files[CountExtras] || Stats.Dirs[CountExtras])
        Code |= RC_EXTRAS;
    if (Stats.Files[CountMismatch] || Stats.Dirs[CountMismatch])
        Code |= RC_MISMATCH;
    if (Stats.Files[CountFailed] || Stats.Dirs[CountFailed])
        Code |= RC_FAILED;
    return Code;
}

static int
RcRun(VOID)
{
    int Code = 0, Pass;

    if (Options.On[OptSave] && !RcSaveJob())
        return RC_FATAL;
    if (Options.On[OptQuit])
    {
        RcPrintResource(IDS_QUITTING);
        return 0;
    }
    if (!Options.Source || !Options.Dest)
    {
        RcPrintResource(Options.Source ? IDS_NO_DEST : IDS_NO_SOURCE);
        RcPrintResource(IDS_SIMPLE_USAGE);
        return RC_FATAL;
    }
    if (!RcTakePrivileges() || !RcOpenRoots())
        return RC_FATAL;
    if (!RcCheckOptions())
    {
        RcPrintResource(IDS_SIMPLE_USAGE);
        return RC_FATAL;
    }
    do
    {
        Pass = RcRunPass();
        Code |= Pass;
    } while (Pass != RC_FATAL && (Options.On[OptMon] || Options.On[OptMot]) && RcWaitForChanges() &&
             RcOpenRoots());
    return Pass == RC_FATAL ? RC_FATAL : Code;
}

int
wmain(int Count, WCHAR **Arguments)
{
    int Bad;

    RcInitializeOptions();
    if (Count < 2)
    {
        RcPrintResource(IDS_BANNER);
        RcPrintTime(IDS_STARTED);
        RcPrintResource(IDS_SIMPLE_USAGE);
        return RC_FATAL;
    }
    if (!wcscmp(Arguments[1], L"/?") || !wcscmp(Arguments[1], L"-?"))
    {
        RcPrintResource(IDS_BANNER);
        RcPrintTime(IDS_STARTED);
        RcPrintUsage();
        return RC_FATAL;
    }
    if (!RcParseCommandLine(Count, Arguments, &Bad))
    {
        RcPrintHeader(FALSE);
        RcPrintResource(IDS_BAD_PARAMETER, Bad, Arguments[Bad]);
        RcPrintResource(IDS_SIMPLE_USAGE);
        return RC_FATAL;
    }
    if (Options.On[OptReg])
        RcSaveDefaults();
    if (Options.On[OptNjh])
        RcWrite(L"\n");
    else
        RcPrintHeader(TRUE);
    return RcRun();
}
