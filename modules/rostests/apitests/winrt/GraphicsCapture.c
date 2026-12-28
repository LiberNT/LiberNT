/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests Windows.Graphics.Capture on a window and a monitor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"

#include <d3d11.h>
#include <dwmapi.h>
#define WIDL_using_Windows_Graphics
#define WIDL_using_Windows_Graphics_Capture
#define WIDL_using_Windows_Graphics_DirectX
#define WIDL_using_Windows_Graphics_DirectX_Direct3D11
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#define CAPTURE_RED 0x30
#define CAPTURE_GREEN 0x90
#define CAPTURE_BLUE 0xd0
#define CAPTURE_WIDTH 240
#define CAPTURE_HEIGHT 160

typedef HRESULT (WINAPI *DEVICE_FROM_DXGI)(IDXGIDevice *, IInspectable **);

struct frame_handler
{
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable ITypedEventHandler_iface;
    LONG Refcount;
    HANDLE Event;
    LONG Calls;
};

static inline struct frame_handler *
FrameHandlerFromIface(ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *Iface)
{
    return CONTAINING_RECORD(Iface, struct frame_handler, ITypedEventHandler_iface);
}

static HRESULT WINAPI
FrameHandler_QueryInterface(ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *Iface, REFIID Iid, void **Out)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject) ||
        IsEqualGUID(Iid, &IID_ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable))
    {
        *Out = Iface;
        ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_AddRef(Iface);
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
FrameHandler_AddRef(ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *Iface)
{
    return InterlockedIncrement(&FrameHandlerFromIface(Iface)->Refcount);
}

static ULONG WINAPI
FrameHandler_Release(ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *Iface)
{
    return InterlockedDecrement(&FrameHandlerFromIface(Iface)->Refcount);
}

static HRESULT WINAPI
FrameHandler_Invoke(ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *Iface,
                    IDirect3D11CaptureFramePool *Sender, IInspectable *Args)
{
    struct frame_handler *Handler = FrameHandlerFromIface(Iface);

    InterlockedIncrement(&Handler->Calls);
    SetEvent(Handler->Event);
    return S_OK;
}

static ITypedEventHandler_Direct3D11CaptureFramePool_IInspectableVtbl FrameHandlerVtbl =
{
    FrameHandler_QueryInterface,
    FrameHandler_AddRef,
    FrameHandler_Release,
    FrameHandler_Invoke,
};

static LRESULT CALLBACK
CaptureWindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND
CreateCaptureWindow(HBRUSH Brush)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = CaptureWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = Brush;
    Class.lpszClassName = L"GraphicsCaptureTest";
    RegisterClassW(&Class);
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, Class.lpszClassName, L"GraphicsCaptureTest",
                           WS_POPUP | WS_VISIBLE, 120, 120, CAPTURE_WIDTH, CAPTURE_HEIGHT, NULL, NULL,
                           Class.hInstance, NULL);
}

static IDirect3DDevice *
CreateWinrtDevice(ID3D11Device **Device, ID3D11DeviceContext **Context)
{
    PFN_D3D11_CREATE_DEVICE CreateDevice;
    DEVICE_FROM_DXGI FromDxgi;
    IDXGIDevice *DxgiDevice = NULL;
    IInspectable *Inspectable = NULL;
    IDirect3DDevice *WinrtDevice = NULL;
    HMODULE D3d11;
    HRESULT Hr;

    *Device = NULL;
    *Context = NULL;
    D3d11 = LoadLibraryW(L"d3d11.dll");
    CreateDevice = D3d11 ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress(D3d11, "D3D11CreateDevice") : NULL;
    FromDxgi = D3d11 ? (DEVICE_FROM_DXGI)GetProcAddress(D3d11, "CreateDirect3D11DeviceFromDXGIDevice") : NULL;
    ok(CreateDevice && FromDxgi, "Direct3D 11 exports are missing\n");
    if (!CreateDevice || !FromDxgi)
        return NULL;
    Hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                      D3D11_SDK_VERSION, Device, NULL, Context);
    ok(Hr == S_OK, "D3D11CreateDevice returned %#lx\n", Hr);
    if (FAILED(Hr))
        return NULL;
    Hr = ID3D11Device_QueryInterface(*Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    ok(Hr == S_OK, "IDXGIDevice returned %#lx\n", Hr);
    if (SUCCEEDED(Hr))
        Hr = FromDxgi(DxgiDevice, &Inspectable);
    ok(Hr == S_OK, "CreateDirect3D11DeviceFromDXGIDevice returned %#lx\n", Hr);
    if (SUCCEEDED(Hr))
        Hr = IInspectable_QueryInterface(Inspectable, &IID_IDirect3DDevice, (void **)&WinrtDevice);
    ok(Hr == S_OK, "IDirect3DDevice returned %#lx\n", Hr);
    if (Inspectable)
        IInspectable_Release(Inspectable);
    if (DxgiDevice)
        IDXGIDevice_Release(DxgiDevice);
    return WinrtDevice;
}

static BOOL
ReadSurfacePixel(ID3D11Device *Device, ID3D11DeviceContext *Context, IDirect3DSurface *Surface, UINT X, UINT Y,
                 D3D11_TEXTURE2D_DESC *Desc, DWORD *Pixel)
{
    IDirect3DDxgiInterfaceAccess *Access = NULL;
    ID3D11Texture2D *Texture = NULL, *Staging = NULL;
    D3D11_MAPPED_SUBRESOURCE Mapped;
    D3D11_TEXTURE2D_DESC StagingDesc;
    BOOL Read = FALSE;
    HRESULT Hr;

    Hr = IDirect3DSurface_QueryInterface(Surface, &IID_IDirect3DDxgiInterfaceAccess, (void **)&Access);
    ok(Hr == S_OK, "IDirect3DDxgiInterfaceAccess returned %#lx\n", Hr);
    if (SUCCEEDED(Hr))
        Hr = IDirect3DDxgiInterfaceAccess_GetInterface(Access, &IID_ID3D11Texture2D, (void **)&Texture);
    ok(Hr == S_OK, "GetInterface(ID3D11Texture2D) returned %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        ID3D11Texture2D_GetDesc(Texture, Desc);
        StagingDesc = *Desc;
        StagingDesc.Usage = D3D11_USAGE_STAGING;
        StagingDesc.BindFlags = 0;
        StagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        StagingDesc.MiscFlags = 0;
        Hr = ID3D11Device_CreateTexture2D(Device, &StagingDesc, NULL, &Staging);
        ok(Hr == S_OK, "CreateTexture2D(staging) returned %#lx\n", Hr);
    }
    if (Staging)
    {
        ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Staging, (ID3D11Resource *)Texture);
        Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
        ok(Hr == S_OK, "Map returned %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            *Pixel = ((const DWORD *)((const BYTE *)Mapped.pData + (SIZE_T)Y * Mapped.RowPitch))[X] & 0xffffff;
            ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
            Read = TRUE;
        }
        ID3D11Texture2D_Release(Staging);
    }
    if (Texture)
        ID3D11Texture2D_Release(Texture);
    if (Access)
        IDirect3DDxgiInterfaceAccess_Release(Access);
    return Read;
}

static void
TestWindowCapture(IGraphicsCaptureItemInterop *Interop, IDirect3D11CaptureFramePoolStatics2 *PoolStatics)
{
    const DWORD Expected = (CAPTURE_RED << 16) | (CAPTURE_GREEN << 8) | CAPTURE_BLUE;
    struct frame_handler Handler = { { &FrameHandlerVtbl }, 1 };
    IGraphicsCaptureItem *Item = NULL;
    IDirect3D11CaptureFramePool *Pool = NULL;
    IDirect3D11CaptureFrame *Frame = NULL;
    IGraphicsCaptureSession *Session = NULL;
    IDirect3DSurface *Surface = NULL;
    IDirect3DDevice *WinrtDevice;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IClosable *Closable;
    EventRegistrationToken Token;
    D3D11_TEXTURE2D_DESC Desc;
    SizeInt32 Size = { 0 }, Content = { 0 };
    HBRUSH Brush;
    HWND Window;
    DWORD Pixel = 0;
    HRESULT Hr;

    Brush = CreateSolidBrush(RGB(CAPTURE_RED, CAPTURE_GREEN, CAPTURE_BLUE));
    Window = CreateCaptureWindow(Brush);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    UpdateWindow(Window);
    Handler.Event = CreateEventW(NULL, FALSE, FALSE, NULL);

    Hr = IGraphicsCaptureItemInterop_CreateForWindow(Interop, NULL, &IID_IGraphicsCaptureItem, (void **)&Item);
    ok(FAILED(Hr), "CreateForWindow(NULL) returned %#lx\n", Hr);
    ok(Item == NULL, "CreateForWindow(NULL) returned an item\n");
    Hr = IGraphicsCaptureItemInterop_CreateForWindow(Interop, Window, &IID_IGraphicsCaptureItem, (void **)&Item);
    ok(Hr == S_OK, "CreateForWindow returned %#lx\n", Hr);
    if (Item)
    {
        Hr = IGraphicsCaptureItem_get_Size(Item, &Size);
        ok(Hr == S_OK, "get_Size returned %#lx\n", Hr);
        ok(Size.Width == CAPTURE_WIDTH && Size.Height == CAPTURE_HEIGHT, "item size %dx%d\n", Size.Width, Size.Height);
    }

    WinrtDevice = CreateWinrtDevice(&Device, &Context);
    if (Item && WinrtDevice)
    {
        Hr = IDirect3D11CaptureFramePoolStatics2_CreateFreeThreaded(PoolStatics, WinrtDevice,
                                                                     DirectXPixelFormat_B8G8R8A8UIntNormalized, 2,
                                                                     Size, &Pool);
        ok(Hr == S_OK, "CreateFreeThreaded returned %#lx\n", Hr);
    }
    if (Pool)
    {
        Hr = IDirect3D11CaptureFramePool_TryGetNextFrame(Pool, &Frame);
        ok(Hr == S_OK, "TryGetNextFrame before the capture returned %#lx\n", Hr);
        ok(Frame == NULL, "a frame was delivered before the capture started\n");
        Hr = IDirect3D11CaptureFramePool_add_FrameArrived(Pool, &Handler.ITypedEventHandler_iface, &Token);
        ok(Hr == S_OK, "add_FrameArrived returned %#lx\n", Hr);
        Hr = IDirect3D11CaptureFramePool_CreateCaptureSession(Pool, Item, &Session);
        ok(Hr == S_OK, "CreateCaptureSession returned %#lx\n", Hr);
    }
    if (Session)
    {
        Hr = IGraphicsCaptureSession_StartCapture(Session);
        ok(Hr == S_OK, "StartCapture returned %#lx\n", Hr);
        ok(WaitForSingleObject(Handler.Event, 5000) == WAIT_OBJECT_0, "no FrameArrived event\n");
        Hr = IDirect3D11CaptureFramePool_TryGetNextFrame(Pool, &Frame);
        ok(Hr == S_OK, "TryGetNextFrame returned %#lx\n", Hr);
        ok(Frame != NULL, "no frame after FrameArrived\n");
    }
    if (Frame)
    {
        Hr = IDirect3D11CaptureFrame_get_ContentSize(Frame, &Content);
        ok(Hr == S_OK, "get_ContentSize returned %#lx\n", Hr);
        ok(Content.Width == Size.Width && Content.Height == Size.Height, "content size %dx%d\n",
           Content.Width, Content.Height);
        Hr = IDirect3D11CaptureFrame_get_Surface(Frame, &Surface);
        ok(Hr == S_OK, "get_Surface returned %#lx\n", Hr);
        if (Surface && ReadSurfacePixel(Device, Context, Surface, CAPTURE_WIDTH / 2, CAPTURE_HEIGHT / 2, &Desc, &Pixel))
        {
            ok(Desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM, "surface format %u\n", Desc.Format);
            ok(Desc.Width == (UINT)Size.Width && Desc.Height == (UINT)Size.Height, "surface size %ux%u\n",
               Desc.Width, Desc.Height);
            ok(Pixel == Expected, "captured pixel %#lx, expected %#lx\n", Pixel, Expected);
        }
        if (Surface)
            IDirect3DSurface_Release(Surface);
        Hr = IDirect3D11CaptureFrame_QueryInterface(Frame, &IID_IClosable, (void **)&Closable);
        ok(Hr == S_OK, "frame IClosable returned %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            ok(IClosable_Close(Closable) == S_OK, "frame Close failed\n");
            IClosable_Release(Closable);
        }
        IDirect3D11CaptureFrame_Release(Frame);
    }
    if (Session)
    {
        if (SUCCEEDED(IGraphicsCaptureSession_QueryInterface(Session, &IID_IClosable, (void **)&Closable)))
        {
            ok(IClosable_Close(Closable) == S_OK, "session Close failed\n");
            IClosable_Release(Closable);
        }
        IGraphicsCaptureSession_Release(Session);
    }
    if (Pool)
    {
        IDirect3D11CaptureFramePool_remove_FrameArrived(Pool, Token);
        if (SUCCEEDED(IDirect3D11CaptureFramePool_QueryInterface(Pool, &IID_IClosable, (void **)&Closable)))
        {
            ok(IClosable_Close(Closable) == S_OK, "pool Close failed\n");
            IClosable_Release(Closable);
        }
        Hr = IDirect3D11CaptureFramePool_TryGetNextFrame(Pool, &Frame);
        ok(Hr == RO_E_CLOSED, "TryGetNextFrame after Close returned %#lx\n", Hr);
        IDirect3D11CaptureFramePool_Release(Pool);
    }
    if (WinrtDevice)
        IDirect3DDevice_Release(WinrtDevice);
    if (Context)
        ID3D11DeviceContext_Release(Context);
    if (Device)
        ID3D11Device_Release(Device);
    if (Item)
        IGraphicsCaptureItem_Release(Item);
    DestroyWindow(Window);
    UnregisterClassW(L"GraphicsCaptureTest", GetModuleHandleW(NULL));
    DeleteObject(Brush);
    CloseHandle(Handler.Event);
}

static void
TestMonitorItem(IGraphicsCaptureItemInterop *Interop)
{
    MONITORINFO Info = { sizeof(Info) };
    IGraphicsCaptureItem *Item = NULL;
    POINT Origin = { 0, 0 };
    HMONITOR Monitor;
    SizeInt32 Size = { 0 };
    HRESULT Hr;

    Monitor = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    ok(GetMonitorInfoW(Monitor, &Info), "GetMonitorInfoW failed\n");
    Hr = IGraphicsCaptureItemInterop_CreateForMonitor(Interop, Monitor, &IID_IGraphicsCaptureItem, (void **)&Item);
    ok(Hr == S_OK, "CreateForMonitor returned %#lx\n", Hr);
    if (!Item)
        return;
    Hr = IGraphicsCaptureItem_get_Size(Item, &Size);
    ok(Hr == S_OK, "get_Size returned %#lx\n", Hr);
    ok(Size.Width == Info.rcMonitor.right - Info.rcMonitor.left &&
       Size.Height == Info.rcMonitor.bottom - Info.rcMonitor.top, "monitor item size %dx%d\n", Size.Width, Size.Height);
    IGraphicsCaptureItem_Release(Item);
}

START_TEST(GraphicsCapture)
{
    IGraphicsCaptureItemInterop *Interop = NULL;
    IDirect3D11CaptureFramePoolStatics2 *PoolStatics = NULL;
    IGraphicsCaptureSessionStatics *SessionStatics = NULL;
    boolean Supported = FALSE;
    HSTRING Name;
    HRESULT Hr;

    Hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(Hr), "RoInitialize returned %#lx\n", Hr);

    Name = CreateHString(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession);
    Hr = RoGetActivationFactory(Name, &IID_IGraphicsCaptureSessionStatics, (void **)&SessionStatics);
    WindowsDeleteString(Name);
    ok(Hr == S_OK, "GraphicsCaptureSession factory returned %#lx\n", Hr);
    if (SessionStatics)
    {
        Hr = IGraphicsCaptureSessionStatics_IsSupported(SessionStatics, &Supported);
        ok(Hr == S_OK, "IsSupported returned %#lx\n", Hr);
        ok(Supported, "capture is not supported\n");
        IGraphicsCaptureSessionStatics_Release(SessionStatics);
    }

    Name = CreateHString(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem);
    Hr = RoGetActivationFactory(Name, &IID_IGraphicsCaptureItemInterop, (void **)&Interop);
    WindowsDeleteString(Name);
    ok(Hr == S_OK, "GraphicsCaptureItem interop factory returned %#lx\n", Hr);
    Name = CreateHString(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool);
    Hr = RoGetActivationFactory(Name, &IID_IDirect3D11CaptureFramePoolStatics2, (void **)&PoolStatics);
    WindowsDeleteString(Name);
    ok(Hr == S_OK, "Direct3D11CaptureFramePool factory returned %#lx\n", Hr);

    if (Interop)
    {
        TestMonitorItem(Interop);
        if (PoolStatics)
            TestWindowCapture(Interop, PoolStatics);
    }
    if (PoolStatics)
        IDirect3D11CaptureFramePoolStatics2_Release(PoolStatics);
    if (Interop)
        IGraphicsCaptureItemInterop_Release(Interop);
    RoUninitialize();
}
