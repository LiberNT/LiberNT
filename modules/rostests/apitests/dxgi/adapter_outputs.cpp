/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DXGI enumerates the primary display output on the first adapter only, as its first output
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arifing193@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <dxgi1_6.h>

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);

struct DISPLAY_LAYOUT
{
    DISPLAYCONFIG_PATH_INFO Paths[16];
    DISPLAYCONFIG_MODE_INFO Modes[32];
    UINT32 PathCount, ModeCount;
};

static BOOL GetPrimaryDisplay(WCHAR *Name, UINT Count)
{
    DISPLAY_DEVICEW Device = {sizeof(Device)};

    for (DWORD i = 0; EnumDisplayDevicesW(NULL, i, &Device, 0); ++i)
    {
        if (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
        {
            lstrcpynW(Name, Device.DeviceName, Count);
            return TRUE;
        }
    }
    return FALSE;
}

static UINT CountPrimary(IDXGIAdapter1 *Adapter, UINT Index, const WCHAR *Primary)
{
    IDXGIOutput *Output;
    UINT Found = 0, o;
    HRESULT Hr;

    for (o = 0; SUCCEEDED(Hr = Adapter->EnumOutputs(o, &Output)); ++o)
    {
        DXGI_OUTPUT_DESC Desc = {};
        Output->GetDesc(&Desc);
        if (!lstrcmpiW(Desc.DeviceName, Primary))
        {
            ok(!o, "adapter %u: the primary display %ls is output %u\n", Index, Primary, o);
            ++Found;
        }
        Output->Release();
    }
    ok(Hr == DXGI_ERROR_NOT_FOUND, "adapter %u: output %u returned %#lx\n", Index, o, Hr);
    return Found;
}

static void CheckOutputs(CREATE_FACTORY1 Create)
{
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    WCHAR Primary[32];
    UINT Holders = 0, Holder = ~0u;

    if (FAILED(Create(IID_IDXGIFactory1, reinterpret_cast<void **>(&Factory))))
    {
        skip("no DXGI factory\n");
        return;
    }
    if (!GetPrimaryDisplay(Primary, ARRAYSIZE(Primary)))
    {
        skip("no primary display\n");
        Factory->Release();
        return;
    }
    for (UINT i = 0; SUCCEEDED(Factory->EnumAdapters1(i, &Adapter)); ++i)
    {
        UINT Found = CountPrimary(Adapter, i, Primary);
        ok(Found <= 1, "adapter %u enumerates %ls %u times\n", i, Primary, Found);
        if (Found)
        {
            ++Holders;
            Holder = i;
        }
        Adapter->Release();
    }
    ok(Holders == 1 && Holder == 0, "%ls enumerated by %u adapters, last %u\n", Primary, Holders, Holder);
    Factory->Release();
}

static UINT HoldAdapters(CREATE_FACTORY1 Create, IDXGIAdapter1 **Held, UINT Count)
{
    IDXGIFactory1 *Factory = NULL;
    UINT i = 0;

    if (FAILED(Create(IID_IDXGIFactory1, reinterpret_cast<void **>(&Factory))))
        return 0;
    while (i < Count && SUCCEEDED(Factory->EnumAdapters1(i, &Held[i])))
        ++i;
    Factory->Release();
    return i;
}

static void CheckHeldAdapters(IDXGIAdapter1 **Held, UINT Count)
{
    WCHAR Primary[32];
    UINT Found = 0;

    if (!GetPrimaryDisplay(Primary, ARRAYSIZE(Primary)))
    {
        skip("no primary display\n");
        return;
    }
    for (UINT i = 0; i < Count; ++i)
        Found += CountPrimary(Held[i], i, Primary);
    ok(Found == 1, "%ls enumerated %u times by the adapters from before\n", Primary, Found);
}

static LONG ApplyLayout(DISPLAY_LAYOUT *Layout)
{
    return SetDisplayConfig(Layout->PathCount, Layout->Paths, Layout->ModeCount, Layout->Modes,
                            SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES);
}

static BOOL MakeOtherDisplayPrimary(DISPLAY_LAYOUT Layout)
{
    POINTL Origin = {};
    UINT32 i;

    for (i = 0; i < Layout.ModeCount; ++i)
    {
        if (Layout.Modes[i].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE &&
            (Layout.Modes[i].sourceMode.position.x || Layout.Modes[i].sourceMode.position.y))
        {
            Origin = Layout.Modes[i].sourceMode.position;
            break;
        }
    }
    if (i == Layout.ModeCount)
        return FALSE;
    for (i = 0; i < Layout.ModeCount; ++i)
    {
        if (Layout.Modes[i].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
            continue;
        Layout.Modes[i].sourceMode.position.x -= Origin.x;
        Layout.Modes[i].sourceMode.position.y -= Origin.y;
    }
    return ApplyLayout(&Layout) == ERROR_SUCCESS;
}

START_TEST(adapter_outputs)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    CREATE_FACTORY1 Create = Dxgi ? reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(Dxgi, "CreateDXGIFactory1")) : NULL;
    WCHAR Before[32] = {}, After[32] = {};
    DISPLAY_LAYOUT Layout, Extended;
    IDXGIAdapter1 *Held[16];
    UINT HeldCount;
    BOOL Applied = FALSE, Known = TRUE;
    LONG Result;

    if (!Create)
    {
        skip("no DXGI factory\n");
        return;
    }
    CheckOutputs(Create);
    Layout.PathCount = ARRAYSIZE(Layout.Paths);
    Layout.ModeCount = ARRAYSIZE(Layout.Modes);
    if (!GetPrimaryDisplay(Before, ARRAYSIZE(Before)) ||
        QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &Layout.PathCount, Layout.Paths, &Layout.ModeCount, Layout.Modes, NULL) != ERROR_SUCCESS)
    {
        skip("the layout of the displays is not known\n");
        FreeLibrary(Dxgi);
        return;
    }
    Extended = Layout;
    if (GetSystemMetrics(SM_CMONITORS) < 2)
    {
        Applied = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND) == ERROR_SUCCESS;
        Extended.PathCount = ARRAYSIZE(Extended.Paths);
        Extended.ModeCount = ARRAYSIZE(Extended.Modes);
        Result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &Extended.PathCount, Extended.Paths, &Extended.ModeCount, Extended.Modes, NULL);
        ok(Result == ERROR_SUCCESS, "reading the extended layout returned %ld\n", Result);
        Known = Result == ERROR_SUCCESS;
    }
    if (GetSystemMetrics(SM_CMONITORS) < 2)
    {
        skip("one display only\n");
    }
    else if (!Known)
    {
        skip("the extended layout is not known\n");
    }
    else
    {
        CheckOutputs(Create);
        HeldCount = HoldAdapters(Create, Held, ARRAYSIZE(Held));
        ok(HeldCount != 0, "no adapter\n");
        CheckHeldAdapters(Held, HeldCount);
        Applied = TRUE;
        if (MakeOtherDisplayPrimary(Extended) && GetPrimaryDisplay(After, ARRAYSIZE(After)) && lstrcmpiW(Before, After))
        {
            CheckOutputs(Create);
            CheckHeldAdapters(Held, HeldCount);
        }
        else
        {
            skip("%ls stays the primary display\n", Before);
        }
        for (UINT i = 0; i < HeldCount; ++i)
            Held[i]->Release();
    }
    if (Applied)
    {
        Result = ApplyLayout(&Layout);
        ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
        ok(GetPrimaryDisplay(After, ARRAYSIZE(After)) && !lstrcmpiW(Before, After), "%ls is the primary display, it was %ls\n", After, Before);
        CheckOutputs(Create);
    }
    FreeLibrary(Dxgi);
}
