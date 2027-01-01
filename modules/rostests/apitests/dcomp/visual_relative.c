/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A visual takes a relative offset and size that leave it where it is, as WinUI sets them on a new one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>

static const GUID IID_Device = {0xc37ea93a, 0xe7aa, 0x450d, {0xb1, 0x6f, 0x97, 0x46, 0xcb, 0x04, 0x07, 0xf3}};
static const GUID IID_VisualPartner = {0x2c4eef28, 0x1bc0, 0x4736, {0xb7, 0xdd, 0xb6, 0x26, 0x92, 0xf9, 0xbd, 0x67}};

typedef HRESULT (STDMETHODCALLTYPE *SET_FLOAT)(void *, FLOAT);
typedef HRESULT (STDMETHODCALLTYPE *CREATE_VISUAL)(void *, void **);
#define SLOT(Object, Index, Type) ((Type)(*(void ***)(Object))[Index])

START_TEST(visual_relative)
{
    static const struct
    {
        UINT Slot;
        PCSTR Name;
    } Setters[] = { { 38, "SetRelativeOffsetX" }, { 39, "SetRelativeOffsetY" }, { 40, "SetRelativeWidth" }, { 41, "SetRelativeHeight" } };
    HRESULT (WINAPI *pCreateDevice)(IDXGIDevice *, REFIID, void **);
    ID3D11Device *D3d = NULL;
    IDXGIDevice *Dxgi = NULL;
    IUnknown *Visual = NULL, *Partner = NULL;
    void *Device = NULL;
    HRESULT hr;
    UINT i;

    pCreateDevice = (void *)GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateDevice");
    ok(pCreateDevice != NULL, "DCompositionCreateDevice is missing\n");
    if (!pCreateDevice)
        return;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                           &D3d, NULL, NULL);
    ok(hr == S_OK, "D3D11CreateDevice gave 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ID3D11Device_QueryInterface(D3d, &IID_IDXGIDevice, (void **)&Dxgi);
    hr = pCreateDevice(Dxgi, &IID_Device, &Device);
    ok(hr == S_OK, "DCompositionCreateDevice gave 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = SLOT(Device, 7, CREATE_VISUAL)(Device, (void **)&Visual);
        ok(hr == S_OK, "CreateVisual gave 0x%08lx\n", hr);
        if (FAILED(hr))
            return;
        hr = IUnknown_QueryInterface(Visual, &IID_VisualPartner, (void **)&Partner);
        ok(hr == S_OK, "the visual has no partner interface, 0x%08lx\n", hr);
        for (i = 0; Partner && i < ARRAYSIZE(Setters); i++)
        {
            hr = SLOT(Partner, Setters[i].Slot, SET_FLOAT)(Partner, 0.0f);
            ok(hr == S_OK, "%s(0) gave 0x%08lx\n", Setters[i].Name, hr);
        }
        if (Partner)
            IUnknown_Release(Partner);
        IUnknown_Release(Visual);
        IUnknown_Release((IUnknown *)Device);
    }
    IDXGIDevice_Release(Dxgi);
    ID3D11Device_Release(D3d);
}
