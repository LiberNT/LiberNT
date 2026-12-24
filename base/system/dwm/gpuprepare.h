/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Prepares the compositor's Direct3D device off the compose thread and checks it still fits
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

typedef BOOL (*DWM_GPU_PREPARE_ROUTINE)(void *Context);

typedef struct _DWM_GPU_PREPARE
{
    DWM_GPU_PREPARE_ROUTINE Routine;
    void *Context;
    HANDLE Thread;
    DWORD Owner;
    BOOL Started;
    BOOL Ok;
    volatile LONG Finished;
} DWM_GPU_PREPARE;

static DWORD WINAPI
DwmGpuPrepareThread(LPVOID Parameter)
{
    DWM_GPU_PREPARE *Prepare = (DWM_GPU_PREPARE *)Parameter;

    Prepare->Ok = Prepare->Routine(Prepare->Context);
    InterlockedExchange(&Prepare->Finished, 1);
    PostThreadMessageW(Prepare->Owner, WM_NULL, 0, 0);
    return 0;
}

static __inline BOOL
DwmGpuPrepareStarted(const DWM_GPU_PREPARE *Prepare)
{
    return Prepare->Started;
}

static __inline BOOL
DwmGpuPrepareRunning(DWM_GPU_PREPARE *Prepare)
{
    return Prepare->Started && InterlockedCompareExchange(&Prepare->Finished, 0, 0) == 0;
}

static __inline void
DwmGpuPrepareStart(DWM_GPU_PREPARE *Prepare, DWM_GPU_PREPARE_ROUTINE Routine, void *Context)
{
    if (Prepare->Started)
        return;
    Prepare->Routine = Routine;
    Prepare->Context = Context;
    Prepare->Owner = GetCurrentThreadId();
    Prepare->Ok = FALSE;
    Prepare->Finished = 0;
    Prepare->Started = TRUE;
    Prepare->Thread = CreateThread(NULL, 0, DwmGpuPrepareThread, Prepare, 0, NULL);
    if (Prepare->Thread == NULL)
    {
        Prepare->Ok = Routine(Context);
        Prepare->Finished = 1;
    }
}

/* FALSE when Stop is signaled before the preparation ends */
static __inline BOOL
DwmGpuPrepareWait(DWM_GPU_PREPARE *Prepare, HANDLE Stop)
{
    HANDLE Handles[2] = { Stop, Prepare->Thread };
    DWORD Wait;
    MSG Message;

    while (DwmGpuPrepareRunning(Prepare))
    {
        Wait = MsgWaitForMultipleObjects(2, Handles, FALSE, INFINITE, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0)
            return FALSE;
        if (Wait == WAIT_FAILED)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
    return TRUE;
}

static __inline BOOL
DwmGpuPrepareFinish(DWM_GPU_PREPARE *Prepare)
{
    BOOL Ok;

    if (!Prepare->Started)
        return FALSE;
    if (Prepare->Thread != NULL)
    {
        WaitForSingleObject(Prepare->Thread, INFINITE);
        CloseHandle(Prepare->Thread);
        Prepare->Thread = NULL;
    }
    Ok = Prepare->Ok;
    Prepare->Ok = FALSE;
    Prepare->Started = FALSE;
    return Ok;
}

static __inline BOOL
DwmGpuPreparedForPrimary(BOOL PrimaryKnown, LUID Primary, LUID PreparedFor)
{
    return PrimaryKnown && Primary.LowPart == PreparedFor.LowPart && Primary.HighPart == PreparedFor.HighPart;
}
