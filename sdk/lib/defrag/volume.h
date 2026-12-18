/*
 * PROJECT:     LiberNT Drive Optimization Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mounted volumes, their media and the state shared by the tools
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "defrag.h"

typedef enum _DEFRAG_MEDIA
{
    DefragMediaHardDisk,
    DefragMediaSolidState,
    DefragMediaRemovable
} DEFRAG_MEDIA;

typedef enum _DEFRAG_OPERATION
{
    DefragOperationAnalyze,
    DefragOperationDefragment,
    DefragOperationConsolidate,
    DefragOperationRetrim
} DEFRAG_OPERATION;

typedef BOOL (*PDEFRAG_VOLUME_PROGRESS)(_In_opt_ PVOID Context, _In_ DEFRAG_PHASE Phase, _In_ ULONG Percent);

typedef struct _DEFRAG_SHARED_STATE
{
    volatile LONG Operation;
    volatile LONG Percent;
} DEFRAG_SHARED_STATE, *PDEFRAG_SHARED_STATE;

typedef struct _DEFRAG_VOLUME
{
    WCHAR Root[MAX_PATH + 2];
    WCHAR Name[64];
    WCHAR Label[MAX_PATH + 1];
    WCHAR FileSystem[MAX_PATH + 1];
    HANDLE Handle;
    HANDLE Section;
    PDEFRAG_SHARED_STATE State;
    PDEFRAG_VOLUME_PROGRESS Progress;
    PVOID ProgressContext;
} DEFRAG_VOLUME, *PDEFRAG_VOLUME;

typedef struct _DEFRAG_HISTORY
{
    FILETIME Time;
    ULONG Operation;
    ULONG Percent;
} DEFRAG_HISTORY, *PDEFRAG_HISTORY;

/* Takes a drive with its colon, a mount point or a volume name. Only a volume opened with Access can be used further. */
DWORD DefragOpenVolume(_In_ PCWSTR Path, _In_ BOOL Access, _Out_ PDEFRAG_VOLUME Volume);
VOID DefragCloseVolume(_Inout_ PDEFRAG_VOLUME Volume);
VOID DefragInitializeBackend(_In_ PDEFRAG_VOLUME Volume, _Out_ DEFRAG_BACKEND *Backend);
DEFRAG_MEDIA DefragQueryMedia(_In_ const DEFRAG_VOLUME *Volume);

/* Claims the volume for one operation at a time. The claim ends with DefragCloseVolume or with the process. */
DWORD DefragClaimVolume(_Inout_ PDEFRAG_VOLUME Volume, _In_ DEFRAG_OPERATION Operation);
BOOL DefragQueryRunning(_In_ const DEFRAG_VOLUME *Volume, _Out_ DEFRAG_OPERATION *Operation, _Out_ PULONG Percent);

BOOL DefragReadHistory(_In_ const DEFRAG_VOLUME *Volume, _Out_ PDEFRAG_HISTORY History);
VOID DefragWriteHistory(_In_ const DEFRAG_VOLUME *Volume, _In_ DEFRAG_OPERATION Operation, _In_ ULONG Percent);
BOOL DefragIsElevated(VOID);
