/*
 * PROJECT:     LiberNT Robocopy
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Walks the folders and decides what to copy, skip and delete
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "robocopy.h"

#define RC_LISTING_SIZE 0x10000
#define RC_QUEUE_LIMIT 4096
#define RC_SECOND 10000000LL
#define RC_DAY (24 * 60 * 60 * RC_SECOND)
#define RC_PERCENT_DETAIL (10ULL * RC_MEGABYTE)
#define RC_COMPARED_ATTRIBUTES                                                                                         \
    (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE |                \
     FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED)

/* In the order of the IDS_FILE_, IDS_COPY_ and IDS_FIX_ texts, which is also the order of the list */
typedef enum _RC_REASON
{
    ReasonJunction,
    ReasonNamed,
    ReasonArchive,
    ReasonAttribute,
    ReasonLarge,
    ReasonSmall,
    ReasonTooOld,
    ReasonTooNew,
    ReasonLonely,
    ReasonNewer,
    ReasonOlder,
    ReasonChanged,
    ReasonTweaked,
    ReasonModified,
    ReasonSame,
    ReasonCount,
    ReasonCopy = ReasonCount
} RC_REASON;

typedef struct _RC_ENTRY
{
    PWSTR Name;
    PWSTR DestName;
    RC_INFO Info;
    struct _RC_ENTRY *Peer;
    RC_REASON Class;
    RC_REASON Reason;
    BOOL Directory;
    ULONG LinkTag;
} RC_ENTRY, *PRC_ENTRY;

typedef struct _RC_FOLDER
{
    PRC_ENTRY Entries;
    ULONG Count;
    ULONG Capacity;
} RC_FOLDER, *PRC_FOLDER;

typedef struct _RC_FINISH
{
    struct _RC_FINISH *Next;
    PWSTR Source;
    PWSTR Dest;
    RC_INFO Info;
    BOOL New;
    BOOL Link;
} RC_FINISH, *PRC_FINISH;

typedef struct _RC_VISIT
{
    PCWSTR Source;
    PCWSTR Dest;
    RC_INFO Info;
    BOOL New;
    BOOL Created;
    BOOL Link;
    ULONG Level;
} RC_VISIT, *PRC_VISIT;

RC_STATS Stats;

static LONGLONG Oldest[2], Newest[2];
static RC_VISIT Root;
static SRWLOCK QueueLock = SRWLOCK_INIT;
static CONDITION_VARIABLE QueueFilled = CONDITION_VARIABLE_INIT;
static CONDITION_VARIABLE QueueDrained = CONDITION_VARIABLE_INIT;
static PRC_JOB QueueHead, QueueTail, RetryHead, *RetryTail = &RetryHead;
static ULONG QueueLength;
static BOOL QueueClosed;
static PRC_FINISH FinishHead, *FinishTail = &FinishHead;
static HANDLE Threads[RC_MAX_THREADS];

static BOOL RcVisitFolder(_Inout_ PRC_VISIT Visit);

static BOOL
RcMatchPart(_In_ PCWSTR Mask, _In_ PCWSTR MaskEnd, _In_ PCWSTR Name)
{
    PCWSTR Star = NULL, Resume = NULL;

    while (*Name)
    {
        if (Mask < MaskEnd && *Mask == L'*')
        {
            Star = ++Mask;
            Resume = Name;
        }
        else if (Mask < MaskEnd && (*Mask == L'?' || towupper(*Mask) == towupper(*Name)))
        {
            ++Mask;
            ++Name;
        }
        else if (Star)
        {
            Mask = Star;
            Name = ++Resume;
        }
        else
        {
            return FALSE;
        }
    }
    while (Mask < MaskEnd && *Mask == L'*')
        ++Mask;
    return Mask == MaskEnd;
}

static BOOL
RcMatchName(_In_ PCWSTR Mask, _In_ PCWSTR Name)
{
    SIZE_T Length = wcslen(Mask);

    if (RcMatchPart(Mask, Mask + Length, Name))
        return TRUE;
    if (wcschr(Name, L'.'))
        return FALSE;
    if (Length >= 2 && !wcscmp(Mask + Length - 2, L".*"))
        return RcMatchPart(Mask, Mask + Length - 2, Name);
    return Length >= 1 && Mask[Length - 1] == L'.' && RcMatchPart(Mask, Mask + Length - 1, Name);
}

static BOOL
RcIsSelected(_In_ PCWSTR Name)
{
    ULONG Index;

    if (Options.AllFiles)
        return TRUE;
    for (Index = 0; Index < Options.Files.Count; ++Index)
    {
        if (RcMatchName(Options.Files.Items[Index], Name))
            return TRUE;
    }
    return FALSE;
}

static BOOL
RcIsExcluded(_In_ const RC_LIST *List, _In_ PCWSTR Folder, _In_ PCWSTR Name)
{
    SIZE_T Prefix = wcslen(Folder), Length;
    ULONG Index;
    PCWSTR Item;

    for (Index = 0; Index < List->Count; ++Index)
    {
        Item = List->Items[Index];
        if (!wcschr(Item, L'\\'))
        {
            if (RcMatchName(Item, Name))
                return TRUE;
            continue;
        }
        Length = wcslen(Item);
        if (Length && Item[Length - 1] == L'\\')
            --Length;
        if (Length == Prefix + wcslen(Name) && !_wcsnicmp(Item, Folder, Prefix) &&
            !_wcsnicmp(Item + Prefix, Name, Length - Prefix))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static int __cdecl
RcCompareEntries(const void *First, const void *Second)
{
    return CompareStringOrdinal(((const RC_ENTRY *)First)->Name, -1, ((const RC_ENTRY *)Second)->Name, -1, TRUE) -
           CSTR_EQUAL;
}

static VOID
RcFreeFolder(_Inout_ PRC_FOLDER Folder)
{
    ULONG Index;

    for (Index = 0; Index < Folder->Count; ++Index)
    {
        free(Folder->Entries[Index].Name);
        free(Folder->Entries[Index].DestName);
    }
    free(Folder->Entries);
    ZeroMemory(Folder, sizeof(*Folder));
}

static PRC_ENTRY
RcAddEntry(_Inout_ PRC_FOLDER Folder, _In_ PCWSTR Name, _In_ ULONG Length)
{
    PRC_ENTRY Entries, Entry;

    if (!wcsncmp(Name, L".", Length) || !wcsncmp(Name, L"..", Length))
        return NULL;
    if (Folder->Count == Folder->Capacity)
    {
        Folder->Capacity = Folder->Capacity ? Folder->Capacity * 2 : 32;
        Entries = realloc(Folder->Entries, Folder->Capacity * sizeof(*Entries));
        if (!Entries)
            ExitProcess(RC_FATAL);
        Folder->Entries = Entries;
    }
    Entry = &Folder->Entries[Folder->Count++];
    ZeroMemory(Entry, sizeof(*Entry));
    Entry->Name = RcFormat(L"%.*s", (int)Length, Name);
    return Entry;
}

static VOID
RcSetLinkTag(_Inout_ PRC_ENTRY Entry, _In_ ULONG Tag)
{
    if (!(Entry->Info.Attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return;
    if (Tag == IO_REPARSE_TAG_SYMLINK || Tag == IO_REPARSE_TAG_MOUNT_POINT)
        Entry->LinkTag = Tag;
}

static DWORD
RcListByName(_In_ PCWSTR System, _Inout_ PRC_FOLDER Folder)
{
    PWSTR Pattern = RcFormat(L"%s\\*", System);
    WIN32_FIND_DATAW Data;
    HANDLE Find = FindFirstFileW(Pattern, &Data);
    PRC_ENTRY Entry;
    DWORD Error;

    free(Pattern);
    if (Find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : GetLastError();
    do
    {
        Entry = RcAddEntry(Folder, Data.cFileName, (ULONG)wcslen(Data.cFileName));
        if (!Entry)
            continue;
        if (*Data.cAlternateFileName)
            Entry->DestName = RcFormat(L"%s", Data.cAlternateFileName);
        Entry->Info.Attributes = Data.dwFileAttributes;
        Entry->Info.Size = (ULONGLONG)Data.nFileSizeHigh << 32 | Data.nFileSizeLow;
        Entry->Info.Times.Created.QuadPart =
            (ULONGLONG)Data.ftCreationTime.dwHighDateTime << 32 | Data.ftCreationTime.dwLowDateTime;
        Entry->Info.Times.Accessed.QuadPart =
            (ULONGLONG)Data.ftLastAccessTime.dwHighDateTime << 32 | Data.ftLastAccessTime.dwLowDateTime;
        Entry->Info.Times.Written.QuadPart =
            (ULONGLONG)Data.ftLastWriteTime.dwHighDateTime << 32 | Data.ftLastWriteTime.dwLowDateTime;
        RcSetLinkTag(Entry, Data.dwReserved0);
    } while (FindNextFileW(Find, &Data));
    Error = GetLastError();
    FindClose(Find);
    return Error == ERROR_NO_MORE_FILES ? ERROR_SUCCESS : Error;
}

static DWORD
RcListByHandle(_In_ HANDLE Handle, _Inout_ PRC_FOLDER Folder)
{
    PFILE_ID_BOTH_DIR_INFO Data, Buffer = RcAlloc(RC_LISTING_SIZE);
    PRC_ENTRY Entry;

    while (GetFileInformationByHandleEx(Handle, FileIdBothDirectoryInfo, Buffer, RC_LISTING_SIZE))
    {
        for (Data = Buffer;; Data = (PFILE_ID_BOTH_DIR_INFO)((PUCHAR)Data + Data->NextEntryOffset))
        {
            Entry = RcAddEntry(Folder, Data->FileName, Data->FileNameLength / sizeof(WCHAR));
            if (Entry)
            {
                if (Data->ShortNameLength)
                {
                    Entry->DestName = RcFormat(L"%.*s", (int)(Data->ShortNameLength / sizeof(WCHAR)),
                                               Data->ShortName);
                }
                Entry->Info.Attributes = Data->FileAttributes;
                Entry->Info.Size = Data->EndOfFile.QuadPart;
                Entry->Info.Times.Created = Data->CreationTime;
                Entry->Info.Times.Accessed = Data->LastAccessTime;
                Entry->Info.Times.Written = Data->LastWriteTime;
                Entry->Info.Times.Changed = Data->ChangeTime;
                RcSetLinkTag(Entry, Data->EaSize);
            }
            if (!Data->NextEntryOffset)
                break;
        }
    }
    free(Buffer);
    return GetLastError() == ERROR_NO_MORE_FILES ? ERROR_SUCCESS : GetLastError();
}

static BOOL
RcIsCopiedAsLink(_In_ const RC_ENTRY *Entry)
{
    return (Entry->LinkTag == IO_REPARSE_TAG_SYMLINK && Options.On[OptSl]) ||
           (Entry->LinkTag == IO_REPARSE_TAG_MOUNT_POINT && Options.On[OptSj]);
}

static DWORD
RcReadFolder(_In_ PCWSTR Path, _In_ BOOL IsSource, _Out_ PRC_FOLDER Folder)
{
    PWSTR System = RcSystemPath(Path), Full;
    DWORD Error = ERROR_SUCCESS;
    PRC_ENTRY Entry;
    RC_INFO Target;
    HANDLE Handle;
    ULONG Index;

    ZeroMemory(Folder, sizeof(*Folder));
    Handle = CreateFileW(System, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
    }
    else
    {
        Error = RcListByHandle(Handle, Folder);
        CloseHandle(Handle);
        if (Error && !Folder->Count)
            Error = RcListByName(System, Folder);
    }
    free(System);
    if (Error)
    {
        RcFreeFolder(Folder);
        return Error;
    }

    for (Index = 0; Index < Folder->Count; ++Index)
    {
        Entry = &Folder->Entries[Index];
        Entry->Directory = (Entry->Info.Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (!IsSource || !Options.On[OptFat] || !Entry->DestName)
        {
            free(Entry->DestName);
            Entry->DestName = RcFormat(L"%s", Entry->Name);
        }
        if (Entry->LinkTag && !(IsSource && RcIsCopiedAsLink(Entry)))
        {
            Full = RcFormat(L"%s%s", Path, Entry->Name);
            if (!RcReadInfo(Full, TRUE, &Target))
                Entry->Info = Target;
            free(Full);
        }
        else if (Entry->LinkTag)
        {
            Entry->Info.Size = 0;
        }
    }
    if (Folder->Count)
        qsort(Folder->Entries, Folder->Count, sizeof(*Folder->Entries), RcCompareEntries);
    return ERROR_SUCCESS;
}

static VOID
RcPairEntries(_Inout_ PRC_FOLDER Source, _Inout_ PRC_FOLDER Dest)
{
    PRC_ENTRY Match;
    RC_ENTRY Key;
    ULONG Index;

    if (!Dest->Count)
        return;
    for (Index = 0; Index < Source->Count; ++Index)
    {
        Key.Name = Source->Entries[Index].DestName;
        Match = bsearch(&Key, Dest->Entries, Dest->Count, sizeof(Key), RcCompareEntries);
        if (!Match)
            continue;
        Source->Entries[Index].Peer = Match;
        Match->Peer = &Source->Entries[Index];
    }
}

static RC_REASON
RcClassify(_In_ const RC_ENTRY *Entry)
{
    const RC_INFO *Source = &Entry->Info, *Dest;
    LONGLONG Difference, Distance, Tolerance = Options.On[OptFft] ? 2 * RC_SECOND : 0;

    if (!Entry->Peer)
        return ReasonLonely;
    Dest = &Entry->Peer->Info;
    Difference = Source->Times.Written.QuadPart - Dest->Times.Written.QuadPart;
    Distance = Difference < 0 ? -Difference : Difference;
    if (Distance > Tolerance && Options.On[OptDst])
        Distance = Distance > 3600 * RC_SECOND ? Distance - 3600 * RC_SECOND : 3600 * RC_SECOND - Distance;
    if (Distance > Tolerance)
        return Difference > 0 ? ReasonNewer : ReasonOlder;
    if (Source->Size != Dest->Size)
        return ReasonChanged;
    if ((Source->Attributes ^ Dest->Attributes) & RC_COMPARED_ATTRIBUTES)
        return ReasonTweaked;
    if (!Options.On[OptFft] && Source->Times.Changed.QuadPart && Dest->Times.Changed.QuadPart &&
        Source->Times.Changed.QuadPart != Dest->Times.Changed.QuadPart)
    {
        return ReasonModified;
    }
    return ReasonSame;
}

static BOOL
RcIsClassSkipped(_In_ RC_REASON Class)
{
    switch (Class)
    {
        case ReasonLonely:
            return Options.On[OptXl];

        case ReasonNewer:
            return Options.On[OptXn];

        case ReasonOlder:
            return Options.On[OptXo];

        case ReasonChanged:
            return Options.On[OptXc];

        case ReasonTweaked:
            return !Options.On[OptIt];

        case ReasonSame:
            return !Options.On[OptIs];

        default:
            return !Options.On[OptIm] && !(Options.CopyFlags & COPY_ANY_SECURITY);
    }
}

static RC_REASON
RcJudgeFile(_In_ PCWSTR Folder, _Inout_ PRC_ENTRY Entry)
{
    const RC_INFO *Info = &Entry->Info;

    Entry->Class = RcClassify(Entry);
    if (Entry->LinkTag && Options.On[OptXjf])
        return ReasonJunction;
    if (RcIsExcluded(&Options.ExcludedFiles, Folder, Entry->Name))
        return ReasonNamed;
    if ((Options.On[OptArchive] || Options.On[OptArchiveReset]) && !(Info->Attributes & FILE_ATTRIBUTE_ARCHIVE))
        return ReasonArchive;
    if (Options.On[OptIa] && !(Info->Attributes & Options.IncludeAttributes))
        return ReasonAttribute;
    if (Info->Attributes & Options.ExcludeAttributes)
        return ReasonAttribute;
    if (Options.MaxSize && Info->Size > Options.MaxSize)
        return ReasonLarge;
    if (Info->Size < Options.MinSize)
        return ReasonSmall;
    if (Info->Times.Written.QuadPart < Oldest[0] || Info->Times.Accessed.QuadPart < Oldest[1])
        return ReasonTooOld;
    if ((Newest[0] && Info->Times.Written.QuadPart >= Newest[0]) ||
        (Newest[1] && Info->Times.Accessed.QuadPart >= Newest[1]))
    {
        return ReasonTooNew;
    }
    if (RcIsClassSkipped(Entry->Class))
        return Entry->Class;
    if (Entry->Class == ReasonLonely && !(Options.CopyFlags & COPY_DATA))
        return ReasonLonely;
    return ReasonCopy;
}

static VOID
RcCount(_Inout_updates_(CountMaximum) ULONGLONG *Files, _In_ RC_COUNTER Counter, _In_ const RC_INFO *Info)
{
    ++Files[Counter];
    Stats.Bytes[Counter] += Info->Size;
}

static PCWSTR
RcShownName(_In_ PCWSTR Path)
{
    if (Options.On[OptFp] || Options.On[OptNdl] || Options.Threads)
        return Path;
    return wcsrchr(Path, L'\\') + 1;
}

static VOID
RcListFile(_In_ UINT Label, _In_ const RC_INFO *Info, _In_ PCWSTR Folder, _In_ PCWSTR Name)
{
    PWSTR Path = RcFormat(L"%s%s", Folder, Name);

    RcLock();
    RcPrintFile(Label, Info, RcShownName(Path));
    RcWrite(L"\n");
    RcUnlock();
    free(Path);
}

static VOID
RcReport(_In_ DWORD Error, _In_ UINT Verb, _In_ PCWSTR Path)
{
    RcLock();
    RcPrintError(Error, Verb, Path);
    RcWrite(L"\n");
    RcUnlock();
}

static BOOL
RcRetry(_Inout_ PULONG Attempt)
{
    ULONGLONG Start = RcTicks();

    if (*Attempt >= Options.Retries)
    {
        if (Options.Retries)
            RcPrintResource(IDS_RETRY_LIMIT);
        RcWrite(L"\n");
        return FALSE;
    }
    ++*Attempt;
    RcPrintResource(IDS_WAITING, Options.Wait);
    Sleep(min(Options.Wait, MAXDWORD / 1000 - 1) * 1000);
    RcPrintResource(IDS_RETRYING);
    Stats.Ticks[CountFailed] += RcTicks() - Start;
    return TRUE;
}

VOID
RcShowProgress(_In_ ULONGLONG Done, _In_ ULONGLONG Size)
{
    if (Options.On[OptNp] || Options.On[OptNfl] || Options.Threads || Done >= Size)
        return;
    if (Size < RC_PERCENT_DETAIL)
        RcPrint(L"\r%3u%%  ", (ULONG)(Done * 100 / Size));
    else
        RcPrint(L"\r%5.1f%%", (double)Done * 100.0 / (double)Size);
}

static VOID
RcPrintArrival(_In_ const RC_JOB *Job)
{
    SIZE_T Length = wcslen(RcShownName(Job->Source));
    ULONGLONG Ticks = Stats.Ticks[CountCopied], Bytes = Stats.Bytes[CountCopied];
    ULARGE_INTEGER End;
    SYSTEMTIME Now, Local;
    FILETIME Time;

    if (!Options.On[OptEta] || Ticks < RC_SECOND / 1000 || !Bytes)
        return;
    GetSystemTimeAsFileTime(&Time);
    End.LowPart = Time.dwLowDateTime;
    End.HighPart = Time.dwHighDateTime;
    End.QuadPart += (ULONGLONG)((double)Job->Info.Size * (double)Ticks / (double)Bytes);
    Time.dwLowDateTime = End.LowPart;
    Time.dwHighDateTime = End.HighPart;
    FileTimeToLocalFileTime(&Time, &Time);
    FileTimeToSystemTime(&Time, &Local);
    GetLocalTime(&Now);
    RcPrint(L"%s%02u:%02u -> %02u:%02u", Length < 8 ? L"\t\t" : L"\t", Now.wHour, Now.wMinute, Local.wHour,
            Local.wMinute);
}

static VOID
RcPrintJob(_In_ const RC_JOB *Job)
{
    if (Options.On[OptNfl])
        return;
    RcPrintFile(Job->Label, &Job->Info, RcShownName(Job->Source));
    RcPrintArrival(Job);
}

static VOID
RcPrintJobEnd(_In_ const RC_JOB *Job, _In_ BOOL Copied)
{
    if (Options.On[OptNfl])
        return;
    if (Copied && Job->Info.Size && !Options.On[OptNp] && !Options.On[OptList])
        RcWrite(L"\r100%  ");
    RcWrite(L"\n");
}

static VOID
RcFreeJob(_In_ PRC_JOB Job)
{
    free(Job->Source);
    free(Job->Dest);
    free(Job);
}

static DWORD
RcPerformJob(_In_ const RC_JOB *Job, _Out_ PUINT Verb, _Out_ PULONGLONG Ticks)
{
    ULONGLONG Start = RcTicks();
    DWORD Error;

    *Verb = IDS_VERB_COPY;
    if (Options.On[OptList])
        Error = ERROR_SUCCESS;
    else if (Job->SkipData)
        Error = RcFixFile(Job, Options.CopyFlags, Verb);
    else
        Error = RcCopyFile(Job, Verb);
    *Ticks = RcTicks() - Start;
    return Error;
}

static VOID
RcCountJob(_In_ const RC_JOB *Job, _In_ BOOL Copied, _In_ ULONGLONG Ticks)
{
    RcCount(Stats.Files, Copied ? CountCopied : CountFailed, &Job->Info);
    Stats.Ticks[Copied ? CountCopied : CountFailed] += Ticks;
}

static VOID
RcRunJob(_In_ PRC_JOB Job)
{
    ULONGLONG Ticks;
    DWORD Error;
    UINT Verb;

    for (;;)
    {
        RcPrintJob(Job);
        Error = RcPerformJob(Job, &Verb, &Ticks);
        RcPrintJobEnd(Job, !Error);
        if (!Error)
            break;
        RcPrintError(Error, Verb, Job->Source);
        if (!RcRetry(&Job->Attempt))
            break;
    }
    RcCountJob(Job, !Error, Ticks);
    RcFreeJob(Job);
}

static DWORD WINAPI
RcWorker(_In_ PVOID Parameter)
{
    ULONGLONG Ticks;
    PRC_JOB Job;
    DWORD Error;
    UINT Verb;

    for (;;)
    {
        AcquireSRWLockExclusive(&QueueLock);
        while (!QueueHead && !QueueClosed)
            SleepConditionVariableSRW(&QueueFilled, &QueueLock, INFINITE, 0);
        Job = QueueHead;
        if (Job)
        {
            QueueHead = Job->Next;
            --QueueLength;
        }
        ReleaseSRWLockExclusive(&QueueLock);
        if (!Job)
            return 0;
        WakeAllConditionVariable(&QueueDrained);

        Error = RcPerformJob(Job, &Verb, &Ticks);
        RcLock();
        RcPrintJob(Job);
        RcPrintJobEnd(Job, !Error);
        if (Error)
        {
            RcPrintError(Error, Verb, Job->Source);
            RcWrite(L"\n");
        }
        if (!Error || !Options.Retries)
        {
            RcCountJob(Job, !Error, Ticks);
            RcFreeJob(Job);
        }
        else
        {
            Job->Next = NULL;
            *RetryTail = Job;
            RetryTail = &Job->Next;
        }
        RcUnlock();
    }
}

static VOID
RcQueueJob(_In_ PRC_JOB Job)
{
    if (Options.On[OptPf])
        RcWaitForHours();
    if (!Options.Threads)
    {
        RcRunJob(Job);
        return;
    }
    AcquireSRWLockExclusive(&QueueLock);
    while (QueueLength >= RC_QUEUE_LIMIT)
        SleepConditionVariableSRW(&QueueDrained, &QueueLock, INFINITE, 0);
    Job->Next = NULL;
    if (QueueHead)
        QueueTail->Next = Job;
    else
        QueueHead = Job;
    QueueTail = Job;
    ++QueueLength;
    ReleaseSRWLockExclusive(&QueueLock);
    WakeConditionVariable(&QueueFilled);
}

static ULONG
RcStartWorkers(VOID)
{
    ULONG Count;

    QueueClosed = FALSE;
    for (Count = 0; Count < Options.Threads; ++Count)
    {
        Threads[Count] = CreateThread(NULL, 0, RcWorker, NULL, 0, NULL);
        if (!Threads[Count])
            break;
    }
    if (!Count)
        Options.Threads = 0;
    return Count;
}

static VOID
RcStopWorkers(_In_ ULONG Count)
{
    PRC_JOB Job;

    AcquireSRWLockExclusive(&QueueLock);
    QueueClosed = TRUE;
    ReleaseSRWLockExclusive(&QueueLock);
    WakeAllConditionVariable(&QueueFilled);
    while (Count)
    {
        --Count;
        WaitForSingleObject(Threads[Count], INFINITE);
        CloseHandle(Threads[Count]);
    }
    while (RetryHead)
    {
        Job = RetryHead;
        RetryHead = Job->Next;
        if (RcRetry(&Job->Attempt))
            RcRunJob(Job);
    }
    RetryTail = &RetryHead;
}

static BOOL
RcIsKeptInRoot(_In_ PCWSTR Folder, _In_ PCWSTR Name)
{
    return !wcscmp(Folder, Options.Dest) && !_wcsicmp(Name, L"System Volume Information");
}

static BOOL
RcPurgeFile(_In_ PCWSTR Folder, _In_ const RC_ENTRY *Entry)
{
    PWSTR Path;
    DWORD Error;

    if (Options.On[OptList])
        return TRUE;
    Path = RcFormat(L"%s%s", Folder, Entry->Name);
    Error = RcDeleteFile(Path, Entry->Info.Attributes);
    if (Error)
        RcReport(Error, IDS_VERB_DELETE_FILE, Path);
    free(Path);
    return !Error;
}

static BOOL
RcPurgeFolder(_In_ PCWSTR Parent, _In_ const RC_ENTRY *Folder, _In_ BOOL Quiet)
{
    PWSTR Path = RcFormat(L"%s%s\\", Parent, Folder->Name);
    RC_FOLDER Contents = { 0 };
    BOOL Emptied = TRUE;
    PRC_ENTRY Entry;
    DWORD Error = ERROR_SUCCESS;
    ULONG Index, Pass;

    if (!Quiet)
    {
        RcLock();
        RcPrintDirectory(IDS_DIR_EXTRA, -1, Path);
        ++Stats.Dirs[CountExtras];
        RcUnlock();
    }
    if (!Folder->LinkTag)
        Error = RcReadFolder(Path, FALSE, &Contents);
    if (Error)
    {
        RcReport(Error, IDS_VERB_DEST, Path);
        free(Path);
        return FALSE;
    }
    for (Pass = 0; Pass < 2; ++Pass)
    {
        for (Index = 0; Index < Contents.Count; ++Index)
        {
            Entry = &Contents.Entries[Index];
            if (Entry->Directory != (Pass == 1))
                continue;
            if (Entry->Directory)
            {
                if (!RcPurgeFolder(Path, Entry, Quiet))
                    Emptied = FALSE;
                continue;
            }
            if (!Quiet)
            {
                RcListFile(IDS_FILE_EXTRA, &Entry->Info, Path, Entry->Name);
                RcLock();
                RcCount(Stats.Files, CountExtras, &Entry->Info);
                RcUnlock();
            }
            if (!RcPurgeFile(Path, Entry))
                Emptied = FALSE;
        }
    }
    RcFreeFolder(&Contents);
    if (Emptied && !Options.On[OptList])
    {
        Error = RcDeleteDirectory(Path, Folder->Info.Attributes);
        if (Error)
        {
            RcReport(Error, IDS_VERB_DELETE_DIR, Path);
            Emptied = FALSE;
        }
    }
    free(Path);
    return Emptied;
}

static VOID
RcHandleExtras(_In_ const RC_VISIT *Visit, _In_ const RC_FOLDER *Dest, _In_ BOOL LastLevel)
{
    BOOL Purge = Options.On[OptPurge] && !Options.On[OptXx];
    BOOL Show = !Options.On[OptXx] || Options.On[OptVerbose];
    ULONGLONG Start = RcTicks();
    const RC_ENTRY *Entry;
    BOOL Excluded, Selected;
    ULONG Index;
    PWSTR Path;

    for (Index = 0; Index < Dest->Count; ++Index)
    {
        Entry = &Dest->Entries[Index];
        if (Entry->Peer || !Entry->Directory || LastLevel || RcIsKeptInRoot(Visit->Dest, Entry->Name))
            continue;
        if (!Options.AllFiles && !Options.On[OptReportExtra] && !Options.On[OptSubfolders] && !RcIsSelected(Entry->Name))
            continue;
        Excluded = RcIsExcluded(&Options.ExcludedDirs, Visit->Dest, Entry->Name);
        if (Purge && !Excluded)
        {
            RcPurgeFolder(Visit->Dest, Entry, FALSE);
            continue;
        }
        RcLock();
        ++Stats.Dirs[CountExtras];
        if ((Excluded ? Options.On[OptVerbose] : Show) && !Options.On[OptNdl])
        {
            Path = RcFormat(L"%s%s\\", Visit->Dest, Entry->Name);
            RcPrintDirectory(Excluded ? IDS_DIR_EXTRA_NAMED : IDS_DIR_EXTRA, -1, Path);
            free(Path);
        }
        RcUnlock();
    }
    for (Index = 0; Index < Dest->Count; ++Index)
    {
        Entry = &Dest->Entries[Index];
        if (Entry->Directory || (Entry->Peer && Entry->Peer->Directory))
            continue;
        Selected = RcIsSelected(Entry->Name);
        if (Selected ? Entry->Peer != NULL : !Options.On[OptReportExtra])
            continue;
        RcLock();
        RcCount(Stats.Files, CountExtras, &Entry->Info);
        RcUnlock();
        if (RcIsExcluded(&Options.ExcludedFiles, Visit->Dest, Entry->Name))
        {
            if (Options.On[OptVerbose] && !Options.On[OptNfl])
                RcListFile(IDS_FILE_EXTRA_NAMED, &Entry->Info, Visit->Dest, Entry->Name);
            continue;
        }
        if (Show && (Purge || !Options.On[OptNfl]))
            RcListFile(IDS_FILE_EXTRA, &Entry->Info, Visit->Dest, Entry->Name);
        if (Purge)
            RcPurgeFile(Visit->Dest, Entry);
    }
    RcLock();
    Stats.Ticks[CountExtras] += RcTicks() - Start;
    RcUnlock();
}

static PRC_JOB
RcMakeJob(_In_ const RC_VISIT *Visit, _In_ const RC_ENTRY *Entry)
{
    PRC_JOB Job = RcAlloc(sizeof(*Job));

    Job->Source = RcFormat(L"%s%s", Visit->Source, Options.On[OptFat] ? Entry->DestName : Entry->Name);
    Job->Dest = RcFormat(L"%s%s", Visit->Dest, Entry->DestName);
    Job->Info = Entry->Info;
    Job->Label = IDS_COPY_LONELY + (Entry->Class - ReasonLonely);
    Job->CopyLink = RcIsCopiedAsLink(Entry);
    Job->SkipData = !(Options.CopyFlags & COPY_DATA);
    if (Entry->Peer)
    {
        Job->DestExists = TRUE;
        Job->DestInfo = Entry->Peer->Info;
    }
    return Job;
}

static VOID
RcSkipFile(_In_ const RC_VISIT *Visit, _In_ const RC_ENTRY *Entry)
{
    BOOL Fix = (Options.On[OptTimfix] || Options.On[OptSecfix]) && Entry->Peer && Entry->Reason >= ReasonNewer;
    UINT Label = IDS_FILE_JUNCTION + Entry->Reason;
    ULONG Flags = 0;
    DWORD Error;
    PRC_JOB Job;
    UINT Verb;

    RcLock();
    RcCount(Stats.Files, CountSkipped, &Entry->Info);
    RcUnlock();
    if (Fix && Options.On[OptTimfix])
    {
        Label = IDS_FIX_NEWER + (Entry->Reason - ReasonNewer);
        Flags = COPY_TIMES;
    }
    if (Options.On[OptVerbose] && !Options.On[OptNfl])
        RcListFile(Label, &Entry->Info, Visit->Source, Entry->DestName);
    if (!Fix || Options.On[OptList])
        return;
    if (Options.On[OptSecfix])
        Flags |= Options.CopyFlags & COPY_ANY_SECURITY;
    Job = RcMakeJob(Visit, Entry);
    Error = RcFixFile(Job, Flags, &Verb);
    if (Error)
    {
        RcReport(Error, Verb, Job->Source);
        RcLock();
        ++Stats.Files[CountFailed];
        RcUnlock();
    }
    RcFreeJob(Job);
}

static BOOL
RcCreateFolder(_Inout_ PRC_VISIT Visit)
{
    ULONG Attempt = 0;
    DWORD Error;

    if (!Visit->New || Visit->Created || Options.On[OptList])
        return TRUE;
    while ((Error = RcCreatePath(Visit->Dest)) != ERROR_SUCCESS)
    {
        RcLock();
        RcPrintError(Error, IDS_VERB_CREATE_DIR, Visit->Dest);
        if (Visit->Level == 1 && !(Error == ERROR_BAD_NET_NAME && Options.On[OptTbd]))
        {
            RcUnlock();
            return FALSE;
        }
        if (!RcRetry(&Attempt))
        {
            RcUnlock();
            return FALSE;
        }
        RcUnlock();
    }
    Visit->Created = TRUE;
    return TRUE;
}

static BOOL
RcCopyFiles(_Inout_ PRC_VISIT Visit, _Inout_ PRC_FOLDER Source)
{
    PRC_ENTRY Entry;
    ULONG Index, Reason;

    for (Index = 0; Index < Source->Count; ++Index)
    {
        Entry = &Source->Entries[Index];
        if (Entry->Directory || !RcIsSelected(Entry->Name))
            continue;
        Entry->Reason = RcJudgeFile(Visit->Source, Entry);
        RcLock();
        RcCount(Stats.Files, CountTotal, &Entry->Info);
        RcUnlock();
    }
    for (Reason = 0; Reason < ReasonCount; ++Reason)
    {
        for (Index = 0; Index < Source->Count; ++Index)
        {
            Entry = &Source->Entries[Index];
            if (!Entry->Directory && RcIsSelected(Entry->Name) && Entry->Reason == Reason)
                RcSkipFile(Visit, Entry);
        }
    }
    for (Index = 0; Index < Source->Count; ++Index)
    {
        Entry = &Source->Entries[Index];
        if (Entry->Directory || !RcIsSelected(Entry->Name) || Entry->Reason != ReasonCopy || !Entry->Peer ||
            !Entry->Peer->Directory)
        {
            continue;
        }
        if (Options.On[OptPurge] || !Options.On[OptNfl])
            RcListFile(IDS_FILE_MISMATCH, &Entry->Info, Visit->Source, Entry->DestName);
        if (Options.On[OptPurge])
        {
            if (Options.On[OptList] || RcPurgeFolder(Visit->Dest, Entry->Peer, TRUE))
            {
                Entry->Peer = NULL;
                Entry->Class = ReasonLonely;
                continue;
            }
        }
        RcLock();
        RcCount(Stats.Files, CountMismatch, &Entry->Info);
        RcUnlock();
        Entry->Reason = ReasonCount + 1;
    }
    for (Index = 0; Index < Source->Count; ++Index)
    {
        Entry = &Source->Entries[Index];
        if (Entry->Directory || !RcIsSelected(Entry->Name) || Entry->Reason != ReasonCopy)
            continue;
        if (!RcCreateFolder(Visit))
            return FALSE;
        RcQueueJob(RcMakeJob(Visit, Entry));
    }
    return TRUE;
}

static VOID
RcRunFinish(_In_ PCWSTR Source, _In_ PCWSTR Dest, _In_ const RC_INFO *Info, _In_ BOOL New, _In_ BOOL Link)
{
    RC_INFO Found, Current = *Info;
    DWORD Error = ERROR_SUCCESS;
    RC_FOLDER Left;
    UINT Verb;

    if (!RcReadInfo(Dest, TRUE, &Found))
    {
        if (!Options.On[OptMove] && RcReadInfo(Source, TRUE, &Current))
            Current = *Info;
        Error = RcFinishDirectory(Source, Dest, &Current, New, &Verb);
    }
    if (Error)
    {
        RcReport(Error, Verb, Source);
        RcLock();
        ++Stats.Dirs[CountFailed];
        RcUnlock();
        return;
    }
    if (!Options.On[OptMove] || RcReadFolder(Source, TRUE, &Left))
        return;
    if (!Left.Count)
        RcDeleteDirectory(Source, Link ? 0 : Info->Attributes);
    RcFreeFolder(&Left);
}

static VOID
RcFinishFolder(_In_ const RC_VISIT *Visit)
{
    PRC_FINISH Finish;

    if (Options.On[OptList])
        return;
    if (!Options.Threads)
    {
        RcRunFinish(Visit->Source, Visit->Dest, &Visit->Info, Visit->New, Visit->Link);
        return;
    }
    Finish = RcAlloc(sizeof(*Finish));
    Finish->Source = RcFormat(L"%s", Visit->Source);
    Finish->Dest = RcFormat(L"%s", Visit->Dest);
    Finish->Info = Visit->Info;
    Finish->New = Visit->New;
    Finish->Link = Visit->Link;
    *FinishTail = Finish;
    FinishTail = &Finish->Next;
}

static VOID
RcSkipFolder(_In_ const RC_VISIT *Visit, _In_ const RC_ENTRY *Entry, _In_ UINT Label, _In_ RC_COUNTER Counter)
{
    PWSTR Path = RcFormat(L"%s%s\\", Visit->Source, Entry->Name);

    RcLock();
    ++Stats.Dirs[CountTotal];
    ++Stats.Dirs[Counter];
    if (Counter != CountSkipped ? !Options.On[OptNdl] : Options.On[OptVerbose] && !Options.On[OptNdl] && !Options.Threads)
        RcPrintDirectory(Label, -1, Path);
    RcUnlock();
    free(Path);
}

static VOID
RcCopyFolderLink(_In_ const RC_VISIT *Visit, _In_ const RC_ENTRY *Entry)
{
    PWSTR Source = RcFormat(L"%s%s", Visit->Source, Entry->Name);
    PWSTR Dest = RcFormat(L"%s%s", Visit->Dest, Entry->DestName);
    PWSTR Shown = RcFormat(L"%s\\", Source);
    BOOL New = !Entry->Peer;
    DWORD Error = ERROR_SUCCESS;
    RC_INFO Target;

    if (RcReadInfo(Source, TRUE, &Target))
        Target = Entry->Info;
    RcLock();
    ++Stats.Dirs[CountTotal];
    if (!Options.On[OptNdl] && !Options.Threads)
        RcPrintDirectory(New ? IDS_DIR_NEW : IDS_DIR_PLAIN, 0, Shown);
    RcUnlock();
    if (!Options.On[OptList] && (New || Entry->Peer->LinkTag))
        Error = RcCopyLink(Source, Dest, &Target, TRUE);
    if (!Error && Options.On[OptMove] && !Options.On[OptList])
        Error = RcDeleteDirectory(Source, 0);
    if (Error)
        RcReport(Error, IDS_VERB_CREATE_DIR, Dest);
    RcLock();
    ++Stats.Dirs[Error ? CountFailed : New ? CountCopied : CountSkipped];
    RcUnlock();
    free(Source);
    free(Dest);
    free(Shown);
}

static VOID
RcVisitChild(_Inout_ PRC_VISIT Visit, _Inout_ PRC_ENTRY Entry)
{
    RC_VISIT Child = { 0 };
    BOOL Cleared = TRUE;
    PWSTR Source, Dest;

    if (Entry->Peer && !Entry->Peer->Directory)
    {
        if (!Options.On[OptPurge])
        {
            RcSkipFolder(Visit, Entry, IDS_DIR_MISMATCH, CountMismatch);
            return;
        }
        Source = RcFormat(L"%s%s\\", Visit->Source, Entry->Name);
        RcLock();
        RcPrintDirectory(IDS_DIR_MISMATCH, -1, Source);
        RcCount(Stats.Files, CountExtras, &Entry->Peer->Info);
        RcUnlock();
        free(Source);
        RcListFile(IDS_FILE_EXTRA, &Entry->Peer->Info, Visit->Dest, Entry->DestName);
        Cleared = RcPurgeFile(Visit->Dest, Entry->Peer);
        Entry->Peer = NULL;
    }
    if (!Cleared)
    {
        RcLock();
        ++Stats.Dirs[CountTotal];
        ++Stats.Dirs[CountFailed];
        RcUnlock();
        return;
    }
    if (RcIsCopiedAsLink(Entry))
    {
        if (RcCreateFolder(Visit))
            RcCopyFolderLink(Visit, Entry);
        return;
    }
    Source = RcFormat(L"%s%s\\", Visit->Source, Entry->Name);
    Dest = RcFormat(L"%s%s\\", Visit->Dest, Entry->DestName);
    Child.Source = Source;
    Child.Dest = Dest;
    Child.Info = Entry->Info;
    Child.New = !Entry->Peer;
    Child.Link = Entry->LinkTag != 0;
    Child.Level = Visit->Level + 1;
    RcVisitFolder(&Child);
    free(Source);
    free(Dest);
}

static VOID
RcVisitChildren(_Inout_ PRC_VISIT Visit, _Inout_ PRC_FOLDER Source)
{
    static const UINT Labels[] = { IDS_DIR_JUNCTION, IDS_DIR_NAMED, IDS_DIR_LONELY };
    PRC_ENTRY Entry;
    ULONG Index, Pass;
    BOOL Mismatch;

    for (Index = 0; Index < Source->Count; ++Index)
    {
        Entry = &Source->Entries[Index];
        if (!Entry->Directory)
            continue;
        if (Entry->LinkTag && Options.On[OptXjd])
            Entry->Reason = 0;
        else if (RcIsExcluded(&Options.ExcludedDirs, Visit->Source, Entry->Name))
            Entry->Reason = 1;
        else if (!Entry->Peer && Options.On[OptXl])
            Entry->Reason = 2;
        else
            Entry->Reason = ReasonCopy;
    }
    for (Pass = 0; Pass < ARRAYSIZE(Labels); ++Pass)
    {
        for (Index = 0; Index < Source->Count; ++Index)
        {
            Entry = &Source->Entries[Index];
            if (Entry->Directory && (ULONG)Entry->Reason == Pass)
                RcSkipFolder(Visit, Entry, Labels[Pass], CountSkipped);
        }
    }
    if (!Options.On[OptSubfolders])
        return;
    for (Pass = 0; Pass < 2; ++Pass)
    {
        for (Index = 0; Index < Source->Count; ++Index)
        {
            Entry = &Source->Entries[Index];
            if (!Entry->Directory || Entry->Reason != ReasonCopy)
                continue;
            Mismatch = Entry->Peer && !Entry->Peer->Directory;
            if (Mismatch != (Pass == 0))
                continue;
            RcVisitChild(Visit, Entry);
            Entry->Reason = ReasonJunction;
        }
    }
}

static DWORD
RcReadFolderWithRetry(_In_ PCWSTR Path, _In_ UINT Verb, _In_ BOOL IsRoot, _Out_ PRC_FOLDER Folder)
{
    ULONG Attempt = 0;
    BOOL Again;
    DWORD Error;

    while ((Error = RcReadFolder(Path, Verb == IDS_VERB_SOURCE, Folder)) != ERROR_SUCCESS)
    {
        RcLock();
        RcPrintError(Error, Verb, Path);
        Again = !IsRoot && !(Options.On[OptShort] && wcslen(Path) >= MAX_PATH) && RcRetry(&Attempt);
        RcUnlock();
        if (!Again)
            break;
    }
    return Error;
}

static BOOL
RcVisitFolder(_Inout_ PRC_VISIT Visit)
{
    BOOL LastLevel = Options.On[OptLevels] && Visit->Level >= Options.Number[OptLevels];
    BOOL IsRoot = Visit->Level == 1, Success;
    RC_FOLDER Source, Dest = { 0 };
    ULONG Index;
    LONG Selected = 0;
    DWORD Error;

    Error = RcReadFolderWithRetry(Visit->Source, IDS_VERB_SOURCE, IsRoot, &Source);
    if (!Error && !Visit->New)
    {
        Error = RcReadFolderWithRetry(Visit->Dest, IDS_VERB_DEST, IsRoot, &Dest);
        if (Error)
            RcFreeFolder(&Source);
    }
    RcLock();
    ++Stats.Dirs[CountTotal];
    if (Error)
        ++Stats.Dirs[CountFailed];
    RcUnlock();
    if (Error)
        return FALSE;

    RcPairEntries(&Source, &Dest);
    for (Index = 0; Index < Source.Count; ++Index)
        Selected += !Source.Entries[Index].Directory && RcIsSelected(Source.Entries[Index].Name);
    if (!Options.On[OptNdl] && !Options.Threads)
        RcPrintDirectory(Visit->New ? IDS_DIR_NEW : IDS_DIR_PLAIN, Selected, Visit->Source);

    Success = TRUE;
    if (IsRoot || Options.On[OptEmpty])
        Success = RcCreateFolder(Visit);
    if (Success)
    {
        RcHandleExtras(Visit, &Dest, LastLevel);
        Success = RcCopyFiles(Visit, &Source);
    }
    RcLock();
    ++Stats.Dirs[!Success ? CountFailed : Visit->New ? CountCopied : CountSkipped];
    RcUnlock();
    if (Success)
    {
        if (!LastLevel)
            RcVisitChildren(Visit, &Source);
        RcFinishFolder(Visit);
    }
    RcFreeFolder(&Source);
    RcFreeFolder(&Dest);
    return Success;
}

static LONGLONG
RcAgeLimit(_In_ RC_OPTION_ID Id)
{
    ULONG Age = Options.Number[Id];
    SYSTEMTIME Date = { 0 };
    ULARGE_INTEGER Value;
    FILETIME Time;

    if (!Options.On[Id])
        return 0;
    if (Age >= 1900)
    {
        Date.wYear = (WORD)(Age / 10000);
        Date.wMonth = (WORD)(Age / 100 % 100);
        Date.wDay = (WORD)(Age % 100);
        TzSpecificLocalTimeToSystemTime(NULL, &Date, &Date);
        SystemTimeToFileTime(&Date, &Time);
        Age = 0;
    }
    else
    {
        GetSystemTimeAsFileTime(&Time);
    }
    Value.LowPart = Time.dwLowDateTime;
    Value.HighPart = Time.dwHighDateTime;
    return (LONGLONG)Value.QuadPart - Age * RC_DAY;
}

BOOL
RcOpenRoots(VOID)
{
    ULONG Attempt = 0;
    RC_INFO Found;
    DWORD Error;

    ZeroMemory(&Root, sizeof(Root));
    Root.Source = Options.Source;
    Root.Dest = Options.Dest;
    Root.Level = 1;
    for (;;)
    {
        Error = RcReadInfo(Options.Source, TRUE, &Root.Info);
        if (!Error && !(Root.Info.Attributes & FILE_ATTRIBUTE_DIRECTORY))
            Error = ERROR_DIRECTORY;
        if (!Error)
            break;
        RcPrintError(Error, IDS_VERB_SOURCE, Options.Source);
        if (Error != ERROR_BAD_NET_NAME || !Options.On[OptTbd] || !RcRetry(&Attempt))
            return FALSE;
    }
    Error = RcReadInfo(Options.Dest, TRUE, &Found);
    if (!Error && !(Found.Attributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        RcPrintError(ERROR_DIRECTORY, IDS_VERB_DEST, Options.Dest);
        return FALSE;
    }
    Root.New = Error != ERROR_SUCCESS;
    return RcCreateFolder(&Root);
}

BOOL
RcCopyTree(VOID)
{
    PRC_FINISH Finish;
    ULONG Count;
    BOOL Success;

    ZeroMemory(&Stats, sizeof(Stats));
    Oldest[0] = RcAgeLimit(OptMaxage);
    Oldest[1] = RcAgeLimit(OptMaxlad);
    Newest[0] = RcAgeLimit(OptMinage);
    Newest[1] = RcAgeLimit(OptMinlad);

    Count = RcStartWorkers();
    Success = RcVisitFolder(&Root);
    RcStopWorkers(Count);
    while (FinishHead)
    {
        Finish = FinishHead;
        FinishHead = Finish->Next;
        RcRunFinish(Finish->Source, Finish->Dest, &Finish->Info, Finish->New, Finish->Link);
        free(Finish->Source);
        free(Finish->Dest);
        free(Finish);
    }
    FinishTail = &FinishHead;
    return Success;
}
