/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DXGI has one output for each monitor, also when displays are duplicated
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <dxgi1_6.h>
#include "topology.h"

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);

static void CheckOutput(IDXGIOutput *Output, const char *Layout, UINT AdapterIndex, UINT Index)
{
    MONITORINFOEXW Info = {};
    DXGI_OUTPUT_DESC Desc = {};
    HRESULT Hr = Output->GetDesc(&Desc);

    ok(Hr == S_OK, "%s: adapter %u output %u: GetDesc returned %#lx\n", Layout, AdapterIndex, Index, Hr);
    ok(Desc.AttachedToDesktop, "%s: adapter %u output %u is not on the desktop\n", Layout, AdapterIndex, Index);
    Info.cbSize = sizeof(Info);
    ok(GetMonitorInfoW(Desc.Monitor, reinterpret_cast<MONITORINFO *>(&Info)), "%s: adapter %u output %u has no monitor\n", Layout, AdapterIndex, Index);
    ok(!lstrcmpiW(Info.szDevice, Desc.DeviceName), "%s: adapter %u output %u is %ls on the monitor of %ls\n", Layout,
       AdapterIndex, Index, Desc.DeviceName, Info.szDevice);
    ok(EqualRect(&Info.rcMonitor, &Desc.DesktopCoordinates), "%s: %ls is at %ld,%ld-%ld,%ld, its monitor at %ld,%ld-%ld,%ld\n",
       Layout, Desc.DeviceName, Desc.DesktopCoordinates.left, Desc.DesktopCoordinates.top, Desc.DesktopCoordinates.right,
       Desc.DesktopCoordinates.bottom, Info.rcMonitor.left, Info.rcMonitor.top, Info.rcMonitor.right, Info.rcMonitor.bottom);
}

static void CheckOutputs(CREATE_FACTORY1 Create, const char *Layout)
{
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    IDXGIOutput *Output;
    const int Monitors = GetSystemMetrics(SM_CMONITORS);
    int Outputs = 0;
    HRESULT Hr = Create(IID_IDXGIFactory1, reinterpret_cast<void **>(&Factory));

    ok(Hr == S_OK, "%s: CreateDXGIFactory1 returned %#lx\n", Layout, Hr);
    if (FAILED(Hr))
        return;
    for (UINT i = 0; SUCCEEDED(Factory->EnumAdapters1(i, &Adapter)); ++i)
    {
        for (UINT o = 0; SUCCEEDED(Adapter->EnumOutputs(o, &Output)); ++o)
        {
            CheckOutput(Output, Layout, i, o);
            Output->Release();
            ++Outputs;
        }
        Adapter->Release();
    }
    ok(Outputs == Monitors, "%s: %d outputs for %d monitors\n", Layout, Outputs, Monitors);
    Factory->Release();
}

START_TEST(duplicated_outputs)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    CREATE_FACTORY1 Create = Dxgi ? reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(Dxgi, "CreateDXGIFactory1")) : NULL;
    static TOPOLOGY Original;
    LONG Result;

    if (!Create)
    {
        skip("no DXGI factory\n");
        return;
    }
    if (!SaveTopology(&Original))
    {
        skip("the displays could not be queried\n");
        return;
    }
    Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND);
    if (Result != ERROR_SUCCESS || GetSystemMetrics(SM_CMONITORS) < 2)
        skip("the desktop does not extend to a second display: %ld\n", Result);
    else
    {
        CheckOutputs(Create, "extended");
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_CLONE);
        ok(Result == ERROR_SUCCESS, "duplicating the displays returned %ld\n", Result);
        if (Result == ERROR_SUCCESS)
            CheckOutputs(Create, "duplicated");
    }
    RestoreTopology(&Original);
    FreeLibrary(Dxgi);
}
