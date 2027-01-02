/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Paces the attempts to bring back a Direct3D compositor that failed to start
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#define DWM_GPU_RETRY_FIRST_MS 200u
#define DWM_GPU_RETRY_MAX_DOUBLINGS 6u
#define DWM_GPU_START_MAX_FAILURES 4u

typedef enum _DWM_GPU_INITIALIZE_RESULT
{
    DWM_GPU_INITIALIZE_FAILED,
    DWM_GPU_INITIALIZE_READY,
    DWM_GPU_INITIALIZE_PENDING,
    DWM_GPU_INITIALIZE_OUTPUT_FAILED
} DWM_GPU_INITIALIZE_RESULT;

#define DWM_GPU_LEFT_OUT_REDRAWS 3u

typedef enum _DWM_WINDOW_FAILURE
{
    DWM_WINDOW_LEFT_OUT,
    DWM_WINDOW_RETRY_FRAME,
    DWM_WINDOW_DEVICE_FAILED
} DWM_WINDOW_FAILURE;

typedef struct _DWM_GPU_START
{
    BOOL Started;
    BOOL DeviceWorked;
    BOOL Preparing;
    DWORD Last;
    ULONG Failures;
} DWM_GPU_START;

static __inline BOOL
DwmGpuInitializeFailed(DWM_GPU_INITIALIZE_RESULT Result)
{
    return Result != DWM_GPU_INITIALIZE_READY && Result != DWM_GPU_INITIALIZE_PENDING;
}

static __inline DWORD
DwmGpuRetryDelay(ULONG Failures)
{
    return DWM_GPU_RETRY_FIRST_MS << (Failures < DWM_GPU_RETRY_MAX_DOUBLINGS ? Failures : DWM_GPU_RETRY_MAX_DOUBLINGS);
}

static __inline BOOL
DwmGpuRetryDue(DWORD Now, DWORD Last, ULONG Failures)
{
    return Now - Last >= DwmGpuRetryDelay(Failures);
}

static __inline BOOL
DwmGpuStartContinues(DWM_GPU_START *Start, DWM_GPU_INITIALIZE_RESULT Result, DWORD Now)
{
    Start->Last = Now;
    Start->Preparing = Result == DWM_GPU_INITIALIZE_PENDING;
    if (Start->Preparing)
        return TRUE;
    if (Result == DWM_GPU_INITIALIZE_READY)
    {
        Start->Started = TRUE;
        Start->Failures = 0;
        return TRUE;
    }
    if (Result == DWM_GPU_INITIALIZE_OUTPUT_FAILED)
        Start->DeviceWorked = TRUE;
    if (Start->Failures < DWM_GPU_RETRY_MAX_DOUBLINGS)
        ++Start->Failures;
    return Start->Started || (Start->DeviceWorked && Start->Failures < DWM_GPU_START_MAX_FAILURES);
}

/* A window whose picture cannot be drawn is left out of the frame: only a lost device ends the compositor's device */
static __inline DWM_WINDOW_FAILURE
DwmGpuWindowFailure(BOOL PixelsPending, BOOL DeviceLost)
{
    if (DeviceLost)
        return DWM_WINDOW_DEVICE_FAILED;
    return PixelsPending ? DWM_WINDOW_RETRY_FRAME : DWM_WINDOW_LEFT_OUT;
}

/* The frames after one without a window draw everything again, but not forever: then the next damage has to do it */
static __inline BOOL
DwmGpuRedrawAfterLeftOut(ULONG *Frames, BOOL LeftOut)
{
    if (!LeftOut)
    {
        *Frames = 0;
        return FALSE;
    }
    if (*Frames >= DWM_GPU_LEFT_OUT_REDRAWS)
        return FALSE;
    ++*Frames;
    return TRUE;
}

/* An occluded output fetches a frame only after a wake. One wake stands for all damage up to a successful fetch, and a
 * screen read counts as served with the fetch after its copy, so after these the next fetch must not wait for a wake */
static __inline BOOL
DwmGpuOccludedFetchDue(BOOL Fetched, BOOL Held, ULONG ScreenRead)
{
    return !Fetched || Held || ScreenRead != 0;
}
