/*
 * PROJECT:     LiberNT Direct3D runtimes
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Eligibility and fallback for displayable DXGI flip buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOL NativeFlipPlaneFormat(DXGI_FORMAT Format)
{
    return Format == DXGI_FORMAT_B8G8R8A8_UNORM || Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
           Format == DXGI_FORMAT_R10G10B10A2_UNORM;
}

static inline BOOL NativeFlipCandidate(const DXGI_SWAP_CHAIN_DESC1 *Desc)
{
    return (Desc->SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL || Desc->SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD) &&
           NativeFlipPlaneFormat(Desc->Format) &&
           (Desc->AlphaMode == DXGI_ALPHA_MODE_UNSPECIFIED || Desc->AlphaMode == DXGI_ALPHA_MODE_IGNORE) &&
           !(Desc->Flags & (DXGI_SWAP_CHAIN_FLAG_GDI_COMPATIBLE | DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED |
                            DXGI_SWAP_CHAIN_FLAG_RESTRICTED_CONTENT)) &&
           !Desc->Stereo && Desc->SampleDesc.Count == 1 && !Desc->SampleDesc.Quality && Desc->Scaling != DXGI_SCALING_NONE;
}

static inline DXGI_FORMAT NativeFlipFormat(const D3DKMT_DISPLAYMODE *Mode)
{
    if (Mode->DisplayOrientation != D3DDDI_ROTATION_IDENTITY || Mode->ScanLineOrdering != D3DDDI_VSSLO_PROGRESSIVE ||
        !Mode->Width || !Mode->Height || !Mode->RefreshRate.Numerator || !Mode->RefreshRate.Denominator)
        return DXGI_FORMAT_UNKNOWN;
    switch (Mode->Format)
    {
        case D3DDDIFMT_X8R8G8B8:
        case D3DDDIFMT_A8R8G8B8:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case D3DDDIFMT_X8B8G8R8:
        case D3DDDIFMT_A8B8G8R8:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
        case D3DDDIFMT_A2B10G10R10:
            return DXGI_FORMAT_R10G10B10A2_UNORM;
        default:
            return DXGI_FORMAT_UNKNOWN;
    }
}

static inline BOOL NativeFlipFits(HWND Window, const RECT *Bounds, const DXGI_SWAP_CHAIN_DESC1 *Desc)
{
    RECT Frame, Client;
    LONG Style = GetWindowLongW(Window, GWL_STYLE);
    if (!(Style & WS_VISIBLE) || (Style & (WS_CHILD | WS_MINIMIZE | WS_CAPTION | WS_THICKFRAME)) ||
        (GetWindowLongW(Window, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE)))
        return FALSE;
    return GetWindowRect(Window, &Frame) && GetClientRect(Window, &Client) &&
           Frame.left == Bounds->left && Frame.top == Bounds->top &&
           Frame.right == Bounds->right && Frame.bottom == Bounds->bottom &&
           Client.right == Frame.right - Frame.left && Client.bottom == Frame.bottom - Frame.top &&
           Desc->Width == (UINT)Client.right && Desc->Height == (UINT)Client.bottom;
}

static inline BOOL NativeFlipOutput(HWND Window, const LUID *Render, BOOL *Foreign,
                                    const DXGI_SWAP_CHAIN_DESC1 *Desc, D3DKMT_CURRENTDISPLAYMODE *Mode)
{
    MONITORINFOEXW Info = {0};
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {{0}};
    D3DKMT_CLOSEADAPTER Close = {0};
    BOOL Eligible;
    HMONITOR Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTOPRIMARY);
    Info.cbSize = sizeof(Info);
    if (!Monitor || !GetMonitorInfoW(Monitor, (MONITORINFO *)&Info)) return FALSE;
    CopyMemory(Open.DeviceName, Info.szDevice, sizeof(Info.szDevice));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0) return FALSE;
    *Foreign = Open.AdapterLuid.LowPart != Render->LowPart || Open.AdapterLuid.HighPart != Render->HighPart;
    Eligible = !*Foreign && Open.VidPnSourceId == 0;
    if (Eligible && Desc && NativeFlipFits(Window, &Info.rcMonitor, Desc))
    {
        D3DKMT_ADAPTERTYPE Type = {{{0}}};
        D3DKMT_QUERYADAPTERINFO Query = {0};
        Query.hAdapter = Open.hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        Eligible = D3DKMTQueryAdapterInfo(&Query) == STATUS_SUCCESS && Type.RenderSupported &&
                   Type.DisplaySupported && !Type.SoftwareDevice && !Type.IndirectDisplayDevice;
        Query.Type = KMTQAITYPE_CURRENTDISPLAYMODE;
        Query.pPrivateDriverData = Mode;
        Query.PrivateDriverDataSize = sizeof(*Mode);
        Eligible = Eligible && D3DKMTQueryAdapterInfo(&Query) == STATUS_SUCCESS &&
                   Mode->VidPnSourceId == 0 && NativeFlipFormat(&Mode->DisplayMode) != DXGI_FORMAT_UNKNOWN &&
                   NativeFlipPlaneFormat(Desc->Format) &&
                   Mode->DisplayMode.Width == Desc->Width && Mode->DisplayMode.Height == Desc->Height;
        if (Eligible && NativeFlipFormat(&Mode->DisplayMode) != Desc->Format)
        {
            D3DKMT_MULTIPLANEOVERLAY_SUPPORT Support = {0};
            Query.Type = KMTQAITYPE_MULTIPLANEOVERLAY_SUPPORT;
            Query.pPrivateDriverData = &Support;
            Query.PrivateDriverDataSize = sizeof(Support);
            Eligible = D3DKMTQueryAdapterInfo(&Query) == STATUS_SUCCESS && Support.Supported;
        }
    }
    else Eligible = FALSE;
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return Eligible;
}

static inline BOOL NativeFlipRetry(BOOL *Display, HRESULT Result, BOOL Primary)
{
    if (!*Display || (Result == S_OK && Primary)) return FALSE;
    *Display = FALSE;
    return TRUE;
}
