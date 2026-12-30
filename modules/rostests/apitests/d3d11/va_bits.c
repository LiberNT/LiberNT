/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPU virtual address bits per process on adapters that use the CPU's page tables
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dkmthk.h>

START_TEST(va_bits)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    D3D11_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT va = {0};
    D3DKMT_OPENADAPTERFROMLUID open = {0};
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_CLOSEADAPTER close = {0};
    D3DKMT_WDDM_2_0_CAPS caps = {0};
    IDXGIDevice *dxgi_device = NULL;
    IDXGIAdapter *adapter = NULL;
    ID3D11Device *device = NULL;
    DXGI_ADAPTER_DESC desc;
    SYSTEM_INFO info;
    ULONG_PTR highest;
    UINT bits = 0;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    hr = ID3D11Device_CheckFeatureSupport(device, D3D11_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT, &va, sizeof(va));
    if (FAILED(hr))
    {
        skip("no GPU virtual address support query: %#lx\n", hr);
        ID3D11Device_Release(device);
        return;
    }
    ok(va.MaxGPUVirtualAddressBitsPerProcess >= va.MaxGPUVirtualAddressBitsPerResource, "resource %u, process %u\n",
       va.MaxGPUVirtualAddressBitsPerResource, va.MaxGPUVirtualAddressBitsPerProcess);
    ok(va.MaxGPUVirtualAddressBitsPerResource >= 31, "a resource has %u address bits\n", va.MaxGPUVirtualAddressBitsPerResource);
    if (SUCCEEDED(ID3D11Device_QueryInterface(device, &IID_IDXGIDevice, (void **)&dxgi_device))
            && SUCCEEDED(IDXGIDevice_GetAdapter(dxgi_device, &adapter)) && SUCCEEDED(IDXGIAdapter_GetDesc(adapter, &desc)))
    {
        open.AdapterLuid = desc.AdapterLuid;
        if (D3DKMTOpenAdapterFromLuid(&open) >= 0)
        {
            query.hAdapter = open.hAdapter;
            query.Type = KMTQAITYPE_WDDM_2_0_CAPS;
            query.pPrivateDriverData = &caps;
            query.PrivateDriverDataSize = sizeof(caps);
            if (D3DKMTQueryAdapterInfo(&query) >= 0 && caps.IoMmuSupported && !caps.GpuMmuSupported)
            {
                GetSystemInfo(&info);
                for (highest = (ULONG_PTR)info.lpMaximumApplicationAddress; highest; highest >>= 1)
                    ++bits;
                ok(va.MaxGPUVirtualAddressBitsPerProcess == bits, "an IOMMU adapter has %u bits per process, expected %u\n",
                   va.MaxGPUVirtualAddressBitsPerProcess, bits);
            }
            else
                skip("the adapter has its own GPU MMU\n");
            close.hAdapter = open.hAdapter;
            D3DKMTCloseAdapter(&close);
        }
    }
    if (adapter) IDXGIAdapter_Release(adapter);
    if (dxgi_device) IDXGIDevice_Release(dxgi_device);
    ID3D11Device_Release(device);
}
