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
    Present->hDevice = Frame->Context ? Frame->Context : Frame->Set.Device;
    Present->hWindow = (HWND)(ULONG_PTR)Request->Window;
    Present->hSource = Frame->Set.Allocations[Frame->Slot];
    Present->Flags.Flip = 1;
    Present->Flags.RestrictVidPnSource = 1;
    Present->VidPnSourceId = Request->Source;
    /* TODO: tear when the window allows it; an interval of zero waits for the next vertical blank */
    Present->FlipInterval = Frame->Interval ? Frame->Interval : D3DDDI_FLIPINTERVAL_ONE;
    return STATUS_SUCCESS;
}
