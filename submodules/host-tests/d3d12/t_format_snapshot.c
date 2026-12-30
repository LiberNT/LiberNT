/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A validation uses one set of format answers while a new set is published
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../dll/directx/wine/d3d12/runtime/runtime_private.h"

#include <stdio.h>
#include <strings.h>

#define _stricmp strcasecmp

#define d3d12_format_family RealFormatFamily
#define d3d12_format_get_info RealFormatGetInfo
#include "../../../dll/directx/wine/d3d12/runtime/format.c"
#undef d3d12_format_family
#undef d3d12_format_get_info

#include "../../../dll/directx/wine/d3d12/runtime/runtime.c"
#include "../../../dll/directx/wine/d3d12/runtime/resource.c"
#include "../../../dll/directx/wine/d3d12/runtime/pipeline.c"

static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

static struct d3d12_runtime Runtime;
static struct d3d12_runtime_formats First, Second;
static const struct d3d12_runtime_formats *PendingInFamily, *PendingInInfo;

static void
Publish(const struct d3d12_runtime_formats *Formats)
{
    d3d12_runtime_set_formats(&Runtime, Formats);
}

static void
PublishPending(const struct d3d12_runtime_formats **Pending)
{
    const struct d3d12_runtime_formats *Formats = *Pending;

    *Pending = NULL;
    if (Formats)
        Publish(Formats);
}

DXGI_FORMAT
d3d12_format_family(DXGI_FORMAT Format)
{
    PublishPending(&PendingInFamily);
    return RealFormatFamily(Format);
}

BOOL
d3d12_format_get_info(DXGI_FORMAT Format, struct d3d12_format_info *Info)
{
    PublishPending(&PendingInInfo);
    return RealFormatGetInfo(Format, Info);
}

static HRESULT
CheckFeature(void *Context, D3D12_FEATURE Feature, void *Data, UINT Size)
{
    return E_NOTIMPL;
}

static const struct d3d12_runtime_callbacks Callbacks = { NULL, CheckFeature };

static HRESULT
CheckTexture(const struct d3d12_runtime_formats *Before, const struct d3d12_runtime_formats *During)
{
    D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D };
    HRESULT hr;

    Desc.Width = 64;
    Desc.Height = 64;
    Desc.DepthOrArraySize = 1;
    Desc.MipLevels = 1;
    Desc.Format = DXGI_FORMAT_P016;
    Desc.SampleDesc.Count = 1;
    Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    Publish(Before);
    PendingInFamily = During;
    hr = d3d12_runtime_check_resource_desc(&Runtime, &Desc);
    CHECK(PendingInFamily == NULL);
    PendingInFamily = NULL;
    return hr;
}

static BOOL
CheckLayout(const struct d3d12_runtime_formats *Before, const struct d3d12_runtime_formats *During)
{
    static const D3D12_INPUT_ELEMENT_DESC Elements[] =
    {
        { "A", 0, DXGI_FORMAT_R32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "B", 0, DXGI_FORMAT_R32_UINT, 0, 4, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    const D3D12_INPUT_LAYOUT_DESC Layout = { Elements, ARRAYSIZE(Elements) };
    BOOL Valid;

    Publish(Before);
    PendingInInfo = During;
    Valid = d3d12_runtime_valid_input_layout(&Runtime, &Layout, NULL, TRUE);
    CHECK(PendingInInfo == NULL);
    PendingInInfo = NULL;
    return Valid;
}

int
main(void)
{
    const UINT Texture = D3D12_FORMAT_SUPPORT1_TEXTURE2D, Target = D3D12_FORMAT_SUPPORT1_RENDER_TARGET;
    const UINT Vertex = D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER;
    HRESULT Removed = S_OK;

    d3d12_runtime_init(&Runtime, &Callbacks, NULL, &Removed, 1);

    First.support1[DXGI_FORMAT_P016] = Texture | Target;
    CHECK(CheckTexture(&First, NULL) == S_OK);

    First.support1[DXGI_FORMAT_P016] = Texture;
    Second.support1[DXGI_FORMAT_P016] = Target;
    CHECK(CheckTexture(&First, NULL) == E_INVALIDARG);
    CHECK(CheckTexture(&Second, NULL) == E_INVALIDARG);
    CHECK(CheckTexture(&First, &Second) == E_INVALIDARG);

    First.support1[DXGI_FORMAT_R32_FLOAT] = Vertex;
    First.support1[DXGI_FORMAT_R32_UINT] = Vertex;
    CHECK(CheckLayout(&First, NULL));

    First.support1[DXGI_FORMAT_R32_UINT] = 0;
    Second.support1[DXGI_FORMAT_R32_UINT] = Vertex;
    CHECK(!CheckLayout(&First, NULL));
    CHECK(!CheckLayout(&Second, NULL));
    CHECK(!CheckLayout(&First, &Second));

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
