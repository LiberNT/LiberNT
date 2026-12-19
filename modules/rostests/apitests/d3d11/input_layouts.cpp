/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which vertex input layouts Direct3D 11 creates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ctype.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "../d3d12/input_layouts.h"

C_ASSERT(sizeof(LAYOUT_ELEMENT) == sizeof(D3D11_INPUT_ELEMENT_DESC));

static void CheckLevel(D3D_FEATURE_LEVEL Level, ID3DBlob *const *Shaders)
{
    UINT State = 11, Layouts = 0;
    BOOL Formats[LAYOUT_FORMATS];
    ID3D11Device *Device;
    LAYOUT_CASE Case;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("level %#x: no device, %#lx\n", Level, hr);
        return;
    }
    for (UINT Format = 0; Format < LAYOUT_FORMATS; Format++)
    {
        UINT Support = 0;

        Device->CheckFormatSupport((DXGI_FORMAT)Format, &Support);
        Formats[Format] = !!(Support & D3D11_FORMAT_SUPPORT_IA_VERTEX_BUFFER);
        ok(Formats[Format] == !!LayoutBytes(Format) || LayoutOptional(Format), "level %#x, format %u: support %#x\n", Level, Format, Support);
    }
    for (UINT Number = 0; LayoutNext(Number, &State, &Case); Number++)
    {
        const BOOL Allowed = LayoutAllowed(&Case, FALSE, Formats);
        const D3D11_INPUT_ELEMENT_DESC *Elements = (const D3D11_INPUT_ELEMENT_DESC *)Case.Elements;
        ID3D11InputLayout *Layout = NULL;

        hr = Device->CreateInputLayout(Elements, Case.Count, Shaders[Case.Shader]->GetBufferPointer(), Shaders[Case.Shader]->GetBufferSize(), &Layout);
        LayoutCheck(&Case, Number, hr, Allowed ? S_OK : E_INVALIDARG, "layout");
        ok(!Layout == !Allowed, "case %u: layout %p\n", Number, Layout);
        if (Layout)
            Layout->Release();
        Layouts += Allowed;
        hr = Device->CreateInputLayout(Elements, Case.Count, Shaders[Case.Shader]->GetBufferPointer(), Shaders[Case.Shader]->GetBufferSize(), NULL);
        LayoutCheck(&Case, Number, hr, Allowed ? S_FALSE : E_INVALIDARG, "only checked");
    }
    ok(Layouts > 400, "%u layouts\n", Layouts);
    ok(Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Device->GetDeviceRemovedReason());
    Device->Release();
}

START_TEST(input_layouts)
{
    ID3DBlob *Shaders[LAYOUT_SHADERS];

    for (UINT Index = 0; Index < LAYOUT_SHADERS; Index++)
    {
        const HRESULT hr = D3DCompile(LayoutShaders[Index], strlen(LayoutShaders[Index]), NULL, NULL, NULL, "main", "vs_4_0", 0, 0, &Shaders[Index], NULL);

        ok(hr == S_OK, "shader %u: %#lx\n", Index, hr);
        if (FAILED(hr))
            return;
    }
    CheckLevel(D3D_FEATURE_LEVEL_11_0, Shaders);
    CheckLevel(D3D_FEATURE_LEVEL_10_1, Shaders);
    for (UINT Index = 0; Index < LAYOUT_SHADERS; Index++)
        Shaders[Index]->Release();
}
