/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests PdfCreateRenderer of windows.data.pdf.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#include <d3d11.h>
#include <windows.data.pdf.interop.h>

typedef HRESULT (WINAPI *PFN_D3D11_CREATE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *,
                                           UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);

static IDXGIDevice *
CreateDxgiDevice(void)
{
    static const D3D_DRIVER_TYPE Types[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    PFN_D3D11_CREATE pD3D11CreateDevice;
    IDXGIDevice *DxgiDevice;
    ID3D11Device *Device;
    HMODULE D3D11;
    ULONG Index;
    HRESULT hr;

    D3D11 = LoadLibraryW(L"d3d11.dll");
    if (D3D11 == NULL)
        return NULL;
    pD3D11CreateDevice = (PFN_D3D11_CREATE)GetProcAddress(D3D11, "D3D11CreateDevice");
    if (pD3D11CreateDevice == NULL)
        return NULL;

    for (Index = 0; Index < ARRAYSIZE(Types); Index++)
    {
        hr = pD3D11CreateDevice(NULL, Types[Index], NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                                D3D11_SDK_VERSION, &Device, NULL, NULL);
        if (FAILED(hr))
            continue;
        hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
        ID3D11Device_Release(Device);
        if (SUCCEEDED(hr))
            return DxgiDevice;
    }
    return NULL;
}

START_TEST(PdfRenderer)
{
    PFN_PDF_CREATE_RENDERER pPdfCreateRenderer;
    IPdfRendererNative *Renderer;
    IDXGIDevice *DxgiDevice;
    IUnknown *Unknown;
    HMODULE Module;
    ULONG RefCount;
    HRESULT hr;

    Module = LoadLibraryW(L"windows.data.pdf.dll");
    ok(Module != NULL, "LoadLibrary(windows.data.pdf.dll) failed, error %lu\n", GetLastError());
    if (Module == NULL)
        return;

    pPdfCreateRenderer = (PFN_PDF_CREATE_RENDERER)GetProcAddress(Module, "PdfCreateRenderer");
    ok(pPdfCreateRenderer != NULL, "PdfCreateRenderer is not exported\n");
    if (pPdfCreateRenderer == NULL)
        return;

    Renderer = (IPdfRendererNative *)(ULONG_PTR)0xdeadbeef;
    hr = pPdfCreateRenderer(NULL, &Renderer);
    ok(hr == E_INVALIDARG, "PdfCreateRenderer(NULL) returned %#lx\n", hr);
    ok(Renderer == NULL, "PdfCreateRenderer(NULL) left renderer %p\n", Renderer);

    DxgiDevice = CreateDxgiDevice();
    if (DxgiDevice == NULL)
    {
        skip("No Direct3D 11 device\n");
        return;
    }

    Renderer = (IPdfRendererNative *)(ULONG_PTR)0xdeadbeef;
    hr = pPdfCreateRenderer(DxgiDevice, &Renderer);
    ok(hr == S_OK, "PdfCreateRenderer returned %#lx\n", hr);
    ok(Renderer != NULL && Renderer != (IPdfRendererNative *)(ULONG_PTR)0xdeadbeef,
       "PdfCreateRenderer returned renderer %p\n", Renderer);
    if (SUCCEEDED(hr) && Renderer != NULL)
    {
        Unknown = NULL;
        hr = IPdfRendererNative_QueryInterface(Renderer, &IID_IUnknown, (void **)&Unknown);
        ok(hr == S_OK, "QueryInterface(IUnknown) returned %#lx\n", hr);
        ok(Unknown == (IUnknown *)Renderer, "IUnknown %p differs from the renderer %p\n", Unknown, Renderer);
        if (Unknown != NULL)
            IUnknown_Release(Unknown);

        RefCount = IPdfRendererNative_Release(Renderer);
        ok(RefCount == 0, "Release returned %lu\n", RefCount);
    }

    IDXGIDevice_Release(DxgiDevice);
}
