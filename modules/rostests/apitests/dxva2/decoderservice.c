/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DXVA2 decoder service on the display driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <wine/test.h>
#include <windows.h>
#include <d3d9.h>
#include <initguid.h>
#include <dxva2api.h>

#define MICROSOFT_VENDOR_ID 0x1414

static HWND CreateTestWindow(void)
{
    return CreateWindowExW(0, L"static", L"dxva2", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
}

static IDirect3DDevice9 *CreateTestDevice(IDirect3D9 *D3D, HWND Window)
{
    D3DPRESENT_PARAMETERS Params;
    IDirect3DDevice9 *Device = NULL;

    ZeroMemory(&Params, sizeof(Params));
    Params.Windowed = TRUE;
    Params.hDeviceWindow = Window;
    Params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Params.BackBufferFormat = D3DFMT_X8R8G8B8;
    Params.BackBufferWidth = 640;
    Params.BackBufferHeight = 480;
    if (FAILED(IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window,
            D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &Params, &Device)))
        return NULL;
    return Device;
}

static void TestDecodeFrame(IDirectXVideoDecoder *Decoder, IDirect3DSurface9 *Target)
{
    HANDLE Completion = NULL;
    void *Data = NULL;
    UINT Size = 0;
    HRESULT hr;

    hr = IDirectXVideoDecoder_BeginFrame(Decoder, Target, NULL);
    ok(hr == S_OK, "BeginFrame failed %#lx\n", hr);
    if (hr != S_OK)
        return;
    hr = IDirectXVideoDecoder_GetBuffer(Decoder, DXVA2_PictureParametersBufferType, &Data, &Size);
    ok(hr == S_OK, "GetBuffer failed %#lx\n", hr);
    ok(hr != S_OK || (Data != NULL && Size != 0), "buffer %p size %u\n", Data, Size);
    if (hr == S_OK)
    {
        hr = IDirectXVideoDecoder_ReleaseBuffer(Decoder, DXVA2_PictureParametersBufferType);
        ok(hr == S_OK, "ReleaseBuffer failed %#lx\n", hr);
    }
    hr = IDirectXVideoDecoder_EndFrame(Decoder, &Completion);
    trace("EndFrame of a frame without data returned %#lx\n", hr);
}

static void TestCreateDecoder(IDirectXVideoDecoderService *Service, const GUID *Guids, UINT Count)
{
    DXVA2_ConfigPictureDecode *Configs = NULL;
    IDirect3DSurface9 *Surfaces[24];
    IDirectXVideoDecoder *Decoder = NULL;
    DXVA2_VideoDesc Desc;
    UINT ConfigCount = 0, i;
    HRESULT hr;

    for (i = 0; i < Count; i++)
    {
        if (IsEqualGUID(&Guids[i], &DXVA2_ModeH264_E))
            break;
    }
    if (i == Count)
    {
        skip("no H.264 VLD decoder\n");
        return;
    }

    ZeroMemory(&Desc, sizeof(Desc));
    Desc.SampleWidth = 1920;
    Desc.SampleHeight = 1088;
    Desc.Format = (D3DFORMAT)MAKEFOURCC('N', 'V', '1', '2');
    Desc.InputSampleFreq.Numerator = Desc.OutputFrameFreq.Numerator = 30;
    Desc.InputSampleFreq.Denominator = Desc.OutputFrameFreq.Denominator = 1;
    hr = IDirectXVideoDecoderService_GetDecoderConfigurations(Service, &DXVA2_ModeH264_E, &Desc, NULL,
            &ConfigCount, &Configs);
    ok(hr == S_OK, "GetDecoderConfigurations failed %#lx\n", hr);
    if (hr != S_OK)
        return;
    ok(ConfigCount != 0 && Configs != NULL, "%u configurations\n", ConfigCount);
    if (!ConfigCount || !Configs)
    {
        CoTaskMemFree(Configs);
        return;
    }

    ZeroMemory(Surfaces, sizeof(Surfaces));
    hr = IDirectXVideoDecoderService_CreateSurface(Service, Desc.SampleWidth, Desc.SampleHeight,
            ARRAYSIZE(Surfaces) - 1, Desc.Format, D3DPOOL_DEFAULT, 0, DXVA2_VideoDecoderRenderTarget,
            Surfaces, NULL);
    ok(hr == S_OK, "CreateSurface failed %#lx\n", hr);
    if (hr == S_OK)
    {
        hr = IDirectXVideoDecoderService_CreateVideoDecoder(Service, &DXVA2_ModeH264_E, &Desc, &Configs[0],
                Surfaces, ARRAYSIZE(Surfaces), &Decoder);
        ok(hr == S_OK, "CreateVideoDecoder failed %#lx\n", hr);
        if (Decoder)
        {
            TestDecodeFrame(Decoder, Surfaces[0]);
            IDirectXVideoDecoder_Release(Decoder);
        }
        for (i = 0; i < ARRAYSIZE(Surfaces); i++)
        {
            if (Surfaces[i])
                IDirect3DSurface9_Release(Surfaces[i]);
        }
    }
    CoTaskMemFree(Configs);
}

START_TEST(decoderservice)
{
    IDirectXVideoDecoderService *Service;
    D3DADAPTER_IDENTIFIER9 Identifier;
    BOOL SoftwareAdapter;
    IDirect3DDevice9 *Device;
    D3DFORMAT *Formats;
    IDirect3D9 *D3D;
    UINT Count, FormatCount, i;
    GUID *Guids;
    HWND Window;
    HRESULT hr;

    D3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (!D3D)
    {
        skip("no Direct3D 9\n");
        return;
    }
    Window = CreateTestWindow();
    Device = CreateTestDevice(D3D, Window);
    if (!Device)
    {
        skip("no hardware Direct3D 9 device\n");
        DestroyWindow(Window);
        IDirect3D9_Release(D3D);
        return;
    }

    ZeroMemory(&Identifier, sizeof(Identifier));
    hr = IDirect3D9_GetAdapterIdentifier(D3D, D3DADAPTER_DEFAULT, 0, &Identifier);
    ok(hr == S_OK, "GetAdapterIdentifier failed %#lx\n", hr);
    SoftwareAdapter = Identifier.VendorId == MICROSOFT_VENDOR_ID;
    trace("adapter %s, vendor %#lx, device %#lx\n", Identifier.Description, Identifier.VendorId, Identifier.DeviceId);

    hr = DXVA2CreateVideoService(Device, &IID_IDirectXVideoDecoderService, (void **)&Service);
    ok(hr == S_OK, "DXVA2CreateVideoService failed %#lx\n", hr);
    if (hr == S_OK)
    {
        Count = 0xdeadbeef;
        Guids = NULL;
        hr = IDirectXVideoDecoderService_GetDecoderDeviceGuids(Service, &Count, &Guids);
        if (SoftwareAdapter)
            ok(hr == E_FAIL, "GetDecoderDeviceGuids returned %#lx on the Microsoft software adapter\n", hr);
        else
            ok(hr == S_OK, "GetDecoderDeviceGuids failed %#lx\n", hr);
        if (hr == S_OK)
        {
            ok(Count != 0xdeadbeef, "count not written\n");
            ok(!Count || Guids != NULL, "%u guids without a list\n", Count);
            for (i = 0; i < Count && Guids; i++)
            {
                FormatCount = 0;
                Formats = NULL;
                hr = IDirectXVideoDecoderService_GetDecoderRenderTargets(Service, &Guids[i], &FormatCount, &Formats);
                ok(hr == S_OK, "guid %u: GetDecoderRenderTargets failed %#lx\n", i, hr);
                ok(hr != S_OK || FormatCount != 0, "guid %u: no render target format\n", i);
                CoTaskMemFree(Formats);
            }
            trace("%u decoder guids\n", Count);
            if (Guids)
                TestCreateDecoder(Service, Guids, Count);
            CoTaskMemFree(Guids);
        }
        IDirectXVideoDecoderService_Release(Service);
    }

    IDirect3DDevice9_Release(Device);
    DestroyWindow(Window);
    IDirect3D9_Release(D3D);
}
