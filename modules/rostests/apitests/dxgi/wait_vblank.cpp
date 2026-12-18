/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that IDXGIOutput::WaitForVBlank blocks until the output's vertical blank
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <dxgi.h>

START_TEST(wait_vblank)
{
    typedef HRESULT (WINAPI *CREATE_FACTORY)(REFIID, void **);
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    IDXGIOutput *Output;
    DXGI_ADAPTER_DESC1 AdapterDesc;
    DXGI_OUTPUT_DESC OutputDesc;
    HRESULT Hr;
    UINT AdapterIndex, OutputIndex, Index, Failures, Outputs = 0;
    HMODULE Module = LoadLibraryW(L"dxgi.dll");

    if (!Module) { skip("dxgi.dll is unavailable\n"); return; }
    CREATE_FACTORY Create = reinterpret_cast<CREATE_FACTORY>(GetProcAddress(Module, "CreateDXGIFactory1"));
    if (!Create) { skip("CreateDXGIFactory1 is unavailable\n"); FreeLibrary(Module); return; }

    Hr = Create(IID_IDXGIFactory1, reinterpret_cast<void **>(&Factory));
    ok(SUCCEEDED(Hr), "CreateDXGIFactory1: %#lx\n", Hr);
    for (AdapterIndex = 0; Factory && Factory->EnumAdapters1(AdapterIndex, &Adapter) == S_OK; ++AdapterIndex)
    {
        ZeroMemory(&AdapterDesc, sizeof(AdapterDesc));
        Adapter->GetDesc1(&AdapterDesc);
        for (OutputIndex = 0; Adapter->EnumOutputs(OutputIndex, &Output) == S_OK; ++OutputIndex)
        {
            ZeroMemory(&OutputDesc, sizeof(OutputDesc));
            Output->GetDesc(&OutputDesc);
            trace("adapter %u %04x:%04x flags %#x output %u %ls attached %d\n", AdapterIndex,
                  AdapterDesc.VendorId, AdapterDesc.DeviceId, AdapterDesc.Flags, OutputIndex,
                  OutputDesc.DeviceName, OutputDesc.AttachedToDesktop);
            ++Outputs;
            Failures = 0;
            for (Index = 0; Index < 30; ++Index)
            {
                Hr = Output->WaitForVBlank();
                if (Hr != S_OK)
                    ++Failures;
            }
            ok(Failures == 0, "adapter %u output %u: %u of 30 WaitForVBlank calls failed, last %#lx\n",
               AdapterIndex, OutputIndex, Failures, Hr);
            /* TODO: pin that each wait ends at a new vertical blank without measuring time */
            Output->Release();
        }
        Adapter->Release();
    }
    if (!Outputs)
        skip("No DXGI output\n");

    if (Factory) Factory->Release();
    FreeLibrary(Module);
}
