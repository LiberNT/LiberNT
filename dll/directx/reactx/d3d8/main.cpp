/*
 * PROJECT:     LiberNT ReactX Direct3D 8
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exported entry points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d8.hpp"

extern const WCHAR RxTraceModule[] = L"d3d8";

extern "C"
IDirect3D8*
WINAPI
Direct3DCreate8(
    _In_ UINT SdkVersion)
{
    d3d9::IDirect3D9* Core;
    D8Interface* Object;

    UNREFERENCED_PARAMETER(SdkVersion);

    Core = static_cast<d3d9::IDirect3D9*>(D8CreateCoreObject());
    if (Core == nullptr)
    {
        D8Trace(L"Direct3DCreate8: the core object could not be made");
        return nullptr;
    }

    Object = new (std::nothrow) D8Interface(Core);
    Core->Release();
    return Object;
}

static
VOID
D8ReturnValidation(
    _Outptr_opt_ char** Errors,
    _In_ BOOL ReturnErrors,
    _In_ HRESULT Result)
{
    static const char Failure[] = "Shader validation failed.\n";
    SIZE_T Size = (FAILED(Result) && ReturnErrors) ? sizeof(Failure) : 1;
    char* Text;

    if (Errors == nullptr)
        return;
    Text = static_cast<char*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size));
    if (Text != nullptr && Size > 1)
        CopyMemory(Text, Failure, Size);
    *Errors = Text;
}

static
HRESULT
D8CheckVertexShader(
    _In_opt_ const DWORD* Function,
    _In_opt_ const DWORD* Declaration,
    _In_opt_ const D3DCAPS8* Caps)
{
    D8Declaration Parsed;
    DWORD Inputs;
    UINT ConstantEnd;
    HRESULT hr;

    if (Function == nullptr)
        return E_FAIL;
    if (Function[0] != D3DVS_VERSION(1, 0) && Function[0] != D3DVS_VERSION(1, 1))
        return E_FAIL;
    if (Caps != nullptr && Function[0] > Caps->VertexShaderVersion)
        return E_FAIL;
    if (D8ShaderLength(Function) == 0 || !D8ShaderRegistersRead(Function, &Inputs, &ConstantEnd))
        return E_FAIL;
    if (Caps != nullptr && ConstantEnd > Caps->MaxVertexShaderConst)
        return E_FAIL;
    if (Declaration != nullptr)
    {
        hr = D8ParseDeclaration(Declaration, &Parsed);
        delete[] Parsed.Constants;
        if (FAILED(hr) || (Inputs & ~Parsed.Registers) != 0)
            return E_FAIL;
    }
    return S_OK;
}

static
HRESULT
D8CheckPixelShader(
    _In_ const DWORD* Function,
    _In_opt_ const D3DCAPS8* Caps)
{
    if (Function[0] < D3DPS_VERSION(1, 0) || Function[0] > D3DPS_VERSION(1, 4))
        return E_FAIL;
    if (Caps != nullptr && Function[0] > Caps->PixelShaderVersion)
        return E_FAIL;
    return D8ShaderLength(Function) != 0 ? S_OK : E_FAIL;
}

extern "C"
HRESULT
WINAPI
ValidateVertexShader(
    _In_opt_ const DWORD* Function,
    _In_opt_ const DWORD* Declaration,
    _In_opt_ const D3DCAPS8* Caps,
    _In_ BOOL ReturnErrors,
    _Outptr_opt_ char** Errors)
{
    HRESULT hr;

    hr = D8CheckVertexShader(Function, Declaration, Caps);
    D8ReturnValidation(Errors, ReturnErrors, hr);
    return hr;
}

/* A missing function is refused before the error string is touched */
extern "C"
HRESULT
WINAPI
ValidatePixelShader(
    _In_opt_ const DWORD* Function,
    _In_opt_ const D3DCAPS8* Caps,
    _In_ BOOL ReturnErrors,
    _Outptr_opt_ char** Errors)
{
    HRESULT hr;

    if (Function == nullptr)
        return E_FAIL;
    hr = D8CheckPixelShader(Function, Caps);
    D8ReturnValidation(Errors, ReturnErrors, hr);
    return hr;
}

extern "C"
VOID
WINAPI
DebugSetMute(VOID)
{
}

/* TODO: report the software rasterizer information D3D8GetSWInfo gives */
extern "C"
VOID*
WINAPI
D3D8GetSWInfo(VOID)
{
    return nullptr;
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
        D8CoreAttach(Instance);
        DisableThreadLibraryCalls(Instance);
        break;

    case DLL_PROCESS_DETACH:
        if (Reserved != nullptr)
            break;
        D8CoreDetach();
        break;
    }
    return TRUE;
}
