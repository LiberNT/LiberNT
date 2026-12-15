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

static void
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
}

static void
TestMinimizedBuffer(const LUID *Luid, FRAME *Frames, BOOL Restore)
{
    HWND Desktop = GetDesktopWindow(), Window;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP | WS_VISIBLE | WS_MINIMIZEBOX,
                             200, 160, SIZE, SIZE, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ok_hr(DwmFlush(), S_OK);

    ok(SetPropW(Desktop, DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)(GetTickCount() | 1)),
       "The composition hold could not be taken\n");
    ok(SetPropW(Window, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)HALFWAY), "The animation could not be stopped halfway\n");
    Publish(Window, Luid, &Frames[0]);
    ShowWindow(Window, SW_MINIMIZE);
    Publish(Window, Luid, &Frames[1]);
    ok(!IsReleased(&Frames[0]), "The frame the animation shows was released before the compositor took it\n");

    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    ok_hr(DwmFlush(), S_OK);
    ok(!IsReleased(&Frames[0]), "The frame the animation shows was released during the animation\n");
    Publish(Window, Luid, &Frames[2]);
    ok(IsReleased(&Frames[1]), "A replaced frame the compositor never took was not released\n");

    if (Restore)
        ShowWindow(Window, SW_RESTORE);
    SetPropW(Window, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)FINISHED);
    ok_hr(DwmFlush(), S_OK);
    ok_hr(DwmFlush(), S_OK);
    ok(IsReleased(&Frames[0]), "The frame the animation showed was not released after it\n");
    ok(!IsReleased(&Frames[2]), "The current frame was released\n");

    RemovePropW(Window, DWM_PROP_TRANSITION_PROGRESS);
    DestroyWindow(Window);
    ok_hr(DwmFlush(), S_OK);
}

static void
TestCancelledBeforeFetch(const LUID *Luid, FRAME *Frames)
{
    HWND Desktop = GetDesktopWindow(), Window;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", NULL, WS_POPUP | WS_VISIBLE | WS_MINIMIZEBOX,
                             200, 160, SIZE, SIZE, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ok_hr(DwmFlush(), S_OK);

    ok(SetPropW(Desktop, DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)(GetTickCount() | 1)),
       "The composition hold could not be taken\n");
    Publish(Window, Luid, &Frames[0]);
    ShowWindow(Window, SW_MINIMIZE);
    Publish(Window, Luid, &Frames[1]);
    ok(!IsReleased(&Frames[0]), "The frame the animation shows was released before the compositor took it\n");
    ShowWindow(Window, SW_RESTORE);
    ok(IsReleased(&Frames[0]), "A cancelled animation kept a frame the compositor never took\n");
    ok(!IsReleased(&Frames[1]), "The current frame was released\n");
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);

    DestroyWindow(Window);
    ok_hr(DwmFlush(), S_OK);
}

START_TEST(minimized_buffer)
{
    ANIMATIONINFO Old = { sizeof(Old) }, Animate = { sizeof(Animate), TRUE };
    D3D11_TEXTURE2D_DESC Desc = { 0 };
    FRAME Frames[FRAMES] = { { 0 } };
    IDXGIAdapter *Adapter = NULL;
    IDXGIResource *Resource;
    IDXGIDevice *DxgiDevice = NULL;
    ID3D11Device *Device = NULL;
    DXGI_ADAPTER_DESC AdapterDesc;
    BOOL Enabled = FALSE;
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
    ok_hr(ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice), S_OK);
    ok_hr(IDXGIDevice_GetAdapter(DxgiDevice, &Adapter), S_OK);
    ok_hr(IDXGIAdapter_GetDesc(Adapter, &AdapterDesc), S_OK);

    Desc.Width = Desc.Height = SIZE;
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    for (Index = 0; Index < FRAMES; ++Index)
    {
        Frames[Index].Released = CreateEventW(NULL, TRUE, TRUE, NULL);
        hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Frames[Index].Texture);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto Done;
        ok_hr(ID3D11Texture2D_QueryInterface(Frames[Index].Texture, &IID_IDXGIResource, (void **)&Resource), S_OK);
        ok_hr(IDXGIResource_GetSharedHandle(Resource, &Frames[Index].Share), S_OK);
        IDXGIResource_Release(Resource);
    }

    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Old), &Old, 0);
    ok(SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0), "The animation could not be turned on\n");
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
    IDXGIAdapter_Release(Adapter);
    IDXGIDevice_Release(DxgiDevice);
    ID3D11Device_Release(Device);
}
