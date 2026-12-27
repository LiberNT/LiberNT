/*
 * PROJECT:     LiberNT graphics scheduler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional priority preemption extension of the scheduler interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/drivers/directx/dxgmms2.h>

typedef struct _DXGMMS2_PREEMPTION_PACKET
{
    ULONGLONG PacketCookie;
    ULONG PriorityClass;
    ULONG SpareFenceId;
    BOOLEAN FixedTargetReady;
} DXGMMS2_PREEMPTION_PACKET;

typedef struct _DXGMMS2_PREEMPTION_STATE DXGMMS2_PREEMPTION_STATE;

typedef ULONG (NTAPI *PDXGMMS2_READ_CLASS)(_In_ ULONGLONG PacketCookie);
typedef ULONG (NTAPI *PDXGMMS2_BEGIN_PREEMPTION)(
    _In_ DXGMMS2_SCHEDULER_HANDLE Scheduler,
    _In_ const DXGMMS2_PREEMPTION_STATE *State,
    _In_opt_ PDXGMMS2_READ_CLASS ReadClass);

typedef struct _DXGMMS2_PRIORITY_INTERFACE
{
    DXGMMS2_SCHEDULER_INTERFACE_V1 Scheduler;
    PDXGMMS2_BEGIN_PREEMPTION BeginPreemption;
} DXGMMS2_PRIORITY_INTERFACE;
