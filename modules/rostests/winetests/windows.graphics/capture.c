/*
 * PROJECT:     LiberNT WinRT Windows.Graphics.Capture tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Pin Windows.Graphics.Capture activation, item creation, frame pool, and session capture (LNT-80)
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#define COBJMACROS
#include <initguid.h>
#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "winstring.h"
#include "roapi.h"
#include "d3d11.h"
#include "dxgi.h"
#include "winuser.h"

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Graphics
#define WIDL_using_Windows_Graphics_Capture
#define WIDL_using_Windows_Graphics_DirectX
#define WIDL_using_Windows_Graphics_DirectX_Direct3D11
#define WIDL_using_Windows_System
#define WIDL_using_Windows_UI
#define WIDL_using_Windows_UI_Composition
#include "windows.graphics.capture.h"
#include "windows.graphics.capture.interop.h"
#include "windows.graphics.directx.direct3d11.interop.h"

#include "wine/test.h"

typedef HRESULT (WINAPI *PFN_CreateDirect3D11DeviceFromDXGIDevice)(IDXGIDevice *, IInspectable **);

static HANDLE g_frame_event;
static LONG g_arrived_count;

struct test_frame_handler
{
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable iface;
    LONG ref;
};

static HRESULT WINAPI test_handler_QueryInterface(
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *iface,
    REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) ||
        IsEqualGUID(iid, &IID_ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable))
    {
        *out = iface;
        iface->lpVtbl->AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI test_handler_AddRef(
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *iface)
{
    return InterlockedIncrement(&((struct test_frame_handler *)iface)->ref);
}

static ULONG WINAPI test_handler_Release(
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *iface)
{
    return InterlockedDecrement(&((struct test_frame_handler *)iface)->ref);
}

static HRESULT WINAPI test_handler_Invoke(
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *iface,
    IDirect3D11CaptureFramePool *sender, IInspectable *args)
{
    InterlockedIncrement(&g_arrived_count);
    if (g_frame_event)
        SetEvent(g_frame_event);
    return S_OK;
}

static const ITypedEventHandler_Direct3D11CaptureFramePool_IInspectableVtbl test_handler_vtbl =
{
    test_handler_QueryInterface,
    test_handler_AddRef,
    test_handler_Release,
    test_handler_Invoke,
};

static void test_capture_factories_and_monitor(void)
{
    HSTRING hs = NULL;
    IActivationFactory *af = NULL;
    IGraphicsCaptureSessionStatics *sess_statics = NULL;
    IGraphicsCaptureItemInterop *item_interop = NULL;
    IGraphicsCaptureItem *item = NULL;
    IGraphicsCaptureItem *bad_item = NULL;
    IDirect3D11CaptureFramePoolStatics2 *pool_statics2 = NULL;
    IDirect3D11CaptureFramePool *pool = NULL;
    IGraphicsCaptureSession *session = NULL;
    IDirect3D11CaptureFrame *frame = NULL;
    IDirect3DSurface *surf = NULL;
    IDirect3DDxgiInterfaceAccess *access = NULL;
    ID3D11Texture2D *tex = NULL;
    IClosable *closable = NULL;
    HMONITOR hmon;
    SizeInt32 item_size = { 0, 0 };
    HSTRING name = NULL;
    boolean supported = FALSE;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE, "RoInitialize failed: %#lx\n", hr);

    /* 1. GraphicsCaptureSession::IsSupported */
    hr = WindowsCreateString(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession,
                             wcslen(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession), &hs);
    ok(hr == S_OK, "WindowsCreateString failed: %#lx\n", hr);
    hr = RoGetActivationFactory(hs, &IID_IActivationFactory, (void **)&af);
    WindowsDeleteString(hs);
    ok(hr == S_OK && af != NULL, "GraphicsCaptureSession factory failed: %#lx\n", hr);
    if (FAILED(hr) || !af)
        goto done;

    hr = IActivationFactory_QueryInterface(af, &IID_IGraphicsCaptureSessionStatics, (void **)&sess_statics);
    IActivationFactory_Release(af);
    af = NULL;
    ok(hr == S_OK && sess_statics != NULL, "QI IGraphicsCaptureSessionStatics failed: %#lx\n", hr);
    if (SUCCEEDED(hr) && sess_statics)
    {
        hr = IGraphicsCaptureSessionStatics_IsSupported(sess_statics, &supported);
        ok(hr == S_OK && supported == TRUE, "IsSupported failed: %#lx supported=%u\n", hr, supported);
        IGraphicsCaptureSessionStatics_Release(sess_statics);
    }

    /* 2. GraphicsCaptureItemInterop::CreateForMonitor + invalid argument checks */
    hr = WindowsCreateString(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem,
                             wcslen(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem), &hs);
    ok(hr == S_OK, "WindowsCreateString failed: %#lx\n", hr);
    hr = RoGetActivationFactory(hs, &IID_IGraphicsCaptureItemInterop, (void **)&item_interop);
    WindowsDeleteString(hs);
    ok(hr == S_OK && item_interop != NULL, "GraphicsCaptureItem interop factory failed: %#lx\n", hr);
    if (FAILED(hr) || !item_interop)
        goto done;

    hr = IGraphicsCaptureItemInterop_CreateForMonitor(item_interop, NULL, &IID_IGraphicsCaptureItem, (void **)&bad_item);
    ok(hr == E_INVALIDARG && bad_item == NULL, "CreateForMonitor(NULL) got %#lx\n", hr);

    hr = IGraphicsCaptureItemInterop_CreateForWindow(item_interop, NULL, &IID_IGraphicsCaptureItem, (void **)&bad_item);
    ok(hr == E_INVALIDARG && bad_item == NULL, "CreateForWindow(NULL) got %#lx\n", hr);

    hmon = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    ok(hmon != NULL, "MonitorFromPoint failed\n");
    if (hmon)
    {
        hr = IGraphicsCaptureItemInterop_CreateForMonitor(item_interop, hmon, &IID_IGraphicsCaptureItem, (void **)&item);
        ok(hr == S_OK && item != NULL, "CreateForMonitor failed: %#lx\n", hr);
        if (SUCCEEDED(hr) && item)
        {
            hr = IGraphicsCaptureItem_get_Size(item, &item_size);
            ok(hr == S_OK && item_size.Width > 0 && item_size.Height > 0,
               "get_Size failed: %#lx (%dx%d)\n", hr, item_size.Width, item_size.Height);
            hr = IGraphicsCaptureItem_get_DisplayName(item, &name);
            ok(hr == S_OK, "get_DisplayName failed: %#lx\n", hr);
            if (name)
                WindowsDeleteString(name);
        }
    }
    IGraphicsCaptureItemInterop_Release(item_interop);

    /* 3. Direct3D11CaptureFramePoolStatics2 activation */
    hr = WindowsCreateString(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool,
                             wcslen(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool), &hs);
    ok(hr == S_OK, "WindowsCreateString failed: %#lx\n", hr);
    hr = RoGetActivationFactory(hs, &IID_IDirect3D11CaptureFramePoolStatics2, (void **)&pool_statics2);
    WindowsDeleteString(hs);
    ok(hr == S_OK && pool_statics2 != NULL, "Direct3D11CaptureFramePool factory failed: %#lx\n", hr);

    if (SUCCEEDED(hr) && pool_statics2 && item)
    {
        HMODULE d3d11_mod = LoadLibraryW(L"d3d11.dll");
        PFN_CreateDirect3D11DeviceFromDXGIDevice pCreateWinRtDev = d3d11_mod
            ? (PFN_CreateDirect3D11DeviceFromDXGIDevice)GetProcAddress(d3d11_mod, "CreateDirect3D11DeviceFromDXGIDevice")
            : NULL;
        ID3D11Device *d3d_dev = NULL;
        ID3D11DeviceContext *d3d_ctx = NULL;
        IDXGIDevice *dxgi_dev = NULL;
        IInspectable *insp_dev = NULL;
        IDirect3DDevice *winrt_dev = NULL;

        if (pCreateWinRtDev &&
            SUCCEEDED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
                                        D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                                        D3D11_SDK_VERSION, &d3d_dev, NULL, &d3d_ctx)) &&
            SUCCEEDED(ID3D11Device_QueryInterface(d3d_dev, &IID_IDXGIDevice, (void **)&dxgi_dev)) &&
            SUCCEEDED(pCreateWinRtDev(dxgi_dev, &insp_dev)) &&
            SUCCEEDED(IInspectable_QueryInterface(insp_dev, &IID_IDirect3DDevice, (void **)&winrt_dev)))
        {
            SizeInt32 cap_size = { 320, 240 };
            struct test_frame_handler handler = { { &test_handler_vtbl }, 1 };
            EventRegistrationToken tok = { 0 };

            hr = IDirect3D11CaptureFramePoolStatics2_CreateFreeThreaded(
                pool_statics2, winrt_dev, DirectXPixelFormat_B8G8R8A8UIntNormalized, 2, cap_size, &pool);
            ok(hr == S_OK && pool != NULL, "CreateFreeThreaded failed: %#lx\n", hr);

            if (SUCCEEDED(hr) && pool)
            {
                frame = (IDirect3D11CaptureFrame *)0x1;
                hr = IDirect3D11CaptureFramePool_TryGetNextFrame(pool, &frame);
                ok(hr == S_OK && frame == NULL, "empty TryGetNextFrame got %#lx frame=%p\n", hr, frame);

                g_arrived_count = 0;
                g_frame_event = CreateEventW(NULL, TRUE, FALSE, NULL);
                hr = IDirect3D11CaptureFramePool_add_FrameArrived(pool, &handler.iface, &tok);
                ok(hr == S_OK && tok.value != 0, "add_FrameArrived failed: %#lx\n", hr);

                hr = IDirect3D11CaptureFramePool_CreateCaptureSession(pool, item, &session);
                ok(hr == S_OK && session != NULL, "CreateCaptureSession failed: %#lx\n", hr);

                if (SUCCEEDED(hr) && session)
                {
                    hr = IGraphicsCaptureSession_StartCapture(session);
                    ok(hr == S_OK, "StartCapture failed: %#lx\n", hr);
                    if (SUCCEEDED(hr) && WaitForSingleObject(g_frame_event, 2000) == WAIT_OBJECT_0)
                    {
                        hr = IDirect3D11CaptureFramePool_TryGetNextFrame(pool, &frame);
                        ok(hr == S_OK && frame != NULL, "TryGetNextFrame failed: %#lx\n", hr);
                        if (SUCCEEDED(hr) && frame)
                        {
                            hr = IDirect3D11CaptureFrame_get_Surface(frame, &surf);
                            ok(hr == S_OK && surf != NULL, "get_Surface failed: %#lx\n", hr);
                            if (SUCCEEDED(hr) && surf)
                            {
                                hr = IDirect3DSurface_QueryInterface(surf, &IID_IDirect3DDxgiInterfaceAccess, (void **)&access);
                                ok(hr == S_OK && access != NULL, "QI IDirect3DDxgiInterfaceAccess failed: %#lx\n", hr);
                                if (SUCCEEDED(hr) && access)
                                {
                                    hr = IDirect3DDxgiInterfaceAccess_GetInterface(access, &IID_ID3D11Texture2D, (void **)&tex);
                                    ok(hr == S_OK && tex != NULL, "GetInterface(ID3D11Texture2D) failed: %#lx\n", hr);
                                    if (tex)
                                        ID3D11Texture2D_Release(tex);
                                    IDirect3DDxgiInterfaceAccess_Release(access);
                                }
                                IDirect3DSurface_Release(surf);
                            }
                            IDirect3D11CaptureFrame_Release(frame);
                        }
                    }

                    if (SUCCEEDED(IGraphicsCaptureSession_QueryInterface(session, &IID_IClosable, (void **)&closable)))
                    {
                        IClosable_Close(closable);
                        IClosable_Release(closable);
                    }
                    IGraphicsCaptureSession_Release(session);
                }

                if (tok.value)
                    IDirect3D11CaptureFramePool_remove_FrameArrived(pool, tok);
                if (g_frame_event)
                {
                    CloseHandle(g_frame_event);
                    g_frame_event = NULL;
                }
                IDirect3D11CaptureFramePool_Release(pool);
            }
        }
        else
        {
            skip("CreateDirect3D11DeviceFromDXGIDevice or D3D11 hardware device unavailable\n");
        }

        if (winrt_dev) IDirect3DDevice_Release(winrt_dev);
        if (insp_dev) IInspectable_Release(insp_dev);
        if (dxgi_dev) IDXGIDevice_Release(dxgi_dev);
        if (d3d_ctx) ID3D11DeviceContext_Release(d3d_ctx);
        if (d3d_dev) ID3D11Device_Release(d3d_dev);
        if (d3d11_mod) FreeLibrary(d3d11_mod);
    }

    if (pool_statics2)
        IDirect3D11CaptureFramePoolStatics2_Release(pool_statics2);
    if (item)
        IGraphicsCaptureItem_Release(item);

done:
    RoUninitialize();
}

START_TEST(capture)
{
    test_capture_factories_and_monitor();
}
