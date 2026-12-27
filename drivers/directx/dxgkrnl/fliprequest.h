/*
 * PROJECT:     LiberNT graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Translate a retained primary publication into a scanout request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <libernt/rddm/flipgrant.h>

static inline NTSTATUS
DxgkpBuildIndependentPresent(const RXGK_FLIP_REQUEST *Request, D3DKMT_PRESENT *Present)
{
    const RXGK_PRIMARY_FRAME *Frame = &Request->Frame;

    if (Frame->Slot >= Frame->Set.Count || Frame->Set.Count > RTL_NUMBER_OF(Frame->Set.Allocations) ||
        Frame->Interval > 4 || !Frame->Released || !Frame->Set.Device || !Request->Window)
        return STATUS_INVALID_PARAMETER;
    /* TODO: Keep interval-zero frames composed until the display can confirm cancellation of an armed flip. */
    if (!Frame->Interval)
        return STATUS_NOT_SUPPORTED;
    Present->hDevice = Frame->Context ? Frame->Context : Frame->Set.Device;
    Present->hWindow = (HWND)(ULONG_PTR)Request->Window;
    Present->hSource = Frame->Set.Allocations[Frame->Slot];
    Present->Flags.Flip = 1;
    Present->Flags.RestrictVidPnSource = 1;
    Present->VidPnSourceId = Request->Source;
    Present->FlipInterval = Frame->Interval;
    return STATUS_SUCCESS;
}
