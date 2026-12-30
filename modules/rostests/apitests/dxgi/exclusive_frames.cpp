/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop duplication across exclusive Direct3D presents
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0x11007
#define WIN32_NO_STATUS
#include <apitest.h>
#include <ntstatus.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dkmthk.h>

typedef HRESULT (WINAPI *FLUSH_DESKTOP)(void);

static BOOL Foreground(HWND Window, const char *Stage)
{
    HWND Active = GetForegroundWindow();

    trace("%s window %p foreground %p, active %d\n", Stage, Window, Active, Active == Window);
    if (Active == Window) return TRUE;
    skip("%s requires the test window in the foreground\n", Stage);
    return FALSE;
}

static BOOL DesktopOccluded(const WCHAR *Name)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP Check = {};
    D3DKMT_CLOSEADAPTER Close = {};

    lstrcpynW(Open.DeviceName, Name, _countof(Open.DeviceName));
    NTSTATUS Status = D3DKMTOpenAdapterFromGdiDisplayName(&Open);
    if (Status < 0)
    {
        trace("desktop adapter open %#lx\n", Status);
        return FALSE;
    }
    Close.hAdapter = Check.hAdapter = Open.hAdapter;
    Check.VidPnSourceId = Open.VidPnSourceId;
    Status = D3DKMTCheckVidPnExclusiveOwnership(&Check);
    trace("desktop source %u ownership status %#lx\n", Check.VidPnSourceId, Status);
    D3DKMTCloseAdapter(&Close);
    return Status == STATUS_GRAPHICS_PRESENT_OCCLUDED;
}

static BOOL IsExclusive(HWND Window)
{
    PFND3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP Query = (PFND3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP)
        GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTQueryVidPnExclusiveOwnership");
    D3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP Owner = {};

    Owner.hProcess = GetCurrentProcess();
    Owner.hWindow = Window;
    if (!Query || Query(&Owner) != 0)
        return FALSE;
    trace("owner type %u on source %u\n", Owner.OwnerType, Owner.VidPnSourceId);
    return Owner.OwnerType == D3DKMT_VIDPNSOURCEOWNER_EXCLUSIVE;
}

static void ScreenPixel(const RECT &Area, const char *Stage)
{
    HDC Screen = GetDC(NULL);
    HDC Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 1, 1);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    BOOL Copied = BitBlt(Memory, 0, 0, 1, 1, Screen, Area.left + 96, Area.top + 96, SRCCOPY | CAPTUREBLT);
    COLORREF Pixel = GetPixel(Memory, 0, 0);

    trace("%s BitBlt %d RGB %02x%02x%02x\n", Stage, Copied, GetRValue(Pixel), GetGValue(Pixel), GetBValue(Pixel));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
}

static void CheckPixel(ID3D11Device *Device, ID3D11DeviceContext *Context, IDXGIResource *Resource,
                       const char *Stage, DWORD Expected)
{
    ID3D11Texture2D *Frame = NULL, *Copy = NULL;
    D3D11_TEXTURE2D_DESC Desc = {};
    D3D11_MAPPED_SUBRESOURCE Data;
    HRESULT Hr = Resource->QueryInterface(IID_ID3D11Texture2D, (void **)&Frame);

    ok(Hr == S_OK, "%s texture %#lx\n", Stage, Hr);
    if (!Frame) return;
    Frame->GetDesc(&Desc);
    ok(Desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM, "%s format %u\n", Stage, Desc.Format);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateTexture2D(&Desc, NULL, &Copy);
    ok(Hr == S_OK, "%s staging %#lx\n", Stage, Hr);
    if (Copy)
    {
        Context->CopyResource(Copy, Frame);
        Hr = Context->Map(Copy, 0, D3D11_MAP_READ, 0, &Data);
        ok(Hr == S_OK, "%s map %#lx\n", Stage, Hr);
        if (SUCCEEDED(Hr))
        {
            if (Desc.Width > 96 && Desc.Height > 96 && Desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM)
            {
                DWORD Actual = ((DWORD *)((BYTE *)Data.pData + 96 * Data.RowPitch))[96] & 0xffffff;
                ok(Actual == Expected, "%s RGB %06lx expected %06lx\n", Stage, Actual, Expected);
            }
            Context->Unmap(Copy, 0);
        }
        Copy->Release();
    }
    Frame->Release();
}

static void ReadFrame(IDXGIOutputDuplication *Duplication, ID3D11Device *Device, ID3D11DeviceContext *Context,
                      const char *Stage, DWORD Expected, BOOL Full)
{
    DXGI_OUTDUPL_FRAME_INFO Info = {};
    IDXGIResource *Resource = NULL;
    HRESULT Hr;

    do
    {
        Hr = Duplication->AcquireNextFrame(1000, &Info, &Resource);
        ok(Hr == S_OK && Resource, "%s AcquireNextFrame %#lx\n", Stage, Hr);
        if (FAILED(Hr) || !Resource) return;
        if (Info.LastPresentTime.QuadPart) break;
        ok(Info.LastMouseUpdateTime.QuadPart && !Info.AccumulatedFrames, "%s invalid pointer frame\n", Stage);
        Resource->Release();
        Hr = Duplication->ReleaseFrame();
        ok(Hr == S_OK, "%s ReleaseFrame %#lx\n", Stage, Hr);
        if (FAILED(Hr)) return;
    } while (TRUE);

    ok(Info.LastPresentTime.QuadPart > 0 && Info.AccumulatedFrames > 0, "%s present %I64d frames %u\n",
       Stage, Info.LastPresentTime.QuadPart, Info.AccumulatedFrames);
    UINT Size = Info.TotalMetadataBufferSize, Required = 0;
    RECT *Rects = (RECT *)HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Rects != NULL, "metadata allocation failed\n");
    if (Rects)
    {
        Hr = Duplication->GetFrameDirtyRects(Size, Rects, &Required);
        ok(Hr == S_OK && Required && Required <= Size && !(Required % sizeof(RECT)), "%s dirty %#lx %u/%u\n", Stage, Hr, Required, Size);
        if (SUCCEEDED(Hr) && Required <= Size)
        {
            DXGI_OUTDUPL_DESC Desc;
            RECT Bounds = {};
            Duplication->GetDesc(&Desc);
            for (UINT i = 0; i < Required / sizeof(RECT); ++i)
                UnionRect(&Bounds, &Bounds, &Rects[i]);
            ok(!Full || (!Bounds.left && !Bounds.top && (UINT)Bounds.right == Desc.ModeDesc.Width && (UINT)Bounds.bottom == Desc.ModeDesc.Height),
               "%s dirty bounds %ld,%ld-%ld,%ld\n", Stage, Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);
        }
        HeapFree(GetProcessHeap(), 0, Rects);
    }
    CheckPixel(Device, Context, Resource, Stage, Expected);
    Resource->Release();
    Hr = Duplication->ReleaseFrame();
    ok(Hr == S_OK, "%s ReleaseFrame %#lx\n", Stage, Hr);
}

static IDXGIOutputDuplication *Reopen(IDXGIOutputDuplication *Old, IDXGIOutput1 *Output, ID3D11Device *Device, const char *Stage)
{
    IDXGIOutputDuplication *Next = NULL;
    IDXGIResource *Resource = NULL;
    DXGI_OUTDUPL_FRAME_INFO Info = {};
    HRESULT Hr = Old->AcquireNextFrame(0, &Info, &Resource);

    ok(Hr == DXGI_ERROR_ACCESS_LOST, "%s previous AcquireNextFrame %#lx\n", Stage, Hr);
    if (Resource)
    {
        Resource->Release();
        Old->ReleaseFrame();
    }
    Old->Release();
    Hr = Output->DuplicateOutput(Device, &Next);
    ok(Hr == S_OK, "%s DuplicateOutput %#lx\n", Stage, Hr);
    return Next;
}

static BOOL PresentColor(IDXGISwapChain *Chain, ID3D11Device *Device, ID3D11DeviceContext *Context, DWORD Color)
{
    ID3D11Texture2D *Buffer = NULL;
    ID3D11RenderTargetView *Target = NULL;
    const FLOAT Rgba[] = { (Color >> 16) / 255.f, ((Color >> 8) & 255) / 255.f, (Color & 255) / 255.f, 1.f };
    HRESULT Hr = Chain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Buffer);

    if (Buffer)
    {
        Hr = Device->CreateRenderTargetView(Buffer, NULL, &Target);
        Buffer->Release();
    }
    if (Target)
    {
        Context->ClearRenderTargetView(Target, Rgba);
        Target->Release();
        Hr = Chain->Present(1, 0);
    }
    ok(Hr == S_OK, "present %06lx returned %#lx\n", Color, Hr);
    return Hr == S_OK;
}

static void TestChain(HWND Window, IDXGIFactory *Factory, IDXGIOutput1 *Output, ID3D11Device *Device,
                      ID3D11DeviceContext *Context, DXGI_SWAP_EFFECT Effect, FLUSH_DESKTOP Flush,
                      const DXGI_OUTPUT_DESC &Display, BOOL InitiallyOccluded)
{
    DXGI_SWAP_CHAIN_DESC Desc = {};
    IDXGISwapChain *Chain = NULL;
    IDXGIOutputDuplication *Duplication = NULL;
    BOOL Exclusive = FALSE;
    HRESULT Hr;
    const RECT &Area = Display.DesktopCoordinates;

    trace("effect %u\n", Effect);
    SetWindowPos(Window, HWND_TOPMOST, Area.left + 32, Area.top + 32, 160, 160, SWP_SHOWWINDOW);
    ShowWindow(Window, SW_SHOWNORMAL);
    BringWindowToTop(Window);
    SetForegroundWindow(Window);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    if (Flush) Flush();
    Desc.BufferDesc.Width = Area.right - Area.left;
    Desc.BufferDesc.Height = Area.bottom - Area.top;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.OutputWindow = Window;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = Effect;
    Hr = Factory->CreateSwapChain(Device, &Desc, &Chain);
    if (Hr == E_NOTIMPL && Effect == DXGI_SWAP_EFFECT_FLIP_DISCARD)
    {
        skip("flip discard unavailable %#lx\n", Hr);
        return;
    }
    ok(Hr == S_OK, "CreateSwapChain %#lx\n", Hr);
    if (!Chain) return;
    Hr = Output->DuplicateOutput(Device, &Duplication);
    if (Hr == DXGI_ERROR_UNSUPPORTED || Hr == E_ACCESSDENIED)
        skip("desktop duplication unavailable %#lx\n", Hr);
    else
        ok(Hr == S_OK, "desktop DuplicateOutput %#lx\n", Hr);
    ScreenPixel(Area, "desktop");
    BOOL Active = Foreground(Window, "full screen");
    if (Active && Duplication) ReadFrame(Duplication, Device, Context, "desktop", 0x204060, FALSE);
    if (InitiallyOccluded)
        skip("desktop was occluded before the full-screen tests\n");
    if (!Active || InitiallyOccluded)
    {
        if (Duplication) Duplication->Release();
        Chain->Release();
        return;
    }

    Hr = Chain->SetFullscreenState(TRUE, Output);
    if (Hr == S_OK)
    {
        if (Effect == DXGI_SWAP_EFFECT_FLIP_DISCARD)
        {
            Hr = Chain->ResizeBuffers(0, Desc.BufferDesc.Width, Desc.BufferDesc.Height, DXGI_FORMAT_UNKNOWN, 0);
            ok(Hr == S_OK, "ResizeBuffers %#lx\n", Hr);
        }
        if (SUCCEEDED(Hr) && Foreground(Window, "first present") && PresentColor(Chain, Device, Context, 0xff0000))
        {
            Exclusive = IsExclusive(Window);
            ScreenPixel(Area, "red");
            if (!Exclusive)
                skip("full screen has no exclusive scanout\n");
            if (Exclusive && Duplication)
            {
                Duplication = Reopen(Duplication, Output, Device, "enter");
                if (Duplication) ReadFrame(Duplication, Device, Context, "red", 0xff0000, TRUE);
            }
            if (PresentColor(Chain, Device, Context, 0x00ff00))
            {
                ScreenPixel(Area, "green");
                if (Exclusive && Duplication) ReadFrame(Duplication, Device, Context, "green", 0x00ff00, TRUE);
            }
            if (PresentColor(Chain, Device, Context, 0x0000ff))
            {
                ScreenPixel(Area, "blue");
                if (Exclusive && Duplication) ReadFrame(Duplication, Device, Context, "blue", 0x0000ff, TRUE);
            }
            Hr = Chain->SetFullscreenState(FALSE, NULL);
            ok(Hr == S_OK, "leave %#lx\n", Hr);
            if (Exclusive && Duplication) Duplication = Reopen(Duplication, Output, Device, "leave");
        }
        else
            Chain->SetFullscreenState(FALSE, NULL);
    }
    else if (Hr == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE)
        skip("SetFullscreenState %#lx\n", Hr);
    else
        ok(FALSE, "SetFullscreenState %#lx\n", Hr);
    Chain->Release();
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    if (Flush) Flush();
    ScreenPixel(Area, "restored");
    if (Duplication)
    {
        if (Exclusive) ReadFrame(Duplication, Device, Context, "restored", 0x204060, FALSE);
        Duplication->Release();
    }
}

START_TEST(exclusive_frames)
{
    typedef BOOL (WINAPI *SET_DPI_CONTEXT)(DPI_AWARENESS_CONTEXT);
    SET_DPI_CONTEXT SetDpi = (SET_DPI_CONTEXT)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext");
    if (SetDpi) SetDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HMODULE D3d = LoadLibraryW(L"d3d11.dll"), Dwm = LoadLibraryW(L"dwmapi.dll");
    PFN_D3D11_CREATE_DEVICE Create = D3d ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress(D3d, "D3D11CreateDevice") : NULL;
    FLUSH_DESKTOP Flush = Dwm ? (FLUSH_DESKTOP)GetProcAddress(Dwm, "DwmFlush") : NULL;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory *Factory = NULL;
    IDXGIOutput *First = NULL;
    IDXGIOutput1 *Output = NULL;
    HRESULT Hr = Create ? Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context) : E_NOINTERFACE;

    if (SUCCEEDED(Hr)) Hr = Device->QueryInterface(IID_IDXGIDevice, (void **)&Dxgi);
    if (SUCCEEDED(Hr)) Hr = Dxgi->GetAdapter(&Adapter);
    if (SUCCEEDED(Hr)) Hr = Adapter->GetParent(IID_IDXGIFactory, (void **)&Factory);
    if (SUCCEEDED(Hr)) Hr = Adapter->EnumOutputs(0, &First);
    if (SUCCEEDED(Hr)) Hr = First->QueryInterface(IID_IDXGIOutput1, (void **)&Output);
    if (Output)
    {
        WNDCLASSW Class = {};
        Class.lpfnWndProc = DefWindowProcW;
        Class.hInstance = GetModuleHandleW(NULL);
        Class.hbrBackground = CreateSolidBrush(RGB(32, 64, 96));
        Class.lpszClassName = L"ExclusiveFrames";
        RegisterClassW(&Class);
        HWND Window = CreateWindowW(Class.lpszClassName, L"", WS_POPUP, 0, 0, 160, 160, NULL, NULL, Class.hInstance, NULL);
        ok(Window != NULL, "CreateWindow error %lu\n", GetLastError());
        if (Window)
        {
            DXGI_OUTPUT_DESC Display;
            Hr = Output->GetDesc(&Display);
            ok(Hr == S_OK, "output %#lx\n", Hr);
            if (SUCCEEDED(Hr))
            {
                BOOL InitiallyOccluded = DesktopOccluded(Display.DeviceName);
                TestChain(Window, Factory, Output, Device, Context, DXGI_SWAP_EFFECT_DISCARD, Flush, Display, InitiallyOccluded);
                TestChain(Window, Factory, Output, Device, Context, DXGI_SWAP_EFFECT_FLIP_DISCARD, Flush, Display, InitiallyOccluded);
            }
            DestroyWindow(Window);
        }
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
        Output->Release();
    }
    else
        skip("no D3D11 device with an output %#lx\n", Hr);
    if (First) First->Release();
    if (Factory) Factory->Release();
    if (Adapter) Adapter->Release();
    if (Dxgi) Dxgi->Release();
    if (Context) Context->Release();
    if (Device) Device->Release();
    if (Dwm) FreeLibrary(Dwm);
    if (D3d) FreeLibrary(D3d);
}
