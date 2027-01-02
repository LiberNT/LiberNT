/*
 * PROJECT:     LiberNT Standard Print Processor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Print-processor job state ownership and waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "jobstate.h"

typedef struct _LNT_WINPRINT_JOB
{
    WINPRINT_HANDLE Handle;
    HANDLE StateChange;
    volatile LONG Cancelled;
    volatile LONG Paused;
}
LNT_WINPRINT_JOB, *PLNT_WINPRINT_JOB;

PWINPRINT_HANDLE
LntWinprintAllocateJob(VOID)
{
    PLNT_WINPRINT_JOB pJob = DllAllocSplMem(sizeof(LNT_WINPRINT_JOB));
    DWORD dwErrorCode;

    if (!pJob)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    pJob->StateChange = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!pJob->StateChange)
    {
        dwErrorCode = GetLastError();
        DllFreeSplMem(pJob);
        SetLastError(dwErrorCode);
        return NULL;
    }

    return &pJob->Handle;
}

VOID
LntWinprintFreeJob(PWINPRINT_HANDLE pHandle)
{
    PLNT_WINPRINT_JOB pJob = (PLNT_WINPRINT_JOB)pHandle;

    if (pJob->StateChange)
        CloseHandle(pJob->StateChange);

    DllFreeSplMem(pJob);
}

static VOID
LntWinprintSignalJob(PWINPRINT_HANDLE pHandle)
{
    PLNT_WINPRINT_JOB pJob = (PLNT_WINPRINT_JOB)pHandle;

    SetEvent(pJob->StateChange);
}

BOOL
LntWinprintControlJob(PWINPRINT_HANDLE pHandle, DWORD dwCommand)
{
    PLNT_WINPRINT_JOB pJob = (PLNT_WINPRINT_JOB)pHandle;

    if (dwCommand == JOB_CONTROL_CANCEL || dwCommand == JOB_CONTROL_DELETE)
    {
        InterlockedExchange(&pJob->Cancelled, 1);
        LntWinprintSignalJob(pHandle);
        return TRUE;
    }

    if (dwCommand == JOB_CONTROL_PAUSE)
    {
        InterlockedExchange(&pJob->Paused, 1);
        return TRUE;
    }

    if (dwCommand == JOB_CONTROL_RESUME)
    {
        InterlockedExchange(&pJob->Paused, 0);
        LntWinprintSignalJob(pHandle);
        return TRUE;
    }

    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL
LntWinprintJobCancelledAfterPause(PWINPRINT_HANDLE pHandle)
{
    PLNT_WINPRINT_JOB pJob = (PLNT_WINPRINT_JOB)pHandle;

    while (InterlockedCompareExchange(&pJob->Paused, 0, 0) &&
           !InterlockedCompareExchange(&pJob->Cancelled, 0, 0))
    {
        WaitForSingleObject(pJob->StateChange, INFINITE);
    }

    return InterlockedCompareExchange(&pJob->Cancelled, 0, 0) != 0;
}

DWORD
LntWinprintJobResult(PWINPRINT_HANDLE pHandle)
{
    PLNT_WINPRINT_JOB pJob = (PLNT_WINPRINT_JOB)pHandle;

    return InterlockedCompareExchange(&pJob->Cancelled, 0, 0) ? ERROR_PRINT_CANCELLED : ERROR_SUCCESS;
}
