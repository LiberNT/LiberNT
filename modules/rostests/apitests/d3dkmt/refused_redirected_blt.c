/*
 * PROJECT:     LiberNT D3DKMT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A refused present leaves its window's redirection surface free for the next frame
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winuser.h>
#include <libernt/dwmframe.h>

typedef HRESULT (WINAPI *PFN_DWMPDXGETWINDOWSHAREDSURFACE)(HWND, LUID, HMONITOR, DWORD, UINT *, HANDLE *, ULONGLONG *);
typedef HRESULT (WINAPI *PFN_DWMPDXUPDATEWINDOWSHAREDSURFACE)(HWND, ULONGLONG, DWORD, HMONITOR, const RECT *);

static PFN_DWMPDXGETWINDOWSHAREDSURFACE pDwmpDxGetWindowSharedSurface;
static PFN_DWMPDXUPDATEWINDOWSHAREDSURFACE pDwmpDxUpdateWindowSharedSurface;

static BOOL
RequestFrame(HWND Window, LUID Luid, HANDLE *Surface, ULONGLONG *OpenId, HRESULT *Result)
{
    HANDLE NewSurface = NULL;
    ULONGLONG NewId = 0;
    UINT Format = 0;

    *Result = pDwmpDxGetWindowSharedSurface(Window, Luid, NULL, DWM_DX_REDIRECTION_GDI_SURFACE, &Format, &NewSurface, &NewId);
    if (FAILED(*Result) || *Result == S_FALSE)
        return FALSE;
    if (NewId != 0)
        *OpenId = NewId;
    if (NewSurface == NULL)
        return FALSE;
    *Surface = NewSurface;
    return TRUE;
}

START_TEST(refused_redirected_blt)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CLOSEADAPTER Close;
    D3DKMT_CREATEDEVICE CreateDevice = { 0 };
    D3DKMT_DESTROYDEVICE DestroyDevice;
    D3DKMT_PRESENT Present;
    HANDLE Surface = NULL;
    ULONGLONG FirstId, OpenId = 0;
    RECT Client;
    LUID Luid;
    HWND Window = NULL;
    NTSTATUS Status;
    HRESULT hr;

    if (DwmApi == NULL)
    {
        skip("dwmapi.dll is not available\n");
        return;
    }
    pDwmpDxGetWindowSharedSurface = (PFN_DWMPDXGETWINDOWSHAREDSURFACE)GetProcAddress(DwmApi, MAKEINTRESOURCEA(100));
    pDwmpDxUpdateWindowSharedSurface = (PFN_DWMPDXUPDATEWINDOWSHAREDSURFACE)GetProcAddress(DwmApi, MAKEINTRESOURCEA(101));
    if (pDwmpDxGetWindowSharedSurface == NULL || pDwmpDxUpdateWindowSharedSurface == NULL)
    {
        skip("dwmapi ordinals 100/101 are not available\n");
        goto unload;
    }
    memset(&Open, 0, sizeof(Open));
    lstrcpyW(Open.DeviceName, L"\\\\.\\DISPLAY1");
    Status = D3DKMTOpenAdapterFromGdiDisplayName(&Open);
    ok(Status == STATUS_SUCCESS, "D3DKMTOpenAdapterFromGdiDisplayName returned 0x%08lX\n", (unsigned long)Status);
    if (!NT_SUCCESS(Status))
        goto unload;
    Luid = Open.AdapterLuid;
    Window = CreateWindowExW(0, L"STATIC", L"refused present", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 320, 240, NULL, NULL, NULL, NULL);
    if (Window == NULL)
    {
        skip("could not create the window\n");
        goto close;
    }
    if (!GetClientRect(Window, &Client))
    {
        ok(FALSE, "GetClientRect failed with error %lu\n", GetLastError());
        goto close;
    }

    if (!RequestFrame(Window, Luid, &Surface, &OpenId, &hr))
    {
        skip("no GDI redirection surface for the window: 0x%08lX\n", (unsigned long)hr);
        goto cancel;
    }
    FirstId = OpenId;
    ok(FirstId != 0, "an issued update must have an id\n");
    if (FirstId == 0)
        goto close;

    if (!RequestFrame(Window, Luid, &Surface, &OpenId, &hr))
    {
        ok(FALSE, "asking again before the frame is sent gave no surface: 0x%08lX\n", (unsigned long)hr);
        goto cancel;
    }
    ok(OpenId == FirstId, "asking again must return the same frame, got %I64x after %I64x\n", OpenId, FirstId);

    memset(&CreateDevice, 0, sizeof(CreateDevice));
    CreateDevice.hAdapter = Open.hAdapter;
    Status = D3DKMTCreateDevice(&CreateDevice);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreateDevice returned 0x%08lX\n", (unsigned long)Status);
    if (!NT_SUCCESS(Status))
        goto cancel;

    memset(&Present, 0, sizeof(Present));
    Present.hDevice = CreateDevice.hDevice;
    Present.hWindow = Window;
    Present.Flags.Blt = 1;
    Present.Flags.DstRectValid = 1;
    Present.Flags.RedirectedBlt = 1;
    Present.DstRect = Client;
    Present.PresentHistoryToken.Model = D3DKMT_PM_REDIRECTED_BLT;
    Present.PresentHistoryToken.Token.Blt.hPhysicalSurface = (ULONG_PTR)Surface;
    Present.PresentHistoryToken.Token.Blt.EventId = FirstId;
    Status = D3DKMTPresent(&Present);
    ok(!NT_SUCCESS(Status), "a present without a source must be refused, got 0x%08lX\n", (unsigned long)Status);

    if (!RequestFrame(Window, Luid, &Surface, &OpenId, &hr))
    {
        ok(FALSE, "the window must accept a new frame after a refused one, got 0x%08lX\n", (unsigned long)hr);
        goto destroy;
    }
    ok(OpenId == FirstId, "a refused frame must stay open, got %I64x after %I64x\n", OpenId, FirstId);

    hr = pDwmpDxUpdateWindowSharedSurface(Window, OpenId, DWM_DX_REDIRECTION_GDI_SURFACE | DWM_DX_UPDATE_CANCEL, NULL, NULL);
    ok(hr == S_OK, "cancel returned 0x%08lX\n", (unsigned long)hr);
    if (!RequestFrame(Window, Luid, &Surface, &OpenId, &hr))
    {
        ok(FALSE, "a frame after a cancelled one returned 0x%08lX\n", (unsigned long)hr);
        goto destroy;
    }
    ok(OpenId == FirstId, "a frame after a cancelled one has id %I64x after %I64x\n", OpenId, FirstId);
    hr = pDwmpDxUpdateWindowSharedSurface(Window, OpenId, DWM_DX_REDIRECTION_GDI_SURFACE, NULL, &Client);
    ok(hr == S_OK, "update returned 0x%08lX\n", (unsigned long)hr);
    if (FAILED(hr))
        goto destroy;
    if (!RequestFrame(Window, Luid, &Surface, &OpenId, &hr))
    {
        ok(FALSE, "a frame after the update gave no surface: 0x%08lX\n", (unsigned long)hr);
        goto destroy;
    }
    ok(hr == DWM_S_GDI_REDIRECTION_SURFACE, "a frame after the update returned 0x%08lX\n", (unsigned long)hr);
    trace("after the update: id %I64x after %I64x\n", OpenId, FirstId);

destroy:
    memset(&DestroyDevice, 0, sizeof(DestroyDevice));
    DestroyDevice.hDevice = CreateDevice.hDevice;
    Status = D3DKMTDestroyDevice(&DestroyDevice);
    ok(Status == STATUS_SUCCESS, "D3DKMTDestroyDevice returned 0x%08lX\n", (unsigned long)Status);
cancel:
    if (OpenId != 0)
        (void)pDwmpDxUpdateWindowSharedSurface(Window, OpenId, DWM_DX_REDIRECTION_GDI_SURFACE | DWM_DX_UPDATE_CANCEL, NULL, NULL);
close:
    if (Window != NULL)
        DestroyWindow(Window);
    Close.hAdapter = Open.hAdapter;
    Status = D3DKMTCloseAdapter(&Close);
    ok(Status == STATUS_SUCCESS, "D3DKMTCloseAdapter returned 0x%08lX\n", (unsigned long)Status);
unload:
    FreeLibrary(DwmApi);
}
