/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells whether a Direct3D 11 device runs on a software adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static BOOL IsSoftwareDevice(ID3D11Device *Device)
{
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    DXGI_ADAPTER_DESC Desc = {};
    BOOL Software = FALSE;

    if (SUCCEEDED(Device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&DxgiDevice))))
    {
        if (SUCCEEDED(DxgiDevice->GetAdapter(&Adapter)))
        {
            Software = SUCCEEDED(Adapter->GetDesc(&Desc)) && Desc.VendorId == 0x1414;
            Adapter->Release();
        }
        DxgiDevice->Release();
    }
    return Software;
}
