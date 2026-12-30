/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetDesc of every output agrees with its display device, its mode and its monitor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <dxgi1_6.h>

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);
typedef DPI_AWARENESS_CONTEXT (WINAPI *SET_THREAD_DPI_AWARENESS_CONTEXT)(DPI_AWARENESS_CONTEXT);

static BOOL IsOnDesktop(LPCWSTR Name)
{
    for (DWORD i = 0;; ++i)
    {
        DISPLAY_DEVICEW Device = {sizeof(Device)};

        if (!EnumDisplayDevicesW(NULL, i, &Device, 0))
            return FALSE;
        if (!lstrcmpiW(Device.DeviceName, Name))
            return !!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
    }
}

static void TestOutput(IDXGIOutput *Output)
{
    DXGI_OUTPUT_DESC Desc = {};
    MONITORINFO Info = {sizeof(Info)};
    DEVMODEW Mode = {};
    HRESULT Hr = Output->GetDesc(&Desc);
    BOOL Result;
    RECT Expected;

    ok(Hr == S_OK, "GetDesc returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    ok(!!Desc.AttachedToDesktop == IsOnDesktop(Desc.DeviceName), "%ls has attached %d\n", Desc.DeviceName, Desc.AttachedToDesktop);
    if (!Desc.AttachedToDesktop)
        return;

    Mode.dmSize = sizeof(Mode);
    Result = EnumDisplaySettingsExW(Desc.DeviceName, ENUM_CURRENT_SETTINGS, &Mode, 0);
    ok(Result, "%ls has no current mode\n", Desc.DeviceName);
    if (Result)
    {
        SetRect(&Expected, Mode.dmPosition.x, Mode.dmPosition.y, Mode.dmPosition.x + (LONG)Mode.dmPelsWidth,
                Mode.dmPosition.y + (LONG)Mode.dmPelsHeight);
        ok(EqualRect(&Desc.DesktopCoordinates, &Expected), "%ls is at %ld,%ld-%ld,%ld, its mode at %ld,%ld-%ld,%ld\n", Desc.DeviceName,
           Desc.DesktopCoordinates.left, Desc.DesktopCoordinates.top, Desc.DesktopCoordinates.right, Desc.DesktopCoordinates.bottom,
           Expected.left, Expected.top, Expected.right, Expected.bottom);
    }
    Result = GetMonitorInfoW(Desc.Monitor, &Info);
    ok(Result, "%ls has monitor %p\n", Desc.DeviceName, Desc.Monitor);
    if (Result)
        ok(EqualRect(&Desc.DesktopCoordinates, &Info.rcMonitor), "the monitor of %ls is at %ld,%ld-%ld,%ld\n", Desc.DeviceName,
           Info.rcMonitor.left, Info.rcMonitor.top, Info.rcMonitor.right, Info.rcMonitor.bottom);
}

START_TEST(output_desc)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    CREATE_FACTORY1 Create = Dxgi ? reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(Dxgi, "CreateDXGIFactory1")) : NULL;
    SET_THREAD_DPI_AWARENESS_CONTEXT SetContext = reinterpret_cast<SET_THREAD_DPI_AWARENESS_CONTEXT>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"));
    DPI_AWARENESS_CONTEXT OldContext = SetContext ? SetContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) : NULL;
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    IDXGIOutput *Output;
    UINT Tested = 0;

    if (Create && SUCCEEDED(Create(IID_IDXGIFactory1, reinterpret_cast<void **>(&Factory))))
    {
        for (UINT i = 0; SUCCEEDED(Factory->EnumAdapters1(i, &Adapter)); ++i)
        {
            for (UINT j = 0; SUCCEEDED(Adapter->EnumOutputs(j, &Output)); ++j)
            {
                TestOutput(Output);
                Output->Release();
                ++Tested;
            }
            Adapter->Release();
        }
        Factory->Release();
    }
    if (!Tested)
        skip("no output\n");
    if (OldContext)
        SetContext(OldContext);
    if (Dxgi)
        FreeLibrary(Dxgi);
}
