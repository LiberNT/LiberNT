/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display a compositor output window scans out
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

/* The compositor names each output window after its display: duplicated displays share one rectangle */
static __inline BOOL
DwmGpuOutputDisplay(HWND Window, LUID *AdapterLuid, D3DDDI_VIDEO_PRESENT_SOURCE_ID *VidPnSourceId)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CLOSEADAPTER Close;

    ZeroMemory(&Open, sizeof(Open));
    if (InternalGetWindowText(Window, Open.DeviceName, ARRAYSIZE(Open.DeviceName)) <= 0 ||
        D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return FALSE;
    ZeroMemory(&Close, sizeof(Close));
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    *AdapterLuid = Open.AdapterLuid;
    *VidPnSourceId = Open.VidPnSourceId;
    return TRUE;
}
