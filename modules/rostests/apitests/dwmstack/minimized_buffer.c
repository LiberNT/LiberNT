/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that frames published during a minimize animation give their buffers back
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>
#include <ntstatus.h>

#define SIZE 160
#define FRAMES 3
#define HALFWAY 501
#define FINISHED 1001

typedef DWORD_PTR (NTAPI *PFN_NTUSERCALLONEPARAM)(DWORD_PTR, DWORD);

typedef struct
{
    ID3D11Texture2D *Texture;
    HANDLE Share, Released;
} FRAME;

static PFN_NTUSERCALLONEPARAM pNtUserCallOneParam;

static BOOL
IsReleased(const FRAME *Frame)
{
    return WaitForSingleObject(Frame->Released, 0) == WAIT_OBJECT_0;
}

static BOOL
Publish(HWND Window, const LUID *Luid, const FRAME *Frame)
{
    DWM_DX_SURFACE_EXCHANGE Exchange = { 0 };
    NTSTATUS Status;

    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_PUBLISH;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.AdapterLuid = *Luid;
    Exchange.GlobalShare = (ULONG)(ULONG_PTR)Frame->Share;
    Exchange.ReadyEvent = (ULONGLONG)(ULONG_PTR)Frame->Released;
    Exchange.Flags = DWM_DX_PUBLISH_RETAINED;
    Exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Exchange.Info.Width = Exchange.Info.Height = SIZE;
    Exchange.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Exchange.UpdateRect.right = Exchange.UpdateRect.bottom = SIZE;
    Status = (NTSTATUS)pNtUserCallOneParam((DWORD_PTR)&Exchange, DWM_ROUTINE_DXSURFACE);
    ok(Status == 0, "PUBLISH returned 0x%08lx\n", Status);
    ok(!IsReleased(Frame), "A frame was released as soon as it was published\n");
    return Status == 0;
}

static BOOL
HoldComposition(void)
{
    BOOL Held = SetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)(GetTickCount() | 1));

    ok(Held, "The composition hold could not be taken, error %lu\n", GetLastError());
    return Held;
}

static void
CloseScenario(HWND Window, BOOL Held)
{
    if (Held)
        RemovePropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD);
    RemovePropW(Window, DWM_PROP_TRANSITION_PROGRESS);
    DestroyWindow(Window);
    ok_hr(DwmFlush(), S_OK);
}

static void
TestMinimizedBuffer(const LUID *Luid, FRAME *Frames, BOOL Restore)
{
    HWND Window;
    BOOL Held = FALSE;
    BOOL Set;
    HRESULT hr;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP | WS_VISIBLE | WS_MINIMIZEBOX,
                             200, 160, SIZE, SIZE, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    hr = DwmFlush();
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;

    Held = HoldComposition();
    if (!Held)
        goto Done;
    Set = SetPropW(Window, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)HALFWAY);
    ok(Set, "The animation could not be stopped halfway, error %lu\n", GetLastError());
    if (!Set || !Publish(Window, Luid, &Frames[0]))
        goto Done;
    ShowWindow(Window, SW_MINIMIZE);
    if (!Publish(Window, Luid, &Frames[1]))
        goto Done;
    ok(!IsReleased(&Frames[0]), "The frame the animation shows was released before the compositor took it\n");

    RemovePropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD);
    Held = FALSE;
    ok_hr(DwmFlush(), S_OK);
    ok(!IsReleased(&Frames[0]), "The frame the animation shows was released during the animation\n");
    if (!Publish(Window, Luid, &Frames[2]))
        goto Done;
    ok(IsReleased(&Frames[1]), "A replaced frame the compositor never took was not released\n");

    if (Restore)
        ShowWindow(Window, SW_RESTORE);
    Set = SetPropW(Window, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)FINISHED);
    ok(Set, "The animation could not be finished, error %lu\n", GetLastError());
    if (!Set)
        goto Done;
    ok_hr(DwmFlush(), S_OK);
    ok_hr(DwmFlush(), S_OK);
    ok(IsReleased(&Frames[0]), "The frame the animation showed was not released after it\n");
    ok(!IsReleased(&Frames[2]), "The current frame was released\n");

Done:
    CloseScenario(Window, Held);
}

static void
TestCancelledBeforeFetch(const LUID *Luid, FRAME *Frames)
{
    HWND Window;
    BOOL Held = FALSE;
    HRESULT hr;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP | WS_VISIBLE | WS_MINIMIZEBOX,
                             200, 160, SIZE, SIZE, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    hr = DwmFlush();
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;

    Held = HoldComposition();
    if (!Held || !Publish(Window, Luid, &Frames[0]))
        goto Done;
    ShowWindow(Window, SW_MINIMIZE);
    if (!Publish(Window, Luid, &Frames[1]))
        goto Done;
    ok(!IsReleased(&Frames[0]), "The frame the animation shows was released before the compositor took it\n");
    ShowWindow(Window, SW_RESTORE);
    ok(IsReleased(&Frames[0]), "A cancelled animation kept a frame the compositor never took\n");
    ok(!IsReleased(&Frames[1]), "The current frame was released\n");

Done:
    CloseScenario(Window, Held);
}

START_TEST(minimized_buffer)
{
    ANIMATIONINFO Old = { sizeof(Old) }, Animate = { sizeof(Animate), TRUE };
    D3D11_TEXTURE2D_DESC Desc = { 0 };
    FRAME Frames[FRAMES] = { { 0 } };
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    ID3D11Device *Device = NULL;
    DXGI_ADAPTER_DESC AdapterDesc;
    BOOL Enabled = FALSE, Changed;
    HRESULT hr;
    UINT Index;

    if (FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    pNtUserCallOneParam = (PFN_NTUSERCALLONEPARAM)GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtUserCallOneParam");
    ok(pNtUserCallOneParam != NULL, "win32u.dll has no NtUserCallOneParam\n");
    if (!pNtUserCallOneParam)
        return;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    hr = IDXGIAdapter_GetDesc(Adapter, &AdapterDesc);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;

    Desc.Width = Desc.Height = SIZE;
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    for (Index = 0; Index < FRAMES; ++Index)
    {
        IDXGIResource *Resource = NULL;

        Frames[Index].Released = CreateEventW(NULL, TRUE, TRUE, NULL);
        ok(Frames[Index].Released != NULL, "CreateEventW failed, error %lu\n", GetLastError());
        if (Frames[Index].Released == NULL)
            goto Done;
        hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Frames[Index].Texture);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto Done;
        hr = ID3D11Texture2D_QueryInterface(Frames[Index].Texture, &IID_IDXGIResource, (void **)&Resource);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto Done;
        hr = IDXGIResource_GetSharedHandle(Resource, &Frames[Index].Share);
        ok_hr(hr, S_OK);
        IDXGIResource_Release(Resource);
        if (FAILED(hr))
            goto Done;
    }

    Changed = SystemParametersInfoW(SPI_GETANIMATION, sizeof(Old), &Old, 0);
    ok(Changed, "The animation setting could not be read, error %lu\n", GetLastError());
    if (!Changed)
        goto Done;
    Changed = SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0);
    ok(Changed, "The animation could not be turned on, error %lu\n", GetLastError());
    if (!Changed)
        goto Done;
    TestMinimizedBuffer(&AdapterDesc.AdapterLuid, Frames, FALSE);
    TestMinimizedBuffer(&AdapterDesc.AdapterLuid, Frames, TRUE);
    TestCancelledBeforeFetch(&AdapterDesc.AdapterLuid, Frames);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Old), &Old, 0);

Done:
    for (Index = 0; Index < FRAMES; ++Index)
    {
        if (Frames[Index].Texture)
            ID3D11Texture2D_Release(Frames[Index].Texture);
        if (Frames[Index].Released)
            CloseHandle(Frames[Index].Released);
    }
    if (Adapter)
        IDXGIAdapter_Release(Adapter);
    if (DxgiDevice)
        IDXGIDevice_Release(DxgiDevice);
    ID3D11Device_Release(Device);
}

/* The share handle is made up, so a frame whose flags are accepted fails with STATUS_INVALID_HANDLE */
START_TEST(publish_flags)
{
    static const struct
    {
        ULONG Flags;
        NTSTATUS Status;
    } Tests[] =
    {
        { DWM_DX_PUBLISH_RETAINED, STATUS_INVALID_HANDLE },
        { DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP, STATUS_INVALID_HANDLE },
        { DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_LAYER, STATUS_INVALID_HANDLE },
        { DWM_DX_PUBLISH_FLIP, STATUS_INVALID_PARAMETER },
        { DWM_DX_PUBLISH_FLIP | DWM_DX_PUBLISH_LAYER, STATUS_INVALID_PARAMETER },
        { DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP | DWM_DX_PUBLISH_LAYER, STATUS_INVALID_PARAMETER },
    };
    DWM_DX_SURFACE_EXCHANGE Exchange = { 0 };
    DXGI_ADAPTER_DESC AdapterDesc = { { 0 } };
    IDXGIFactory *Factory = NULL;
    IDXGIAdapter *Adapter = NULL;
    BOOL Enabled = FALSE;
    HANDLE Released;
    HWND Window;
    UINT Index;

    if (FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    pNtUserCallOneParam = (PFN_NTUSERCALLONEPARAM)GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtUserCallOneParam");
    Released = CreateEventW(NULL, TRUE, TRUE, NULL);
    Window = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP | WS_VISIBLE, 200, 160, SIZE, SIZE, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(pNtUserCallOneParam && Released && Window, "The test could not be set up, error %lu\n", GetLastError());
    ok_hr(CreateDXGIFactory(&IID_IDXGIFactory, (void **)&Factory), S_OK);
    if (Factory && SUCCEEDED(IDXGIFactory_EnumAdapters(Factory, 0, &Adapter)))
    {
        ok_hr(IDXGIAdapter_GetDesc(Adapter, &AdapterDesc), S_OK);
        IDXGIAdapter_Release(Adapter);
    }
    if (Factory)
        IDXGIFactory_Release(Factory);
    ok(AdapterDesc.AdapterLuid.LowPart || AdapterDesc.AdapterLuid.HighPart, "There is no adapter\n");

    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_PUBLISH;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.AdapterLuid = AdapterDesc.AdapterLuid;
    Exchange.GlobalShare = 0xdeadbeef;
    Exchange.ReadyEvent = (ULONGLONG)(ULONG_PTR)Released;
    Exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Exchange.Info.Width = Exchange.Info.Height = SIZE;
    Exchange.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Exchange.UpdateRect.right = Exchange.UpdateRect.bottom = SIZE;
    Exchange.LayerClip = Exchange.UpdateRect;
    for (Index = 0; pNtUserCallOneParam && Released && Window && Index < ARRAYSIZE(Tests); ++Index)
    {
        NTSTATUS Status;

        Exchange.Flags = Tests[Index].Flags;
        Status = (NTSTATUS)pNtUserCallOneParam((DWORD_PTR)&Exchange, DWM_ROUTINE_DXSURFACE);
        ok(Status == Tests[Index].Status, "Flags %#lx: PUBLISH returned 0x%08lx, expected 0x%08lx\n", Tests[Index].Flags,
           Status, Tests[Index].Status);
    }
    if (Window)
        DestroyWindow(Window);
    if (Released)
        CloseHandle(Released);
}
