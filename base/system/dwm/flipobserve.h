/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nominate a retained flip frame after composing the desktop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <libernt/dwmflip.h>

static const char *
DwmFlipRefusal(const DWM_FRAME_HEADER *Frame, const DWM_WIN *Top, const RECT *Pointer, BOOL DCompBusy)
{
    const ULONG Required = DWM_WINDOW_ACTIVE | DWM_WINDOW_DX_RETAINED;
    const ULONG Excluded = DWM_WINDOW_SHAPED | DWM_WINDOW_DX_CLIPPED | DWM_WINDOW_DX_UNSCALED |
                           DWM_WINDOW_DX_PREMULTIPLIED_ALPHA | DWM_WINDOW_PREMULTIPLIED_ALPHA |
                           DWM_WINDOW_FRAME_ALPHA | DWM_LWA_COLORKEY | DWM_WINDOW_NC_SHADOW;
    ULONG Width = Frame->FlipR - Frame->FlipL, Height = Frame->FlipB - Frame->FlipT;

    if (Pointer && Pointer->left < (LONG)Frame->FlipR && Pointer->right > (LONG)Frame->FlipL &&
        Pointer->top < (LONG)Frame->FlipB && Pointer->bottom > (LONG)Frame->FlipT) return "composed pointer";
    if (Frame->ScreenReadRequest) return "capture";
    if (DCompBusy || Frame->ChromeRequest || Frame->ClosedCount || Frame->DCompPending) return "desktop changes";
    if (!Top->DxGlobalShare || !Top->WindowHandle) return "missing shared frame";
    if ((Top->LayerFlags & Required) != Required) return "inactive or not retained";
    if ((Top->LayerFlags & Excluded) || Top->Alpha != 255) return "layer flags or opacity";
    /* A frame's material lies outside the client area, which the bounds below make the whole window */
    if (Top->BackdropType && (Top->BackdropRegion != DWM_BACKDROP_REGION_NONCLIENT || Top->BackdropNcExtend ||
        Top->BackdropNcExtendLeft || Top->BackdropNcExtendRight || Top->BackdropNcExtendBottom)) return "window material";
    if (Top->BlurFlags) return "blur";
    if (Top->ContentBackdrop) return "content material";
    if (Top->CornerRadius) return "round corners";
    if (Top->DCompTargetFlags) return "composition target";
    if (Top->AnimFlags) return "window animation";
    /* TODO: Keep FP16 and HDR composed until scanout matches DWM's colour processing. */
    if (Top->DxColorSpace) return "colour space";
    if (Top->DxFormat != DWM_DX_FORMAT_B8G8R8A8_UNORM && Top->DxFormat != DWM_DX_FORMAT_R8G8B8A8_UNORM &&
        Top->DxFormat != DWM_DX_FORMAT_R10G10B10A2_UNORM) return "format";
    if (Top->DxRotation > DWM_DX_ROTATION_IDENTITY) return "rotation";
    if (Top->x != Frame->FlipL || Top->y != Frame->FlipT || Top->cx != (LONG)Width || Top->cy != (LONG)Height) return "window bounds";
    if (Top->ClientX || Top->ClientY || Top->DxClientX || Top->DxClientY ||
        Top->ClientWidth != (LONG)Width || Top->ClientHeight != (LONG)Height) return "client bounds";
    if (Top->DxWidth != Width || Top->DxHeight != Height || Top->DxDrawWidth != Width || Top->DxDrawHeight != Height)
        return "buffer size";
    if (Top->DxSourceX || Top->DxSourceY || Top->DxSourceWidth != Width || Top->DxSourceHeight != Height)
        return "source region";
    return NULL;
}

static void
DwmObserveFlip(const DWM_FRAME_HEADER *Frame, const DWM_WIN *Windows, const RECT *Pointer, BOOL DCompBusy)
{
    static const char *Last;
    static ULONGLONG Window;
    static ULONG Lines;
    DWM_DX_SURFACE_EXCHANGE Request = {0};
    const DWM_WIN *Top;
    const char *Reason;

    if (!Frame->FlipWindow || Frame->FlipWindow > Frame->Count || Frame->FlipDirect) return;
    Top = &Windows[Frame->FlipWindow - 1];
    if (!Top->DxUpdateId) return;
    Reason = DwmFlipRefusal(Frame, Top, Pointer, DCompBusy);
    if (!Reason)
    {
        Request.StructSize = sizeof(Request);
        Request.Action = DWM_DX_SURFACE_NOMINATE;
        Request.Window = Top->WindowHandle;
        Request.SurfaceId = Top->SurfaceId;
        Request.Generation = Top->DxGeneration;
        Request.UpdateId = Top->DxUpdateId;
        if ((LONG)NtUserCallOneParam((DWORD_PTR)&Request, DWM_ROUTINE_DXSURFACE) != STATUS_SUCCESS)
            Reason = "USER rejected frame";
    }
    if (Window != Top->WindowHandle)
    {
        Window = Top->WindowHandle;
        Lines = 0;
        Last = NULL;
    }
    if (Reason && Reason != Last && Lines < 16)
    {
        ++Lines;
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL,
                   "DWM: flip nomination refused (%s) format=%lu colour=%lu size=%lux%lu window=(%ld,%ld,%ld,%ld)\n",
                   Reason, Top->DxFormat, Top->DxColorSpace, Top->DxWidth, Top->DxHeight,
                   Top->x, Top->y, Top->x + Top->cx, Top->y + Top->cy);
    }
    Last = Reason;
}
