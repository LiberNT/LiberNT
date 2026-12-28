/*
 * PROJECT:     LiberNT Direct3D 11 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional shared primaries for retained flip buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include "../dxgi/flip_display.h"

static inline BOOL NativeOptionalPrimary(DXGI_DDI_PRIMARY_DESC *Primary, const D3DKMT_DISPLAYMODE *Mode, DXGI_FORMAT Format)
{
    if (NativeFlipFormat(Mode) == DXGI_FORMAT_UNKNOWN || !NativeFlipPlaneFormat(Format)) return FALSE;
    Primary->ModeDesc.Format = Format;
    Primary->Flags = DXGI_DDI_PRIMARY_OPTIONAL;
    Primary->ModeDesc.Width = Mode->Width;
    Primary->ModeDesc.Height = Mode->Height;
    Primary->ModeDesc.RefreshRate.Numerator = Mode->RefreshRate.Numerator;
    Primary->ModeDesc.RefreshRate.Denominator = Mode->RefreshRate.Denominator;
    Primary->ModeDesc.ScanlineOrdering = DXGI_DDI_MODE_SCANLINE_ORDER_PROGRESSIVE;
    Primary->ModeDesc.Rotation = DXGI_DDI_MODE_ROTATION_IDENTITY;
    return TRUE;
}

static inline BOOL NativeCanScanOut(const DXGI_DDI_PRIMARY_DESC *Primary, D3DKMT_HANDLE Allocation, D3DKMT_HANDLE Share)
{
    return Allocation && Share && !(Primary->DriverFlags & DXGI_DDI_PRIMARY_DRIVER_FLAG_NO_SCANOUT);
}

static inline BOOL NativePresentBindings(D3D11DDIARG_CREATERESOURCE *Args, BOOL Present,
                                         DXGI_DDI_PRIMARY_DESC *Primary, BOOL Displayable)
{
    BOOL Shared = Present && (!Primary || (Primary->Flags & DXGI_DDI_PRIMARY_OPTIONAL));
    Args->pPrimaryDesc = Primary;
    if (Present) Args->BindFlags |= D3D10_DDI_BIND_PRESENT;
    if (Shared)
    {
        Args->BindFlags |= D3D10_DDI_BIND_SHADER_RESOURCE;
        Args->MiscFlags |= D3D10_DDI_RESOURCE_MISC_SHARED;
    }
    if (Primary && Displayable) Args->MiscFlags |= D3DWDDM2_0DDI_RESOURCE_MISC_DISPLAYABLE_SURFACE;
    return Shared;
}
