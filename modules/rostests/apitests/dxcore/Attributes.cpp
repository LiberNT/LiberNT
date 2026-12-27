/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DXCore adapter attributes come from the list in the key of the adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <winternl.h>
#include <stdint.h>
#include <dxgi.h>
#include <d3dkmthk.h>
#include <apitest.h>
#include <initguid.h>
#include <dxcore.h>

#define D3D11 0x001
#define D3D12 0x002
#define COMPUTE 0x004
#define ML 0x008
#define MEDIA 0x010
#define GPU 0x020
#define ACCELERATOR 0x040
#define NPU 0x080
#define NO_ADAPTER 0x8000
#define RECENT 0x10000

#define S_D3D11 L"{8C47866B-7583-450D-F0F0-6BADA895AF4B}\0"
#define S_D3D12 L"{0C9ECE4D-2F6E-4F01-8C96-E89E331B47B1}\0"
#define S_COMPUTE L"{248E2800-A793-4724-ABAA-23A6DE1BE090}\0"
#define S_ML L"{B71B0D41-1088-422F-A27C-0250B7D3A988}\0"
#define S_MEDIA L"{8EB2C848-82F6-4B49-AA87-AECFCF0174C6}\0"
#define S_GPU L"{B69EB219-3DED-4464-979F-A00BD4687006}\0"
#define S_ACCELERATOR L"{E0B195DA-58EF-4A22-90F1-1F28169CAB8D}\0"
#define S_NPU L"{D46140C4-ADD7-451B-9E56-06FE8C3B58ED}\0"
#define S_UNKNOWN L"{11111111-2222-3333-4444-555555555555}\0"
#define S_EIGHT S_UNKNOWN S_UNKNOWN S_UNKNOWN S_UNKNOWN S_UNKNOWN S_UNKNOWN S_UNKNOWN S_UNKNOWN
#define S_MANY S_EIGHT S_EIGHT S_EIGHT S_EIGHT S_EIGHT S_EIGHT S_EIGHT S_EIGHT

static const struct
{
    DWORD Bit;
    const GUID *Attribute;
}
Attributes[] =
{
    { D3D11, &DXCORE_ADAPTER_ATTRIBUTE_D3D11_GRAPHICS },
    { D3D12, &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GRAPHICS },
    { COMPUTE, &DXCORE_ADAPTER_ATTRIBUTE_D3D12_CORE_COMPUTE },
    { ML, &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GENERIC_ML },
    { MEDIA, &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GENERIC_MEDIA },
    { GPU, &DXCORE_HARDWARE_TYPE_ATTRIBUTE_GPU },
    { ACCELERATOR, &DXCORE_HARDWARE_TYPE_ATTRIBUTE_COMPUTE_ACCELERATOR },
    { NPU, &DXCORE_HARDWARE_TYPE_ATTRIBUTE_NPU },
};

static BOOL FindSoftwareAdapter(LUID *Luid)
{
    D3DKMT_ADAPTERINFO Infos[16] = {};
    D3DKMT_ENUMADAPTERS2 Enumerate = { ARRAYSIZE(Infos), Infos };
    BOOL Found = FALSE;

    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&Enumerate)))
        return FALSE;
    for (UINT i = 0; i < Enumerate.NumAdapters; i++)
    {
        D3DKMT_ADAPTERTYPE Type = {};
        D3DKMT_QUERYADAPTERINFO Query = { Infos[i].hAdapter, KMTQAITYPE_ADAPTERTYPE, &Type, sizeof(Type) };
        D3DKMT_CLOSEADAPTER Close = { Infos[i].hAdapter };

        if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&Query)) && Type.SoftwareDevice && Type.RenderSupported)
        {
            *Luid = Infos[i].AdapterLuid;
            Found = TRUE;
        }
        D3DKMTCloseAdapter(&Close);
    }
    return Found;
}

/* DXCore reads the list once per process, so every case asks a new one */
static DWORD ReadAttributes(void)
{
    IDXCoreAdapterFactory *Factory = NULL;
    IDXCoreAdapterFactory1 *Recent = NULL;
    IDXCoreAdapter *Adapter = NULL;
    DWORD Mask = 0;
    LUID Luid;

    if (!FindSoftwareAdapter(&Luid) || FAILED(DXCoreCreateAdapterFactory(IID_IDXCoreAdapterFactory, (void **)&Factory)))
        return NO_ADAPTER;
    if (SUCCEEDED(Factory->QueryInterface(IID_IDXCoreAdapterFactory1, (void **)&Recent)))
    {
        Mask |= RECENT;
        Recent->Release();
    }
    if (FAILED(Factory->GetAdapterByLuid(Luid, IID_IDXCoreAdapter, (void **)&Adapter)))
    {
        Factory->Release();
        return NO_ADAPTER;
    }
    for (UINT i = 0; i < ARRAYSIZE(Attributes); i++)
    {
        if (Adapter->IsAttributeSupported(*Attributes[i].Attribute))
            Mask |= Attributes[i].Bit;
    }
    Adapter->Release();
    Factory->Release();
    return Mask;
}

static DWORD AskNewProcess(const char *Program)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process = {};
    char Command[MAX_PATH + 32];
    DWORD Mask = NO_ADAPTER;

    sprintf(Command, "\"%s\" Attributes child", Program);
    if (!CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return NO_ADAPTER;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Mask);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Mask;
}

struct SavedValue
{
    const WCHAR *Name;
    BYTE Data[4096];
    DWORD Size;
    DWORD Type;
    BOOL Present;
};

static BOOL SaveValue(HKEY Key, SavedValue *Value, const WCHAR *Name)
{
    LONG Error;

    Value->Name = Name;
    Value->Size = sizeof(Value->Data);
    Error = RegQueryValueExW(Key, Name, NULL, &Value->Type, Value->Data, &Value->Size);
    Value->Present = Error == ERROR_SUCCESS;
    return Error == ERROR_SUCCESS || Error == ERROR_FILE_NOT_FOUND;
}

static void RestoreValue(HKEY Key, const SavedValue *Value)
{
    LONG Error;

    if (Value->Present)
        Error = RegSetValueExW(Key, Value->Name, 0, Value->Type, Value->Data, Value->Size);
    else
        Error = RegDeleteValueW(Key, Value->Name);
    ok(Error == ERROR_SUCCESS || (!Value->Present && Error == ERROR_FILE_NOT_FOUND), "restore %ls: %ld\n", Value->Name,
       Error);
}

static const struct
{
    const char *Name;
    const WCHAR *List;
    DWORD ListSize;
    const WCHAR *Fallback;
    DWORD FallbackSize;
    DWORD Type;
    DWORD Expected;
}
Cases[] =
{
#define LIST(x) x, sizeof(x)
#define NONE NULL, 0
    { "no list", NONE, NONE, REG_MULTI_SZ, D3D11 | D3D12 | COMPUTE | GPU },
    { "d3d12", LIST(S_D3D12), NONE, REG_MULTI_SZ, D3D12 | GPU },
    { "compute", LIST(S_COMPUTE), NONE, REG_MULTI_SZ, COMPUTE | ACCELERATOR },
    { "compute and gpu", LIST(S_COMPUTE S_GPU), NONE, REG_MULTI_SZ, COMPUTE | GPU },
    { "npu and compute", LIST(S_NPU S_COMPUTE), NONE, REG_MULTI_SZ, COMPUTE | NPU },
    { "three hardware types", LIST(S_NPU S_ACCELERATOR S_GPU S_D3D11), NONE, REG_MULTI_SZ, D3D11 | GPU },
    { "unusable entries", LIST(L"text\0" S_UNKNOWN S_D3D11), NONE, REG_MULTI_SZ, D3D11 | GPU },
    { "only an unknown entry", LIST(S_UNKNOWN), NONE, REG_MULTI_SZ, 0 },
    { "machine learning and media", LIST(S_ML S_MEDIA S_COMPUTE S_GPU), NONE, REG_MULTI_SZ, COMPUTE | ML | MEDIA | GPU },
    { "long list", LIST(S_MANY S_COMPUTE), NONE, REG_MULTI_SZ, COMPUTE | ACCELERATOR },
    { "older name", NONE, LIST(S_D3D12), REG_MULTI_SZ, D3D12 | GPU },
    { "empty list and older name", LIST(L""), LIST(S_D3D11), REG_MULTI_SZ, D3D11 | GPU },
    { "both names", LIST(S_D3D12), LIST(S_D3D11), REG_MULTI_SZ, D3D12 | GPU },
    { "wrong type", LIST(S_COMPUTE), NONE, REG_SZ, D3D11 | D3D12 | COMPUTE | GPU },
};

START_TEST(Attributes)
{
    static SavedValue List, Fallback;
    char **Arguments;
    LONG Error;
    HKEY Key;

    if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "child"))
        ExitProcess(ReadAttributes());

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\BasicRender", 0,
                          KEY_READ | KEY_SET_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
    {
        skip("the key of the software adapter cannot be written: %ld\n", Error);
        return;
    }
    if (SaveValue(Key, &List, L"DXCoreAttributes") && SaveValue(Key, &Fallback, L"DXAttributes"))
    {
        for (UINT i = 0; i < ARRAYSIZE(Cases); i++)
        {
            DWORD Expected = Cases[i].Expected, Mask;

            RegDeleteValueW(Key, List.Name);
            RegDeleteValueW(Key, Fallback.Name);
            if (Cases[i].List)
            {
                ok(RegSetValueExW(Key, List.Name, 0, Cases[i].Type, (const BYTE *)Cases[i].List, Cases[i].ListSize)
                   == ERROR_SUCCESS, "%s: list not written\n", Cases[i].Name);
            }
            if (Cases[i].Fallback)
            {
                ok(RegSetValueExW(Key, Fallback.Name, 0, Cases[i].Type, (const BYTE *)Cases[i].Fallback,
                   Cases[i].FallbackSize) == ERROR_SUCCESS, "%s: older name not written\n", Cases[i].Name);
            }
            Mask = AskNewProcess(Arguments[0]);
            /* The machine learning and media attributes are younger than the first DXCore */
            if (!(Mask & RECENT))
                Expected &= ~(ML | MEDIA);
            Mask &= ~RECENT;
            ok(Mask == Expected, "%s: attributes %#lx, expected %#lx\n", Cases[i].Name, Mask, Expected);
        }
        RestoreValue(Key, &List);
        RestoreValue(Key, &Fallback);
    }
    else
    {
        skip("the driver key holds values the test cannot restore\n");
    }
    RegCloseKey(Key);
}
