/*
 * PROJECT:     ReactX Direct3D 9
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Exported entry points and the compatibility shim switches
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#include "d3d9.hpp"
#include "shadervalidator.hpp"

extern const WCHAR RxTraceModule[] = L"d3d9";

IDirect3D9*
WINAPI
Direct3DCreate9(
    _In_ UINT SdkVersion)
{
    IDirect3D9Ex* Object;

    D9CreateObject(SdkVersion, FALSE, &Object, nullptr, 0);
    return Object;
}

HRESULT
WINAPI
Direct3DCreate9Ex(
    _In_ UINT SdkVersion,
    _Outptr_ IDirect3D9Ex** Object)
{
    return D9CreateObject(SdkVersion, TRUE, Object, nullptr, 0);
}

IDirect3D9*
WINAPI
Direct3DCreate9On12(
    _In_ UINT SdkVersion,
    _In_reads_opt_(OverrideCount) D3D9ON12_ARGS* Overrides,
    _In_ UINT OverrideCount)
{
    IDirect3D9Ex* Object;

    D9CreateObject(SdkVersion, FALSE, &Object, Overrides, OverrideCount);
    return Object;
}

HRESULT
WINAPI
Direct3DCreate9On12Ex(
    _In_ UINT SdkVersion,
    _In_reads_opt_(OverrideCount) D3D9ON12_ARGS* Overrides,
    _In_ UINT OverrideCount,
    _Outptr_ IDirect3D9Ex** Object)
{
    return D9CreateObject(SdkVersion, TRUE, Object, Overrides, OverrideCount);
}

static
VOID
D9RecordMaximizedWindowedMode(VOID)
{
    CHAR Path[MAX_PATH] = {};
    DWORD Enabled = 1;
    HKEY Key;

    if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Direct3D\\Shims\\MaximizedWindowedMode", 0,
                        nullptr, 0, KEY_ALL_ACCESS, nullptr, &Key, nullptr) != ERROR_SUCCESS)
    {
        return;
    }

    if (GetModuleFileNameA(NULL, Path, _countof(Path)) < _countof(Path))
        RegSetValueExA(Key, Path, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&Enabled), sizeof(Enabled));
    RegCloseKey(Key);
}

static
BOOLEAN
D9SetShimSwitch(
    _Inout_ LONG* Switch,
    _In_ BOOL Enable)
{
    if (*Switch != 0 && (*Switch == 1) == (Enable != FALSE))
        return FALSE;

    *Switch = Enable ? 1 : 2;
    D9State.ShimDecisionsMade = FALSE;
    D9State.ShimDecisionsApplied = FALSE;
    return TRUE;
}

extern "C"
VOID
WINAPI
Direct3D9SetMaximizedWindowedModeShim(
    _In_ BOOL Persist,
    _In_ BOOL Enable)
{
    LONG Previous = D9State.MaximizedWindowedMode;

    if (D9SetShimSwitch(&D9State.MaximizedWindowedMode, Enable) && Enable && Persist)
        D9RecordMaximizedWindowedMode();
    if (Previous != D9State.MaximizedWindowedMode)
        D9Trace(L"maximized windowed mode shim %s", Enable ? L"on" : L"off");
}

extern "C"
VOID
WINAPI
Direct3D9EnableMaximizedWindowedModeShim(
    _In_ BOOL Persist)
{
    Direct3D9SetMaximizedWindowedModeShim(Persist, TRUE);
}

extern "C"
VOID
WINAPI
Direct3D9SetSwapEffectUpgradeShim(
    _In_ BOOL Enable)
{
    if (D9SetShimSwitch(&D9State.SwapEffectUpgrade, Enable))
        D9Trace(L"swap effect upgrade shim %s", Enable ? L"on" : L"off");
}

/* 0 follows the driver, 1 forces the mapping layer, 2 forbids it; other values are ignored */
extern "C"
VOID
WINAPI
Direct3D9Force9on12(
    _In_ UINT Mode)
{
    if (Mode > 2)
        return;
    D9State.Force9On12 = static_cast<LONG>(Mode);
}

extern "C"
VOID
WINAPI
Direct3D9SetVendorIDLieFor9on12(
    _In_ BOOL Enable,
    _In_ DWORD VendorId)
{
    D9State.VendorIdLie = Enable != FALSE;
    D9State.FakeVendorId = VendorId;
}

extern "C"
VOID
WINAPI
Direct3D9ForceHybridEnumeration(
    _In_ UINT Mode)
{
    D9State.HybridEnumeration = Mode;
}

extern "C"
VOID
WINAPI
Direct3D9SetMaximizedWindowHwndOverride(
    _In_ BOOL Enable)
{
    D9State.MaximizedHwndOverride = Enable != FALSE;
}

extern "C"
VOID*
WINAPI
Direct3DShaderValidatorCreate9(VOID)
{
    return D9CreateShaderValidatorObject();
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ VOID* Reserved)
{
    switch (Reason)
    {
    case DLL_PROCESS_ATTACH:
        D9RuntimeAttach(Instance);
        DisableThreadLibraryCalls(Instance);
        break;

    case DLL_PROCESS_DETACH:
        if (Reserved != nullptr)
            break;
        D9RuntimeDetach();
        break;
    }
    return TRUE;
}
