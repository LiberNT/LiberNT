/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Depth textures with unordered access follow the driver's answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "../../../dll/directx/wine/d3d12/runtime/runtime_private.h"

#include <limits.h>
#include <stdio.h>
#include <strings.h>

#define _stricmp strcasecmp

#include "../../../dll/directx/wine/d3d12/runtime/format.c"
#include "../../../dll/directx/wine/d3d12/runtime/runtime.c"
#include "../../../dll/directx/wine/d3d12/runtime/resource.c"
#include "../../../dll/directx/wine/d3d12/runtime/view.c"
#include "../../../dll/directx/wine/d3d12/native12_depth.h"

static int Checks, Failures;

#define CHECK(Condition, ...) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %d: %s: ", __LINE__, #Condition); printf(__VA_ARGS__); printf("\n"); ++Failures; } } while (0)

static struct d3d12_runtime Runtime;
static struct d3d12_runtime_formats Formats;

static HRESULT
CheckFeature(void *Context, D3D12_FEATURE Feature, void *Data, UINT Size)
{
    return E_NOTIMPL;
}

static const struct d3d12_runtime_callbacks Callbacks = { NULL, CheckFeature };

static D3D12_RESOURCE_DESC
Describe(DXGI_FORMAT Format, UINT Flags)
{
    D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D };

    Desc.Width = Desc.Height = 64;
    Desc.DepthOrArraySize = Desc.MipLevels = Desc.SampleDesc.Count = 1;
    Desc.Format = Format;
    Desc.Flags = Flags;
    return Desc;
}

static HRESULT
Create(D3D12_RESOURCE_DESC Desc)
{
    return d3d12_runtime_check_resource_desc(&Runtime, &Desc);
}

static BOOL
View(DXGI_FORMAT Format, DXGI_FORMAT ViewFormat)
{
    struct d3d12_runtime_resource Resource = {0};
    D3D12_UNORDERED_ACCESS_VIEW_DESC Desc = { ViewFormat, D3D12_UAV_DIMENSION_TEXTURE2D };

    Resource.desc = Describe(Format, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    return d3d12_valid_uav(&Runtime, &Resource, NULL, &Desc);
}

static void
TestAnswers(void)
{
    static const struct { HRESULT Status; UINT Supported, Interleaved; BOOL Depth, Packed; } Answers[] =
    {
        { S_OK, 0, 0, FALSE, FALSE },
        { S_OK, 1, 0, TRUE, FALSE },
        { S_OK, 1, 1, TRUE, TRUE },
        { S_OK, 0, 1, FALSE, FALSE },
        { S_OK, 2, 0, FALSE, FALSE },
        { S_OK, 1, 0xcccccccc, FALSE, FALSE },
        { S_OK, NATIVE12_DEPTH_UNANSWERED, NATIVE12_DEPTH_UNANSWERED, FALSE, FALSE },
        { E_INVALIDARG, 1, 1, FALSE, FALSE },
        { E_FAIL, 1, 0, FALSE, FALSE },
    };

    for (UINT i = 0; i < ARRAYSIZE(Answers); ++i)
    {
        const UINT Answer[2] = { Answers[i].Supported, Answers[i].Interleaved };
        BOOL Depth = 7, Packed = 7;

        Native12DepthAnswer(Answers[i].Status, Answer, &Depth, &Packed);
        CHECK(Depth == Answers[i].Depth && Packed == Answers[i].Packed, "answer %u gives %d %d", i, Depth, Packed);
    }
}

int
main(void)
{
    static const DXGI_FORMAT Allowed[] = { DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D16_UNORM,
            DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_R32G8X24_TYPELESS };
    static const DXGI_FORMAT Views[] = { DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_UINT,
            DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UINT };
    static const UINT Expected[ARRAYSIZE(Allowed)] = { 2, 6, 48, 56, 1, 1 };
    const UINT Both = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    HRESULT Removed = S_OK;

    d3d12_runtime_init(&Runtime, &Callbacks, NULL, &Removed, 1);
    for (UINT i = 0; i < ARRAYSIZE(Formats.support1); ++i)
        Formats.support1[i] = D3D12_FORMAT_SUPPORT1_TEXTURE1D | D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_MIP;
    Formats.support1[DXGI_FORMAT_D32_FLOAT] |= D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL;
    Formats.support1[DXGI_FORMAT_D16_UNORM] |= D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL;
    Formats.support1[DXGI_FORMAT_D24_UNORM_S8_UINT] |= D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL;
    Formats.support1[DXGI_FORMAT_D32_FLOAT_S8X24_UINT] |= D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL;
    Formats.support1[DXGI_FORMAT_R32_FLOAT] |= D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
    Formats.support1[DXGI_FORMAT_R16_UNORM] |= D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW;
    d3d12_runtime_set_formats(&Runtime, &Formats);

    TestAnswers();
    for (UINT Mode = 0; Mode < 3; ++Mode)
    {
        const HRESULT Supported = Mode ? S_OK : E_INVALIDARG;
        D3D12_RESOURCE_DESC Desc;

        Runtime.depth_unordered_access = Mode != 0;
        Runtime.depth_stencil_interleaved = Mode == 2;
        for (UINT i = 0; i < ARRAYSIZE(Allowed); ++i)
        {
            CHECK(Create(Describe(Allowed[i], D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) == S_OK, "format %u", Allowed[i]);
            CHECK(Create(Describe(Allowed[i], Both)) == Supported, "mode %u format %u", Mode, Allowed[i]);
            CHECK(Create(Describe(Allowed[i], Both | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) == Supported, "mode %u format %u", Mode, Allowed[i]);
            CHECK(Create(Describe(Allowed[i], Both | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS)) == E_INVALIDARG, "format %u", Allowed[i]);
            CHECK(Create(Describe(Allowed[i], Both | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) == E_INVALIDARG, "format %u", Allowed[i]);
            Desc = Describe(Allowed[i], Both);
            Desc.SampleDesc.Count = 4;
            CHECK(Create(Desc) == E_INVALIDARG, "format %u", Allowed[i]);
            Desc = Describe(Allowed[i], Both);
            Desc.MipLevels = 3;
            Desc.DepthOrArraySize = 2;
            CHECK(Create(Desc) == Supported, "mode %u format %u", Mode, Allowed[i]);
            for (UINT v = 0; Mode && v < ARRAYSIZE(Views); ++v)
            {
                BOOL Valid = !!(Expected[i] & (1u << v)) && (i < 4 || Mode == 2);
                CHECK(View(Allowed[i], Views[v]) == Valid, "mode %u format %u view %u", Mode, Allowed[i], Views[v]);
            }
        }
        CHECK(Create(Describe(DXGI_FORMAT_D24_UNORM_S8_UINT, Both)) == E_INVALIDARG, "mode %u", Mode);
        CHECK(Create(Describe(DXGI_FORMAT_R24G8_TYPELESS, Both)) == E_INVALIDARG, "mode %u", Mode);
    }
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
