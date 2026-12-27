/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nominate a retained flip frame after composing the desktop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <libernt/dwmflip.h>

static void
DwmObserveFlip(const DWM_FRAME_HEADER *Frame, const DWM_WIN *Windows, BOOL Pointer)
{
    const ULONG Required = DWM_WINDOW_ACTIVE | DWM_WINDOW_DX_RETAINED;
    const ULONG Excluded = DWM_WINDOW_SHAPED | DWM_WINDOW_DX_CLIPPED | DWM_WINDOW_DX_UNSCALED |
                           DWM_WINDOW_DX_PREMULTIPLIED_ALPHA | DWM_WINDOW_PREMULTIPLIED_ALPHA |
                           DWM_WINDOW_FRAME_ALPHA | DWM_LWA_COLORKEY | DWM_WINDOW_NC_SHADOW;
    DWM_DX_SURFACE_EXCHANGE Request = {0};
    const DWM_WIN *Top;
    ULONG Width = Frame->ScreenW, Height = Frame->ScreenH;

    if (!Frame->Count || Frame->Displays != 1 || Pointer || Frame->ScreenReadRequest ||
        Frame->ChromeRequest || Frame->ClosedCount || Frame->DCompPending)
        return;

    Top = &Windows[Frame->Count - 1];
    if (!Top->DxUpdateId || !Top->DxGlobalShare || !Top->WindowHandle ||
        (Top->LayerFlags & (Required | Excluded)) != Required || Top->Alpha != 255 ||
        Top->BlurFlags || Top->BackdropType || Top->ContentBackdrop || Top->CornerRadius ||
        Top->DCompTargetFlags || Top->AnimFlags || Top->DxColorSpace || Top->DxRotation > DWM_DX_ROTATION_IDENTITY ||
        (Top->DxFormat != DWM_DX_FORMAT_B8G8R8A8_UNORM && Top->DxFormat != DWM_DX_FORMAT_R8G8B8A8_UNORM) ||
        Top->x || Top->y || Top->ClientX || Top->ClientY || Top->DxClientX || Top->DxClientY ||
        Top->cx != (LONG)Width || Top->cy != (LONG)Height ||
        Top->ClientWidth != (LONG)Width || Top->ClientHeight != (LONG)Height ||
        Top->DxWidth != Width || Top->DxHeight != Height || Top->DxDrawWidth != Width || Top->DxDrawHeight != Height ||
        Top->DxSourceX || Top->DxSourceY || Top->DxSourceWidth != Width || Top->DxSourceHeight != Height)
        return;

    Request.StructSize = sizeof(Request);
    Request.Action = DWM_DX_SURFACE_NOMINATE;
    Request.Window = Top->WindowHandle;
    Request.SurfaceId = Top->SurfaceId;
    Request.Generation = Top->DxGeneration;
    Request.UpdateId = Top->DxUpdateId;
    (void)NtUserCallOneParam((DWORD_PTR)&Request, DWM_ROUTINE_DXSURFACE);
}
