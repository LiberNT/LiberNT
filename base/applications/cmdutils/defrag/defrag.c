/*
 * PROJECT:     LiberNT Defrag
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Analyzes, defragments and consolidates volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <wincon.h>
#include <defrag.h>
#include <volume.h>

#include "resource.h"

#define DEFRAG_CODE_PATH       0x89000001
#define DEFRAG_CODE_NO_VOLUME  0x89000007
#define DEFRAG_CODE_OPTION     0x89000008
#define DEFRAG_CODE_IDLE       0x8900000A
#define DEFRAG_CODE_LAYOUT     0x8900001B
#define DEFRAG_CODE_PRIVILEGE  0x89000024
#define DEFRAG_CODE_HARDWARE   0x8900002A

typedef enum _DEFRAG_VERB
{
    VerbNone,
    VerbAnalyze,
    VerbDefragment,
    VerbConsolidate,
    VerbRetrim,
    VerbSlab,
    VerbBoot,
    VerbTier,
    VerbOptimize,
    VerbTrack
} DEFRAG_VERB;

typedef enum _DEFRAG_FLAG
{
    FlagAllVolumes = 0x001,
    FlagVolumesExcept = 0x002,
    FlagProgress = 0x004,
    FlagVerbose = 0x008,
    FlagNormalPriority = 0x010,
    FlagParallel = 0x020,
    FlagOnlyPreferred = 0x040,
    FlagScheduled = 0x080,
    FlagHelp = 0x100
} DEFRAG_FLAG;

typedef struct _DEFRAG_SWITCH
{
    PCWSTR Short;
    PCWSTR Long;
    DEFRAG_VERB Verb;
    ULONG Flag;
} DEFRAG_SWITCH;

static const DEFRAG_SWITCH Switches[] =
{
    { L"C", L"AllVolumes", VerbNone, FlagAllVolumes },
    { L"E", L"VolumesExcept", VerbNone, FlagVolumesExcept },
    { L"A", L"Analyze", VerbAnalyze, 0 },
    { L"B", L"BootOptimize", VerbBoot, 0 },
    { L"D", L"Defrag", VerbDefragment, 0 },
    { L"G", L"TierOptimize", VerbTier, 0 },
    { L"K", L"SlabConsolidate", VerbSlab, 0 },
    { L"L", L"Retrim", VerbRetrim, 0 },
    { L"O", L"Optimize", VerbOptimize, 0 },
    { L"T", L"TrackProgress", VerbTrack, 0 },
    { L"X", L"FreespaceConsolidate", VerbConsolidate, 0 },
    { L"U", L"PrintProgress", VerbNone, FlagProgress },
    { L"V", L"Verbose", VerbNone, FlagVerbose },
    { L"H", L"NormalPriority", VerbNone, FlagNormalPriority },
    { L"M", L"MultiThread", VerbNone, FlagParallel },
    { L"$", L"$", VerbNone, FlagScheduled },
    { L"?", L"?", VerbNone, FlagHelp },
    { NULL, L"OnlyPreferred", VerbNone, FlagOnlyPreferred }
};

typedef struct _DEFRAG_JOB
{
    PCWSTR Path;
    DEFRAG_VERB Verb;
    DEFRAG_VOLUME Volume;
    DEFRAG_STATISTICS Before;
    DEFRAG_STATISTICS After;
    HANDLE Thread;
    ULONG LastPercent;
    DEFRAG_PHASE LastPhase;
    BOOL Shown;
    UINT Message;
    DWORD Code;
} DEFRAG_JOB, *PDEFRAG_JOB;

static DEFRAG_VERB RequestedVerb;
static ULONG Flags;
static PDEFRAG_JOB Jobs;
static ULONG JobCount;
static volatile LONG Cancelled;

static BOOL WINAPI
HandleControl(DWORD Event)
{
    UNREFERENCED_PARAMETER(Event);
    InterlockedExchange(&Cancelled, TRUE);
    return TRUE;
}

static VOID
PrintError(_In_ UINT Message, _In_ DWORD Code)
{
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_ERROR, CmdLoadString(Message), Code);
}

static int
FailUsage(_In_ UINT Message, _In_ DWORD Code)
{
    PrintError(Message, Code);
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
    return 0;
}

static VOID
Fail(_Inout_ PDEFRAG_JOB Job, _In_ UINT Message, _In_ DWORD Code)
{
    Job->Message = Message;
    Job->Code = Code;
}

static VOID
FailSystem(_Inout_ PDEFRAG_JOB Job, _In_ DWORD Error)
{
    switch (Error)
    {
        case ERROR_INVALID_NAME:
            Fail(Job, IDS_ERROR_PATH, DEFRAG_CODE_PATH);
            break;
        case ERROR_ACCESS_DENIED:
        case ERROR_PRIVILEGE_NOT_HELD:
            Fail(Job, IDS_ERROR_PRIVILEGE, DEFRAG_CODE_PRIVILEGE);
            break;
        case ERROR_BUSY:
            Fail(Job, IDS_ERROR_BUSY, HRESULT_FROM_WIN32(ERROR_BUSY));
            break;
        case ERROR_CANCELLED:
            Fail(Job, IDS_ERROR_CANCELLED, HRESULT_FROM_WIN32(ERROR_CANCELLED));
            break;
        case ERROR_INVALID_FUNCTION:
        case ERROR_NOT_SUPPORTED:
        case ERROR_UNRECOGNIZED_VOLUME:
            Fail(Job, IDS_ERROR_FILESYSTEM, HRESULT_FROM_WIN32(Error));
            break;
        default:
            Fail(Job, 0, Error);
            break;
    }
}

static PCWSTR
FormatSize(_In_ ULONGLONG Bytes, _Out_writes_(32) PWSTR Text)
{
    static const PCWSTR Units[] = { L"bytes", L"KB", L"MB", L"GB", L"TB", L"PB" };
    ULONGLONG Divisor = 1;
    ULONG Unit = 0;

    while (Unit + 1 < ARRAYSIZE(Units) && Bytes / Divisor >= 1024)
    {
        Divisor *= 1024;
        ++Unit;
    }
    if (!Unit)
        _snwprintf(Text, 32, L"%I64u %s", Bytes, Units[0]);
    else
        _snwprintf(Text, 32, L"%I64u.%02I64u %s", Bytes / Divisor, Bytes % Divisor * 100 / Divisor, Units[Unit]);
    Text[31] = UNICODE_NULL;
    return Text;
}

static VOID
PrintReport(_In_ const DEFRAG_STATISTICS *Statistics, _In_ BOOL Advice)
{
    const ULONG Cluster = Statistics->Geometry.BytesPerCluster;
    WCHAR Size[32], Largest[32];
    ULONGLONG Average = Statistics->Streams ? Statistics->Extents * 100 / Statistics->Streams : 0;

    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_VOLUME);
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_VOLUME_SIZE, FormatSize(Statistics->Geometry.TotalClusters * Cluster, Size));
    if (Flags & FlagVerbose)
    {
        if (Cluster >= 1024)
            _snwprintf(Size, ARRAYSIZE(Size), L"%lu KB", Cluster / 1024);
        else
            FormatSize(Cluster, Size);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_CLUSTER_SIZE, Size);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USED_SPACE, FormatSize(Statistics->UsedClusters * Cluster, Size));
    }
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_FREE_SPACE, FormatSize(Statistics->FreeClusters * Cluster, Size));
    FormatSize(Statistics->LargestFree * Cluster, Largest);
    if (!(Flags & FlagVerbose))
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_FRAGMENTED_SPACE, Statistics->FragmentedPercent);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_LARGEST_FREE, Largest);
    }
    else
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_FRAGMENTATION, Statistics->FragmentedPercent, Average / 100, Average % 100,
                         Statistics->Movable, Statistics->Unmovable);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_FILES, Statistics->FragmentedFiles, Statistics->FileFragments);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_FOLDERS, Statistics->Directories, Statistics->FragmentedDirectories,
                         Statistics->DirectoryFragments);
        FormatSize(Statistics->FreeExtents ? Statistics->FreeClusters * Cluster / Statistics->FreeExtents : 0, Size);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_FREE, Statistics->FreeExtents, Size, Largest);
        if (Statistics->Geometry.HasMft)
            CmdPrintResource(STD_OUTPUT_HANDLE, IDS_MFT, FormatSize(Statistics->Geometry.MftBytes, Size),
                             Statistics->Geometry.MftRecords, Statistics->Geometry.MftUsage,
                             Statistics->Geometry.MftFragments);
    }
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_NOTE);
    if (Advice)
        CmdPrintResource(STD_OUTPUT_HANDLE, Statistics->FragmentedPercent >= DEFRAG_RECOMMENDED_PERCENT ? IDS_RECOMMENDED
                                                                                                      : IDS_NOT_NEEDED);
}

static VOID
PrintProgress(_Inout_ PDEFRAG_JOB Job, _In_ DEFRAG_PHASE Phase, _In_ ULONG Percent)
{
    static const UINT Names[] = { IDS_PHASE_ANALYSIS, IDS_PHASE_DEFRAGMENT, IDS_PHASE_CONSOLIDATE };
    PCWSTR Name;

    if (Job->Shown && Job->LastPhase == Phase && Job->LastPercent == Percent)
        return;
    if (Job->Shown && Job->LastPhase != Phase)
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    else if (Job->Shown)
        CmdWrite(STD_OUTPUT_HANDLE, L"\r");
    Name = CmdLoadString(Names[Phase]);
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_PROGRESS, Name, Percent);
    free((PVOID)Name);
    Job->Shown = TRUE;
    Job->LastPhase = Phase;
    Job->LastPercent = Percent;
}

static BOOL
HandleProgress(_In_opt_ PVOID Context, _In_ DEFRAG_PHASE Phase, _In_ ULONG Percent)
{
    if ((Flags & FlagProgress) && !(Flags & FlagParallel))
        PrintProgress(Context, Phase, Percent);
    return !Cancelled;
}

static VOID
FinishProgress(_Inout_ PDEFRAG_JOB Job)
{
    if (!Job->Shown)
        return;
    PrintProgress(Job, Job->LastPhase, 100);
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    Job->Shown = FALSE;
}

static BOOL
IsPreferred(_In_ DEFRAG_VERB Verb, _In_ DEFRAG_MEDIA Media)
{
    return Verb == VerbAnalyze ||
           (Media == DefragMediaSolidState ? Verb == VerbRetrim : Verb == VerbDefragment || Verb == VerbConsolidate);
}

static DWORD WINAPI
RunJob(PVOID Context)
{
    PDEFRAG_JOB Job = Context;
    DEFRAG_OPERATION Operation;
    DEFRAG_BACKEND Backend;
    DWORD Error;

    switch (Job->Verb)
    {
        case VerbRetrim:
            /* TODO: send the free ranges to the drive once the file systems pass them on */
        case VerbSlab:
        case VerbTier:
            Fail(Job, IDS_ERROR_HARDWARE, DEFRAG_CODE_HARDWARE);
            return 0;
        case VerbBoot:
            Fail(Job, IDS_ERROR_LAYOUT, DEFRAG_CODE_LAYOUT);
            return 0;
        case VerbConsolidate:
            Operation = DefragOperationConsolidate;
            break;
        case VerbDefragment:
            Operation = DefragOperationDefragment;
            break;
        default:
            Operation = DefragOperationAnalyze;
            break;
    }
    Job->Volume.Progress = HandleProgress;
    Job->Volume.ProgressContext = Job;
    DefragInitializeBackend(&Job->Volume, &Backend);
    Error = DefragClaimVolume(&Job->Volume, Operation);
    if (Error == ERROR_SUCCESS)
        Error = DefragAnalyze(&Backend, &Job->Before);
    Job->After = Job->Before;
    if (Error == ERROR_SUCCESS && Job->Verb != VerbAnalyze)
    {
        Error = Job->Verb == VerbDefragment ? DefragDefragment(&Backend) : DefragConsolidate(&Backend);
        if (Error == ERROR_SUCCESS)
            Error = DefragAnalyze(&Backend, &Job->After);
    }
    if (Error == ERROR_SUCCESS)
        DefragWriteHistory(&Job->Volume, Operation, Job->After.FragmentedPercent);
    else
        FailSystem(Job, Error);
    return 0;
}

static VOID
PrintInvoking(_In_ const DEFRAG_JOB *Job)
{
    static const UINT Verbs[] = { 0, IDS_VERB_ANALYZE, IDS_VERB_DEFRAGMENT, IDS_VERB_CONSOLIDATE, IDS_VERB_RETRIM,
                                  IDS_VERB_SLAB, IDS_VERB_BOOT, IDS_VERB_TIER };
    WCHAR Name[2 * MAX_PATH + 8], Root[MAX_PATH + 2];
    size_t Length;

    wcscpy(Root, Job->Volume.Root);
    Length = wcslen(Root);
    if (Length == 3)
        Root[2] = UNICODE_NULL;
    _snwprintf(Name, ARRAYSIZE(Name), L"%s%s(%s)", Job->Volume.Label, Job->Volume.Label[0] ? L" " : L"", _wcsupr(Root));
    Name[ARRAYSIZE(Name) - 1] = UNICODE_NULL;
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_INVOKING, CmdLoadString(Verbs[Job->Verb]), Name);
}

static VOID
PrintResult(_Inout_ PDEFRAG_JOB Job)
{
    FinishProgress(Job);
    if (Job->Verb == VerbBoot || Job->Verb == VerbTier)
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_SKIPPED,
                         CmdLoadString(Job->Verb == VerbBoot ? IDS_PHASE_ANALYSIS : IDS_PHASE_TIER));
    if (Job->Message)
    {
        PrintError(Job->Message, Job->Code);
        return;
    }
    if (Job->Code)
    {
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
        CmdPrintSystemError(Job->Code);
        CmdWrite(STD_ERROR_HANDLE, L"\n");
        return;
    }
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_PRE_REPORT);
    PrintReport(&Job->Before, Job->Verb == VerbAnalyze);
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_SUCCESS);
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_POST_REPORT);
    PrintReport(&Job->After, Job->Verb == VerbAnalyze);
}

static VOID
TrackVolume(_In_ PCWSTR Path)
{
    static const DEFRAG_PHASE Phases[] = { DefragPhaseAnalysis, DefragPhaseDefragment, DefragPhaseConsolidate,
                                           DefragPhaseConsolidate };
    DEFRAG_OPERATION Operation;
    DEFRAG_JOB Job = { 0 };
    ULONG Percent;

    if (DefragOpenVolume(Path, FALSE, &Job.Volume) != ERROR_SUCCESS)
    {
        FailUsage(IDS_ERROR_PATH, DEFRAG_CODE_PATH);
        return;
    }
    if (!DefragQueryRunning(&Job.Volume, &Operation, &Percent))
    {
        PrintError(IDS_ERROR_IDLE, DEFRAG_CODE_IDLE);
        return;
    }
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    do
    {
        PrintProgress(&Job, Phases[min((ULONG)Operation, ARRAYSIZE(Phases) - 1)], min(Percent, 100));
        Sleep(500);
    } while (!Cancelled && DefragQueryRunning(&Job.Volume, &Operation, &Percent));
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
}

static BOOL
AddJob(_In_ PCWSTR Path)
{
    PDEFRAG_JOB Grown = realloc(Jobs, (JobCount + 1) * sizeof(*Jobs));

    if (!Grown)
        return FALSE;
    Jobs = Grown;
    memset(&Jobs[JobCount], 0, sizeof(*Jobs));
    Jobs[JobCount].Volume.Handle = INVALID_HANDLE_VALUE;
    Jobs[JobCount++].Path = Path;
    return TRUE;
}

static BOOL
AddAllVolumes(_In_ ULONG ExceptCount, _In_reads_(ExceptCount) const PDEFRAG_VOLUME Except)
{
    DWORD Drives = GetLogicalDrives(), Type;
    DEFRAG_VOLUME Volume;
    ULONG Index, Drive;
    PWSTR Path;

    for (Drive = 0; Drive < 26; ++Drive)
    {
        if (!(Drives & (1u << Drive)))
            continue;
        Path = malloc(4 * sizeof(WCHAR));
        if (!Path)
            return FALSE;
        wcscpy(Path, L"A:\\");
        Path[0] += (WCHAR)Drive;
        Type = GetDriveTypeW(Path);
        if ((Type != DRIVE_FIXED && Type != DRIVE_REMOVABLE) || DefragOpenVolume(Path, FALSE, &Volume) != ERROR_SUCCESS)
            continue;
        for (Index = 0; Index < ExceptCount && _wcsicmp(Except[Index].Name, Volume.Name); ++Index)
            continue;
        if (Index == ExceptCount && !AddJob(Path))
            return FALSE;
    }
    return TRUE;
}

static BOOL
ParseArguments(_In_ int Count, _In_reads_(Count) PWSTR *Arguments, _Inout_ PULONG PathCount)
{
    PCWSTR Argument, Name;
    ULONG Index;
    int Current;

    for (Current = 1; Current < Count; ++Current)
    {
        Argument = Arguments[Current];
        if (Argument[0] != L'/' && Argument[0] != L'-')
        {
            Arguments[(*PathCount)++] = Arguments[Current];
            continue;
        }
        Name = Argument + 1;
        for (Index = 0; Index < ARRAYSIZE(Switches); ++Index)
        {
            if ((Switches[Index].Short && !_wcsicmp(Name, Switches[Index].Short)) || !_wcsicmp(Name, Switches[Index].Long))
                break;
        }
        if (Index == ARRAYSIZE(Switches) || (Switches[Index].Flag & Flags) || (Switches[Index].Verb && RequestedVerb))
            return FALSE;
        Flags |= Switches[Index].Flag;
        if (Switches[Index].Verb)
            RequestedVerb = Switches[Index].Verb;
        if (Switches[Index].Flag == FlagParallel && Current + 1 < Count && Arguments[Current + 1][0] &&
            wcsspn(Arguments[Current + 1], L"0123456789") == wcslen(Arguments[Current + 1]))
            ++Current;
    }
    return !((Flags & FlagAllVolumes) && ((Flags & FlagVolumesExcept) || *PathCount));
}

static VOID
RunJobs(VOID)
{
    BOOL Preferred = (Flags & (FlagAllVolumes | FlagOnlyPreferred)) != 0;
    DEFRAG_MEDIA Media;
    PDEFRAG_JOB Job;
    DWORD Error;
    ULONG Index;

    for (Index = 0; Index < JobCount && !Cancelled; ++Index)
    {
        Job = &Jobs[Index];
        Error = DefragOpenVolume(Job->Path, TRUE, &Job->Volume);
        Media = Error == ERROR_SUCCESS ? DefragQueryMedia(&Job->Volume) : DefragMediaHardDisk;
        Job->Verb = RequestedVerb ? RequestedVerb : VerbDefragment;
        if (Job->Verb == VerbOptimize)
            Job->Verb = Media == DefragMediaSolidState ? VerbRetrim : VerbDefragment;
        if (Error != ERROR_SUCCESS)
            FailSystem(Job, Error);
        else if (Preferred && !IsPreferred(Job->Verb, Media))
            Job->Verb = VerbNone;
        if (Job->Verb && !Job->Message && !Job->Code)
        {
            if (Flags & FlagParallel)
                Job->Thread = CreateThread(NULL, 0, RunJob, Job, 0, NULL);
            if (!Job->Thread)
            {
                PrintInvoking(Job);
                RunJob(Job);
            }
        }
        if (!Job->Thread && Job->Verb)
            PrintResult(Job);
        if (!Job->Thread)
            DefragCloseVolume(&Job->Volume);
    }
    for (Index = 0; Index < JobCount; ++Index)
    {
        Job = &Jobs[Index];
        if (!Job->Thread)
            continue;
        WaitForSingleObject(Job->Thread, INFINITE);
        CloseHandle(Job->Thread);
        PrintInvoking(Job);
        PrintResult(Job);
        DefragCloseVolume(&Job->Volume);
    }
}

int
wmain(int Count, WCHAR **Arguments)
{
    PDEFRAG_VOLUME Except;
    DEFRAG_VOLUME Volume;
    ULONG PathCount = 0, Index;

    if (!ParseArguments(Count, Arguments, &PathCount))
        return FailUsage(IDS_ERROR_OPTION, DEFRAG_CODE_OPTION);
    if (Count == 1 || (Flags & FlagHelp))
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return 0;
    }
    if (!PathCount && !(Flags & (FlagAllVolumes | FlagVolumesExcept)))
        return FailUsage(IDS_ERROR_NO_VOLUME, DEFRAG_CODE_NO_VOLUME);
    SetConsoleCtrlHandler(HandleControl, TRUE);
    if (RequestedVerb == VerbTrack)
    {
        if (PathCount != 1 || (Flags & FlagVolumesExcept))
            return FailUsage(IDS_ERROR_OPTION, DEFRAG_CODE_OPTION);
        TrackVolume(Arguments[0]);
        return 0;
    }
    if (!DefragIsElevated())
    {
        PrintError(IDS_ERROR_PRIVILEGE, DEFRAG_CODE_PRIVILEGE);
        return 0;
    }

    Except = calloc(PathCount + 1, sizeof(*Except));
    if (!Except)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (Index = 0; Index < PathCount; ++Index)
    {
        if (DefragOpenVolume(Arguments[Index], FALSE, &Volume) == ERROR_INVALID_NAME)
            return FailUsage(IDS_ERROR_PATH, DEFRAG_CODE_PATH);
        Except[Index] = Volume;
        if (!(Flags & FlagVolumesExcept) && !AddJob(Arguments[Index]))
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    if ((Flags & (FlagAllVolumes | FlagVolumesExcept)) && !AddAllVolumes(PathCount, Except))
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!(Flags & FlagNormalPriority))
        SetPriorityClass(GetCurrentProcess(), PROCESS_MODE_BACKGROUND_BEGIN);
    RunJobs();
    return 0;
}
