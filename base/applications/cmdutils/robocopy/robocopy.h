/*
 * PROJECT:     LiberNT Robocopy
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>

#include <wincon.h>
#include <winnls.h>
#include <winuser.h>

#include "optlist.h"
#include "resource.h"

#define RC_COPIED 1
#define RC_EXTRAS 2
#define RC_MISMATCH 4
#define RC_FAILED 8
#define RC_FATAL 16

#define COPY_DATA 0x01
#define COPY_ATTRIBUTES 0x02
#define COPY_TIMES 0x04
#define COPY_NO_STREAMS 0x08
#define COPY_SECURITY 0x10
#define COPY_OWNER 0x20
#define COPY_AUDITING 0x40
#define COPY_EAS 0x80
#define COPY_ANY_SECURITY (COPY_SECURITY | COPY_OWNER | COPY_AUDITING)
#define COPY_ALL (COPY_DATA | COPY_ATTRIBUTES | COPY_TIMES | COPY_ANY_SECURITY)

#define RC_MEGABYTE 0x100000
#define RC_MAX_THREADS 128

typedef struct _RC_LIST
{
    PWSTR *Items;
    ULONG Count;
} RC_LIST, *PRC_LIST;

typedef struct _RC_OPTIONS
{
    BOOL On[OptCount];
    PWSTR Source;
    PWSTR Dest;
    PWSTR SaveName;
    RC_LIST Files;
    RC_LIST ExcludedFiles;
    RC_LIST ExcludedDirs;
    BOOL AllFiles;
    ULONG CopyFlags;
    ULONG DirFlags;
    BOOL DirFlagsGiven;
    BOOL FillHoles;
    ULONG AddAttributes;
    ULONG RemoveAttributes;
    ULONG IncludeAttributes;
    ULONG ExcludeAttributes;
    ULONG Number[OptCount];
    ULONGLONG MaxSize;
    ULONGLONG MinSize;
    ULONGLONG IoMaxSize;
    ULONGLONG IoRate;
    ULONGLONG Threshold;
    ULONGLONG Floor;
    ULONG HoursFrom;
    ULONG HoursUntil;
    ULONG Threads;
    ULONG Retries;
    ULONG Wait;
} RC_OPTIONS, *PRC_OPTIONS;

typedef struct _RC_TIMES
{
    LARGE_INTEGER Created;
    LARGE_INTEGER Accessed;
    LARGE_INTEGER Written;
    LARGE_INTEGER Changed;
} RC_TIMES, *PRC_TIMES;

typedef struct _RC_INFO
{
    RC_TIMES Times;
    ULONGLONG Size;
    ULONG Attributes;
} RC_INFO, *PRC_INFO;

typedef enum _RC_COUNTER
{
    CountTotal,
    CountCopied,
    CountSkipped,
    CountMismatch,
    CountFailed,
    CountExtras,
    CountMaximum
} RC_COUNTER;

typedef struct _RC_STATS
{
    ULONGLONG Dirs[CountMaximum];
    ULONGLONG Files[CountMaximum];
    ULONGLONG Bytes[CountMaximum];
    ULONGLONG Ticks[CountMaximum];
} RC_STATS, *PRC_STATS;

typedef struct _RC_JOB
{
    struct _RC_JOB *Next;
    PWSTR Source;
    PWSTR Dest;
    RC_INFO Info;
    RC_INFO DestInfo;
    UINT Label;
    BOOL CopyLink;
    BOOL DestExists;
    BOOL SkipData;
    ULONG Attempt;
} RC_JOB, *PRC_JOB;

extern RC_OPTIONS Options;
extern RC_STATS Stats;

/* options.c */
VOID RcInitializeOptions(VOID);
BOOL RcParseCommandLine(_In_ int Count, _In_reads_(Count) PWSTR *Arguments, _Out_ int *Bad);
VOID RcPrintUsage(VOID);
VOID RcPrintOptionsLine(_In_ BOOL Complete);
BOOL RcSaveJob(VOID);
VOID RcSaveDefaults(VOID);

/* output.c */
PVOID RcAlloc(_In_ SIZE_T Size);
PWSTR RcFormat(_In_ PCWSTR Format, ...);
PWSTR RcFormatV(_In_ PCWSTR Format, _In_ va_list Arguments);
PWSTR RcExpandLines(_In_ PCWSTR Text, _Out_ PULONG Length);
VOID RcListAdd(_Inout_ PRC_LIST List, _In_ PCWSTR Item);
BOOL RcOpenLog(_In_ PCWSTR Path, _In_ BOOL Append, _In_ BOOL Unicode);
VOID RcWrite(_In_ PCWSTR Text);
VOID RcPrint(_In_ PCWSTR Format, ...);
VOID RcPrintResource(_In_ UINT Id, ...);
VOID RcPrintError(_In_ DWORD Error, _In_ UINT Verb, _In_ PCWSTR Path);
VOID RcPrintDirectory(_In_ UINT Label, _In_ LONG Count, _In_ PCWSTR Path);
VOID RcPrintFile(_In_ UINT Label, _In_ const RC_INFO *Info, _In_ PCWSTR Name);
VOID RcPrintSummary(_In_ ULONGLONG Elapsed);
VOID RcPrintTime(_In_ UINT Id);
VOID RcLock(VOID);
VOID RcUnlock(VOID);

/* copy.c */
PWSTR RcSystemPath(_In_ PCWSTR Path);
ULONGLONG RcTicks(VOID);
VOID RcEnablePrivilege(_In_ PCWSTR Name);
DWORD RcReadInfo(_In_ PCWSTR Path, _In_ BOOL FollowLink, _Out_ PRC_INFO Info);
DWORD RcCopyFile(_In_ const RC_JOB *Job, _Out_ PUINT Verb);
DWORD RcFixFile(_In_ const RC_JOB *Job, _In_ ULONG Flags, _Out_ PUINT Verb);
DWORD RcCopyLink(_In_ PCWSTR Source, _In_ PCWSTR Dest, _In_ const RC_INFO *Info, _In_ BOOL Directory);
DWORD RcCreatePath(_In_ PCWSTR Path);
DWORD RcFinishDirectory(_In_ PCWSTR Source, _In_ PCWSTR Dest, _In_ const RC_INFO *Info, _In_ BOOL New,
                        _Out_ PUINT Verb);
DWORD RcDeleteFile(_In_ PCWSTR Path, _In_ ULONG Attributes);
DWORD RcDeleteDirectory(_In_ PCWSTR Path, _In_ ULONG Attributes);

/* tree.c */
VOID RcShowProgress(_In_ ULONGLONG Done, _In_ ULONGLONG Size);
VOID RcWaitForHours(VOID);
BOOL RcOpenRoots(VOID);
BOOL RcCopyTree(VOID);
