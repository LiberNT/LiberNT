/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DXGI adapter keeps an output whose display leaves the desktop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <dxgi1_6.h>

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);

static BOOL FindSecondOutput(IDXGIFactory1 *Factory, IDXGIAdapter1 **Adapter, IDXGIOutput **Output, UINT *Index,
                             DXGI_OUTPUT_DESC *Desc)
{
    MONITORINFO Info = {sizeof(Info)};

    for (UINT i = 0; SUCCEEDED(Factory->EnumAdapters1(i, Adapter)); ++i)
    {
        for (*Index = 0; SUCCEEDED((*Adapter)->EnumOutputs(*Index, Output)); ++*Index)
        {
            if (SUCCEEDED((*Output)->GetDesc(Desc)) && GetMonitorInfoW(Desc->Monitor, &Info) && !(Info.dwFlags & MONITORINFOF_PRIMARY))
                return TRUE;
            (*Output)->Release();
        }
        (*Adapter)->Release();
    }
    return FALSE;
}

static LONG ApplyStored(const WCHAR *Device, DEVMODEW *Mode)
{
    LONG Result = ChangeDisplaySettingsExW(Device, Mode, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);

    if (Result != DISP_CHANGE_SUCCESSFUL)
        return Result;
    return ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
}

static void CheckDetached(IDXGIAdapter1 *Adapter, IDXGIOutput *Output, UINT Index, const DXGI_OUTPUT_DESC *Attached)
{
    IDXGIOutput *Again = NULL;
    DXGI_OUTPUT_DESC Desc = {};
    HRESULT Hr = Output->GetDesc(&Desc);

    ok(Hr == S_OK, "the old output: GetDesc returned %#lx\n", Hr);
    ok(!lstrcmpiW(Desc.DeviceName, Attached->DeviceName), "the old output is now %ls\n", Desc.DeviceName);
    ok(!Desc.AttachedToDesktop, "the old output is still on the desktop\n");
    ok(Desc.Rotation == Attached->Rotation, "the old output has rotation %d, it was %d\n", Desc.Rotation, Attached->Rotation);

    Hr = Adapter->EnumOutputs(Index, &Again);
    ok(Hr == S_OK, "EnumOutputs(%u) returned %#lx after %ls left the desktop\n", Index, Hr, Attached->DeviceName);
    if (FAILED(Hr))
        return;
    ZeroMemory(&Desc, sizeof(Desc));
    Hr = Again->GetDesc(&Desc);
    ok(Hr == S_OK, "the new output: GetDesc returned %#lx\n", Hr);
    ok(!lstrcmpiW(Desc.DeviceName, Attached->DeviceName), "the new output is %ls instead of %ls\n", Desc.DeviceName, Attached->DeviceName);
    ok(!Desc.AttachedToDesktop, "the new output is on the desktop\n");
    ok(IsRectEmpty(&Desc.DesktopCoordinates), "the new output is at %ld,%ld-%ld,%ld\n", Desc.DesktopCoordinates.left,
       Desc.DesktopCoordinates.top, Desc.DesktopCoordinates.right, Desc.DesktopCoordinates.bottom);
    ok(Desc.Rotation == DXGI_MODE_ROTATION_IDENTITY, "the new output has rotation %d\n", Desc.Rotation);
    ok(Desc.Monitor == NULL, "the new output has monitor %p\n", Desc.Monitor);
    Again->Release();
}

static void TestDetach(IDXGIFactory1 *Factory)
{
    DXGI_OUTPUT_DESC Attached, Desc = {};
    DEVMODEW Original = {}, Detach = {};
    IDXGIAdapter1 *Adapter;
    IDXGIOutput *Output;
    UINT Index;
    LONG Result;
    HRESULT Hr;

    if (!FindSecondOutput(Factory, &Adapter, &Output, &Index, &Attached))
    {
        skip("no output beside the main display\n");
        return;
    }
    Original.dmSize = Detach.dmSize = sizeof(Original);
    ok(EnumDisplaySettingsW(Attached.DeviceName, ENUM_CURRENT_SETTINGS, &Original), "%ls has no current mode\n", Attached.DeviceName);
    Original.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Detach.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Result = ApplyStored(Attached.DeviceName, &Detach);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "detaching %ls returned %ld\n", Attached.DeviceName, Result);
    if (Result == DISP_CHANGE_SUCCESSFUL)
        CheckDetached(Adapter, Output, Index, &Attached);

    Result = ApplyStored(Attached.DeviceName, &Original);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "attaching %ls again returned %ld\n", Attached.DeviceName, Result);
    Hr = Output->GetDesc(&Desc);
    ok(Hr == S_OK && Desc.AttachedToDesktop && EqualRect(&Desc.DesktopCoordinates, &Attached.DesktopCoordinates),
       "after the return of %ls: %#lx, attached %d, at %ld,%ld-%ld,%ld\n", Attached.DeviceName, Hr, Desc.AttachedToDesktop,
       Desc.DesktopCoordinates.left, Desc.DesktopCoordinates.top, Desc.DesktopCoordinates.right, Desc.DesktopCoordinates.bottom);
    Output->Release();
    Adapter->Release();
}

START_TEST(detached_output)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    CREATE_FACTORY1 Create = Dxgi ? reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(Dxgi, "CreateDXGIFactory1")) : NULL;
    IDXGIFactory1 *Factory = NULL;
    LONG Result;

    if (!Create || FAILED(Create(IID_IDXGIFactory1, reinterpret_cast<void **>(&Factory))))
    {
        skip("no DXGI factory\n");
        return;
    }
    Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND);
    if (Result != ERROR_SUCCESS || GetSystemMetrics(SM_CMONITORS) < 2)
        skip("the desktop does not extend to a second display: %ld\n", Result);
    else
        TestDetach(Factory);
    Factory->Release();
    FreeLibrary(Dxgi);
}
