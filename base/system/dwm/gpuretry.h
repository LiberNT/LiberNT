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

#define DWM_GPU_PREPARE_MS 3000u
#define DWM_GPU_FAULT_LIMIT 3u
#define DWM_GPU_SOFTWARE_MS 3000u
#define DWM_GPU_GIVE_UP_MS 10000u
#define DWM_GPU_DEFERRAL_LIMIT 10u

typedef struct _DWM_GPU_FAULTS
{
    ULONG Count;
    DWORD Since;
    BOOL Software;
} DWM_GPU_FAULTS;

typedef enum _DWM_GPU_RECOVERY
{
    DwmGpuRecoverNative,
    DwmGpuRecoverSoftware,
    DwmGpuRecoverNever
} DWM_GPU_RECOVERY;

static __inline DWM_GPU_RECOVERY
DwmGpuFault(DWM_GPU_FAULTS *Faults, DWORD Now)
{
    if (Faults->Count++ == 0)
    {
        Faults->Since = Now;
        Faults->Software = FALSE;
    }
    if (Faults->Count < DWM_GPU_FAULT_LIMIT || Now - Faults->Since < DWM_GPU_SOFTWARE_MS)
        return DwmGpuRecoverNative;
    if (Faults->Software && Now - Faults->Since >= DWM_GPU_GIVE_UP_MS)
        return DwmGpuRecoverNever;
    Faults->Software = TRUE;
    return DwmGpuRecoverSoftware;
}

static __inline DWM_GPU_RECOVERY
DwmGpuAttachAgain(DWM_GPU_RECOVERY Last, BOOL GaveUp)
{
    return Last == DwmGpuRecoverNative && !GaveUp ? DwmGpuRecoverSoftware : DwmGpuRecoverNever;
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
