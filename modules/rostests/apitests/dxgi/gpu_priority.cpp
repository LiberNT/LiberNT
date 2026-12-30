/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDXGIDevice GPU thread priority of a Direct3D 11 device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arifing193@gmail.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi.h>

typedef HRESULT (WINAPI *CREATE_DEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *,
                                         UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);

static BOOL SetIncreaseBasePriority(BOOL Enable)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Done;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = Enable ? SE_PRIVILEGE_ENABLED : 0;
    Done = LookupPrivilegeValueW(NULL, L"SeIncreaseBasePriorityPrivilege", &Privileges.Privileges[0].Luid) &&
           AdjustTokenPrivileges(Token, FALSE, &Privileges, sizeof(Privileges), NULL, NULL) &&
           GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Done;
}

START_TEST(gpu_priority)
{
    static const struct { INT Value; HRESULT Set; INT Get; } Values[] =
    {
        { 0, S_OK, 0 }, { 7, S_OK, 7 }, { -7, S_OK, -7 }, { 8, E_INVALIDARG, -7 }, { -8, E_INVALIDARG, -7 }, { 3, S_OK, 3 },
        { 0x4000001E, S_OK, 3 }, { 0x40000000, S_OK, 3 }, { 0x4000001F, E_INVALIDARG, 3 }, { 0x40000020, E_INVALIDARG, 3 },
        { 0x60000001, E_INVALIDARG, 3 }, { (INT)0xC000001E, E_INVALIDARG, 3 }, { -2, S_OK, -2 },
    };
    ID3D11Device *Device = NULL;
    IDXGIDevice *Dxgi = NULL;
    INT Priority;
    HRESULT Hr;
    UINT Index;
    BOOL Privileged;

    HMODULE Module = LoadLibraryW(L"d3d11.dll");
    if (!Module) { skip("d3d11.dll is unavailable\n"); return; }
    CREATE_DEVICE Create = reinterpret_cast<CREATE_DEVICE>(GetProcAddress(Module, "D3D11CreateDevice"));
    if (!Create || FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL)))
    {
        skip("no D3D11 device\n");
        FreeLibrary(Module);
        return;
    }
    Hr = Device->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&Dxgi));
    ok(Hr == S_OK, "IDXGIDevice: %#lx\n", Hr);
    if (Dxgi)
    {
        Priority = 0x55;
        Hr = Dxgi->GetGPUThreadPriority(&Priority);
        ok(Hr == S_OK && Priority == 0, "initial GetGPUThreadPriority: %#lx, %d\n", Hr, Priority);
        Hr = Dxgi->GetGPUThreadPriority(NULL);
        ok(Hr == E_INVALIDARG, "GetGPUThreadPriority(NULL): %#lx\n", Hr);
        Privileged = SetIncreaseBasePriority(TRUE);
        for (Index = 0; Index < ARRAYSIZE(Values); ++Index)
        {
            Hr = Dxgi->SetGPUThreadPriority(Values[Index].Value);
            ok(Hr == Values[Index].Set, "SetGPUThreadPriority(%#x): %#lx\n", Values[Index].Value, Hr);
            Priority = 0x55;
            Hr = Dxgi->GetGPUThreadPriority(&Priority);
            ok(Hr == S_OK && Priority == Values[Index].Get, "GetGPUThreadPriority after %#x: %#lx, %#x\n",
               Values[Index].Value, Hr, Priority);
        }
        if (!Privileged)
            skip("SeIncreaseBasePriorityPrivilege is not held\n");
        else if (!SetIncreaseBasePriority(FALSE))
            skip("SeIncreaseBasePriorityPrivilege cannot be disabled\n");
        else
        {
            Hr = Dxgi->SetGPUThreadPriority(0x4000001E);
            ok(Hr == (HRESULT)0x8876086A, "SetGPUThreadPriority(0x4000001e) without the privilege: %#lx\n", Hr);
            Hr = Dxgi->SetGPUThreadPriority(0x4000001D);
            ok(Hr == S_OK, "SetGPUThreadPriority(0x4000001d) without the privilege: %#lx\n", Hr);
            Priority = 0x55;
            Hr = Dxgi->GetGPUThreadPriority(&Priority);
            ok(Hr == S_OK && Priority == -2, "GetGPUThreadPriority after the absolute sets: %#lx, %#x\n", Hr, Priority);
            SetIncreaseBasePriority(TRUE);
        }
        Dxgi->Release();
    }
    Device->Release();
    FreeLibrary(Module);
}
