/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests IsSupported on device contexts and Direct3D render targets
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <wincodec.h>

static const D2D1_RENDER_TARGET_PROPERTIES Template = { D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                        { DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN },
                                                        0.0f, 0.0f, D2D1_RENDER_TARGET_USAGE_NONE,
                                                        D2D1_FEATURE_LEVEL_DEFAULT };

static BOOL Supported(ID2D1RenderTarget *Target, D2D1_RENDER_TARGET_TYPE Type, DXGI_FORMAT Format,
                      D2D1_ALPHA_MODE Alpha, D2D1_RENDER_TARGET_USAGE Usage)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = Template;

    Props.type = Type;
    Props.pixelFormat.format = Format;
    Props.pixelFormat.alphaMode = Alpha;
    Props.usage = Usage;
    return ID2D1RenderTarget_IsSupported(Target, &Props);
}

/* A target on a Direct3D device is a hardware target, even on a software (WARP) adapter */
static void TestTypes(ID2D1RenderTarget *Target, const char *Name, BOOL Hardware)
{
    ok(Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN,
                 D2D1_RENDER_TARGET_USAGE_NONE), "%s: the default properties are not supported\n", Name);
    ok(Supported(Target, D2D1_RENDER_TARGET_TYPE_SOFTWARE, DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN,
                 D2D1_RENDER_TARGET_USAGE_NONE) == !Hardware, "%s: software rendering support is wrong\n", Name);
    ok(Supported(Target, D2D1_RENDER_TARGET_TYPE_HARDWARE, DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN,
                 D2D1_RENDER_TARGET_USAGE_NONE) == Hardware, "%s: hardware rendering support is wrong\n", Name);
}

static void TestFormats(ID2D1RenderTarget *Target, const char *Name)
{
    ok(Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED,
                 D2D1_RENDER_TARGET_USAGE_NONE), "%s: the target format is not supported\n", Name);
    ok(Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_UNKNOWN,
                 D2D1_RENDER_TARGET_USAGE_NONE), "%s: the target format with any alpha is not supported\n", Name);
    ok(!Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_R8G8B8A8_UNORM, D2D1_ALPHA_MODE_UNKNOWN,
                  D2D1_RENDER_TARGET_USAGE_NONE), "%s: another format is supported\n", Name);
    ok(!Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE,
                  D2D1_RENDER_TARGET_USAGE_NONE), "%s: another alpha mode is supported\n", Name);
    ok(!Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_STRAIGHT,
                  D2D1_RENDER_TARGET_USAGE_NONE), "%s: straight alpha is supported\n", Name);
}

static void TestDeviceContext(ID2D1Factory1 *Factory, IDXGIDevice *DxgiDevice)
{
    D2D1_BITMAP_PROPERTIES1 BitmapProps = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f,
                                            96.0f, D2D1_BITMAP_OPTIONS_TARGET, NULL };
    D2D1_SIZE_U Size = { 4, 4 };
    ID2D1DeviceContext *Context = NULL;
    ID2D1Device *Device = NULL;
    ID2D1Bitmap1 *Bitmap = NULL;
    HRESULT hr;

    hr = ID2D1Factory1_CreateDevice(Factory, DxgiDevice, &Device);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Context);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestTypes((ID2D1RenderTarget *)Context, "device context", TRUE);
        ok(!Supported((ID2D1RenderTarget *)Context, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN,
                      D2D1_ALPHA_MODE_UNKNOWN, D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE),
           "device context: GDI compatibility is supported\n");
        hr = ID2D1DeviceContext_CreateBitmap(Context, Size, NULL, 0, &BitmapProps, &Bitmap);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)Bitmap);
            TestFormats((ID2D1RenderTarget *)Context, "device context");
            ID2D1DeviceContext_SetTarget(Context, NULL);
            ID2D1Bitmap1_Release(Bitmap);
        }
        ID2D1DeviceContext_Release(Context);
    }
    ID2D1Device_Release(Device);
}

static void TestSurfaceTarget(ID2D1Factory1 *Factory, ID3D11Device *D3dDevice)
{
    D3D11_TEXTURE2D_DESC TextureDesc = { 4, 4, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                         D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0,
                                         D3D11_RESOURCE_MISC_GDI_COMPATIBLE };
    D2D1_RENDER_TARGET_PROPERTIES Props = Template;
    ID2D1RenderTarget *Target = NULL;
    ID3D11Texture2D *Texture = NULL;
    IDXGISurface *Surface = NULL;
    HRESULT hr;

    hr = ID3D11Device_CreateTexture2D(D3dDevice, &TextureDesc, NULL, &Texture);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = ID3D11Texture2D_QueryInterface(Texture, &IID_IDXGISurface, (void **)&Surface);
    ok_hr(hr, S_OK);
    Props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    Props.usage = D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE;
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateDxgiSurfaceRenderTarget(Factory, Surface, &Props, &Target);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestTypes(Target, "surface target", TRUE);
        TestFormats(Target, "surface target");
        ok(Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN,
                     D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE), "surface target: GDI compatibility is not supported\n");
        ok(!Supported(Target, D2D1_RENDER_TARGET_TYPE_DEFAULT, DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_UNKNOWN,
                      D2D1_RENDER_TARGET_USAGE_FORCE_BITMAP_REMOTING),
           "surface target: bitmap remoting is supported\n");
        ID2D1RenderTarget_Release(Target);
    }
    if (Surface)
        IDXGISurface_Release(Surface);
    ID3D11Texture2D_Release(Texture);
}

static void TestWicTarget(ID2D1Factory1 *Factory)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = Template;
    ID2D1RenderTarget *Target = NULL;
    IWICImagingFactory *Wic = NULL;
    IWICBitmap *Bitmap = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&Wic);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateBitmap(Wic, 4, 4, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &Bitmap);
    Props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateWicBitmapRenderTarget(Factory, Bitmap, &Props, &Target);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestTypes(Target, "software WIC target", FALSE);
        TestFormats(Target, "software WIC target");
        ID2D1RenderTarget_Release(Target);
    }
    if (Bitmap)
        IWICBitmap_Release(Bitmap);
    if (Wic)
        IWICImagingFactory_Release(Wic);
}

START_TEST(TargetSupport)
{
    ID3D11Device *D3dDevice = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    ID2D1Factory1 *Factory = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Factory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                               D3D11_SDK_VERSION, &D3dDevice, NULL, NULL);
    if (SUCCEEDED(hr))
        hr = ID3D11Device_QueryInterface(D3dDevice, &IID_IDXGIDevice, (void **)&DxgiDevice);
    if (FAILED(hr))
    {
        skip("No software Direct3D device, hr %#lx\n", hr);
    }
    else
    {
        TestDeviceContext(Factory, DxgiDevice);
        TestSurfaceTarget(Factory, D3dDevice);
        TestWicTarget(Factory);
    }

    if (DxgiDevice)
        IDXGIDevice_Release(DxgiDevice);
    if (D3dDevice)
        ID3D11Device_Release(D3dDevice);
    if (Factory)
        ID2D1Factory1_Release(Factory);
    CoUninitialize();
}
