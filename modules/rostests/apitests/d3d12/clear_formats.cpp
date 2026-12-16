/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for clears and copies of every kind of texture format
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"

#define WIDTH 16u
#define HEIGHT 8u

enum clear_kind
{
    CLEAR_TARGET,
    CLEAR_FLOAT,
    CLEAR_UINT,
};

struct clear_case
{
    enum clear_kind kind;
    DXGI_FORMAT format;
    UINT color;
    const char *name;
    UINT bytes;
    const char *expected;
};

static const FLOAT float_colors[][4] =
{
    { 0.25f, -1.0f, 0.75f, 1.5f },
    { 300.75f, -300.75f, 70000.5f, 5000000000.0f },
    { 1e-40f, -1e-40f, 1.1754944e-38f, -1.1754944e-38f },
};
static const UINT uint_colors[][4] =
{
    { 0x11223344, 5, 0x80000006, 0xffffffff },
    { 0x22, 5, 6, 3 },
};

#define CLEAR(kind, format, color, bytes, expected) \
    { CLEAR_##kind, DXGI_FORMAT_##format, color, #kind " " #format " " #color, bytes, expected }

static const struct clear_case cases[] =
{
    CLEAR(TARGET, R8G8B8A8_UNORM, 0, 4, "4000bfff"),
    CLEAR(TARGET, R16G16B16A16_FLOAT, 0, 8, "003400bc003a003e"),
    CLEAR(TARGET, R32_UINT, 0, 4, "00000000"),
    CLEAR(TARGET, R32_UINT, 1, 4, "2c010000"),
    CLEAR(TARGET, R32G32_SINT, 0, 8, "00000000ffffffff"),
    CLEAR(TARGET, R32G32_SINT, 1, 8, "2c010000d4feffff"),
    CLEAR(TARGET, R32G32B32A32_UINT, 1, 16, "2c0100000000000070110100ffffffff"),
    CLEAR(TARGET, R32G32B32A32_SINT, 1, 16, "2c010000d4feffff70110100ffffff7f"),
    CLEAR(TARGET, R16G16B16A16_UINT, 0, 8, "0000000000000100"),
    CLEAR(TARGET, R16G16B16A16_UINT, 1, 8, "2c010000ffffffff"),
    CLEAR(TARGET, R16G16B16A16_SINT, 0, 8, "0000ffff00000100"),
    CLEAR(TARGET, R16G16B16A16_SINT, 1, 8, "2c01d4feff7fff7f"),
    CLEAR(TARGET, R8G8B8A8_UINT, 0, 4, "00000001"),
    CLEAR(TARGET, R8G8B8A8_UINT, 1, 4, "ff00ffff"),
    CLEAR(TARGET, R8G8B8A8_SINT, 0, 4, "00ff0001"),
    CLEAR(TARGET, R8G8B8A8_SINT, 1, 4, "7f807f7f"),
    CLEAR(TARGET, R10G10B10A2_UINT, 0, 4, "00000040"),
    CLEAR(TARGET, R10G10B10A2_UINT, 1, 4, "2c01f0ff"),
    CLEAR(TARGET, R32G32B32A32_FLOAT, 2, 16, "00000000000000800000800000008080"),
    CLEAR(FLOAT, R32G32B32A32_FLOAT, 2, 16, "c2160100c21601800000800000008080"),
    CLEAR(FLOAT, R16G16B16A16_FLOAT, 0, 8, "003400bc003a003e"),
    CLEAR(FLOAT, R32G32B32A32_FLOAT, 0, 16, "0000803e000080bf0000403f0000c03f"),
    CLEAR(FLOAT, R32_FLOAT, 0, 4, "0000803e"),
    CLEAR(FLOAT, R16_FLOAT, 0, 2, "0034"),
    CLEAR(FLOAT, R8G8B8A8_UNORM, 0, 4, "4000bfff"),
    CLEAR(FLOAT, R8G8B8A8_SNORM, 0, 4, "20815f7f"),
    CLEAR(FLOAT, R16G16B16A16_UNORM, 0, 8, "00400000ffbfffff"),
    CLEAR(FLOAT, R16G16_SNORM, 0, 4, "00200180"),
    CLEAR(FLOAT, R10G10B10A2_UNORM, 0, 4, "0001f0ef"),
    CLEAR(FLOAT, R11G11B10_FLOAT, 0, 4, "40030074"),
    CLEAR(FLOAT, R8_UNORM, 0, 1, "40"),
    CLEAR(UINT, R32_UINT, 0, 4, "44332211"),
    CLEAR(UINT, R32G32B32A32_UINT, 0, 16, "443322110500000006000080ffffffff"),
    CLEAR(UINT, R16G16B16A16_UINT, 0, 8, "443305000600ffff"),
    CLEAR(UINT, R16G16B16A16_SINT, 0, 8, "443305000600ffff"),
    CLEAR(UINT, R8G8B8A8_UINT, 0, 4, "440506ff"),
    CLEAR(UINT, R8G8B8A8_SINT, 0, 4, "440506ff"),
    CLEAR(UINT, R8_UINT, 0, 1, "44"),
    CLEAR(UINT, R16_SINT, 0, 2, "4433"),
    CLEAR(UINT, R10G10B10A2_UINT, 0, 4, "441760c0"),
    CLEAR(UINT, R8G8B8A8_UNORM, 0, 4, "440506ff"),
    CLEAR(UINT, R16G16B16A16_FLOAT, 0, 8, "443305000600ffff"),
    CLEAR(UINT, R11G11B10_FLOAT, 0, 4, "442b8001"),
    CLEAR(UINT, R32_UINT, 1, 4, "22000000"),
    CLEAR(UINT, R32G32B32A32_UINT, 1, 16, "22000000050000000600000003000000"),
    CLEAR(UINT, R16G16B16A16_UINT, 1, 8, "2200050006000300"),
    CLEAR(UINT, R16G16B16A16_SINT, 1, 8, "2200050006000300"),
    CLEAR(UINT, R8G8B8A8_UINT, 1, 4, "22050603"),
    CLEAR(UINT, R8G8B8A8_SINT, 1, 4, "22050603"),
    CLEAR(UINT, R8_UINT, 1, 1, "22"),
    CLEAR(UINT, R16_SINT, 1, 2, "2200"),
    CLEAR(UINT, R10G10B10A2_UINT, 1, 4, "221460c0"),
    CLEAR(UINT, R8G8B8A8_UNORM, 1, 4, "22050603"),
    CLEAR(UINT, R16G16B16A16_FLOAT, 1, 8, "2200050006000300"),
    CLEAR(UINT, R11G11B10_FLOAT, 1, 4, "22288001"),
};

static const D3D12_RECT clear_rects[] = { { 1, 2, 5, 4 }, { 9, 3, 99, 6 } };

static BOOL InRects(UINT x, UINT y)
{
    for (UINT i = 0; i < RTL_NUMBER_OF(clear_rects); ++i)
    {
        const D3D12_RECT *rect = &clear_rects[i];

        if (x >= static_cast<UINT>(rect->left) && x < static_cast<UINT>(rect->right)
            && y >= static_cast<UINT>(rect->top) && y < static_cast<UINT>(rect->bottom)) return TRUE;
    }
    return FALSE;
}

static ID3D12Resource *CreateBuffer(ID3D12Device *device, D3D12_HEAP_TYPE type, UINT64 size, D3D12_RESOURCE_FLAGS flags)
{
    D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, type == D3D12_HEAP_TYPE_UPLOAD
        ? D3D12_RESOURCE_STATE_GENERIC_READ : type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST
        : D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "buffer in heap %u: %#lx\n", type, hr);
    return buffer;
}

static ID3D12Resource *CreateTexture(ID3D12Device *device, DXGI_FORMAT format, UINT layers, UINT mips,
    D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *texture = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = WIDTH;
    desc.Height = HEIGHT;
    desc.DepthOrArraySize = static_cast<UINT16>(layers);
    desc.MipLevels = static_cast<UINT16>(mips);
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = flags;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL, __uuidof(ID3D12Resource),
        reinterpret_cast<void **>(&texture));
    ok(hr == S_OK, "texture of format %u: %#lx\n", format, hr);
    return texture;
}

static ID3D12DescriptorHeap *CreateHeap(ID3D12Device *device, D3D12_DESCRIPTOR_HEAP_TYPE type, BOOL visible)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = { type, 4, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
        : D3D12_DESCRIPTOR_HEAP_FLAG_NONE };
    ID3D12DescriptorHeap *heap = NULL;
    HRESULT hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));

    ok(hr == S_OK, "descriptor heap %u: %#lx\n", type, hr);
    return heap;
}

static void CopyOut(struct d3d12_test_context *context, ID3D12Resource *texture, UINT index, ID3D12Resource *buffer,
    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT *footprint)
{
    D3D12_TEXTURE_COPY_LOCATION to = {}, from = {};

    to.pResource = buffer;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = *footprint;
    from.pResource = texture;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = index;
    context->list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
}

static BOOL Execute(struct d3d12_test_context *context, const char *name)
{
    BOOL done = d3d12_test_execute(context, context->list, D3D12_TEST_WAIT);
    HRESULT hr;

    ok(done, "%s: the list did not complete\n", name);
    if (!done) return FALSE;
    ok((hr = context->allocator->Reset()) == S_OK, "%s: allocator Reset %#lx\n", name, hr);
    ok((hr = context->list->Reset(context->allocator, NULL)) == S_OK, "%s: list Reset %#lx\n", name, hr);
    return SUCCEEDED(hr);
}

static void Hex(const BYTE *data, UINT bytes, char *text)
{
    for (UINT i = 0; i < bytes; ++i) sprintf(text + 2 * i, "%02x", data[i]);
}

static void CheckTexels(const BYTE *data, const D3D12_SUBRESOURCE_FOOTPRINT *layout, UINT bytes, const char *inside,
    const char *outside, const char *name)
{
    char text[33];
    UINT wrong = 0;

    Hex(data + 2 * layout->RowPitch + bytes, bytes, text);
    ok(!strcmp(text, inside), "%s: got %s, expected %s\n", name, text, inside);
    for (UINT y = 0; y < layout->Height; ++y)
        for (UINT x = 0; x < layout->Width; ++x)
        {
            char texel[33];

            Hex(data + y * layout->RowPitch + x * bytes, bytes, texel);
            if (strcmp(texel, InRects(x, y) ? text : outside)) ++wrong;
        }
    ok(!wrong, "%s: %u texels differ from the rectangles\n", name, wrong);
}

static BOOL Supported(ID3D12Device *device, const struct clear_case *test)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { test->format };

    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)))) return FALSE;
    return !!(support.Support1 & (test->kind == CLEAR_TARGET ? D3D12_FORMAT_SUPPORT1_RENDER_TARGET
        : D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW));
}

/* A hardware driver chooses what a value outside the range of the format, or raw bits of a packed float, become */
static BOOL InRange(const struct clear_case *test)
{
    return !(test->kind == CLEAR_TARGET && test->color == 1) && !(test->kind == CLEAR_UINT && test->color == 0)
        && !(test->kind == CLEAR_UINT && test->format == DXGI_FORMAT_R11G11B10_FLOAT);
}

static void TestClear(struct d3d12_test_context *context, ID3D12DescriptorHeap *visible, ID3D12DescriptorHeap *hidden,
    const struct clear_case *test)
{
    static const FLOAT zero_color[4] = {};
    static const UINT zero_values[4] = {};
    const BOOL target = test->kind == CLEAR_TARGET;
    const D3D12_RESOURCE_STATES state = target ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const UINT elements = 64;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    ID3D12Resource *texture, *buffer = NULL, *readback = NULL;
    D3D12_RESOURCE_DESC desc;
    UINT64 total;
    BYTE *data;
    char zero[33], text[33];
    HRESULT hr;

    if (!Supported(context->device, test))
    {
        skip("%s is not supported\n", test->name);
        return;
    }
    if (!(texture = CreateTexture(context->device, test->format, 2, 1, target ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET
        : D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, state))) return;
    desc = texture->GetDesc();
    context->device->GetCopyableFootprints(&desc, 1, 1, 0, &footprint, NULL, NULL, &total);
    readback = CreateBuffer(context->device, D3D12_HEAP_TYPE_READBACK, 8192, D3D12_RESOURCE_FLAG_NONE);
    if (!target) buffer = CreateBuffer(context->device, D3D12_HEAP_TYPE_DEFAULT, 1024,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    if (!readback || (!target && !buffer)) goto done;
    if (target)
    {
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12_test_rtv(context, 0);
        D3D12_RENDER_TARGET_VIEW_DESC view = {};

        view.Format = test->format;
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
        view.Texture2DArray.FirstArraySlice = view.Texture2DArray.ArraySize = 1;
        context->device->CreateRenderTargetView(texture, &view, rtv);
        context->list->ClearRenderTargetView(rtv, zero_color, 0, NULL);
        context->list->ClearRenderTargetView(rtv, float_colors[test->color], RTL_NUMBER_OF(clear_rects), clear_rects);
    }
    else
    {
        const UINT step = context->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_UNORDERED_ACCESS_VIEW_DESC views[2] = {};
        ID3D12Resource *resources[2] = { texture, buffer };

        views[0].Format = views[1].Format = test->format;
        views[0].ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
        views[0].Texture2DArray.FirstArraySlice = views[0].Texture2DArray.ArraySize = 1;
        views[1].ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        views[1].Buffer.FirstElement = 1;
        views[1].Buffer.NumElements = elements - 2;
        context->list->SetDescriptorHeaps(1, &visible);
        for (UINT i = 0; i < 2; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE cpu = { hidden->GetCPUDescriptorHandleForHeapStart().ptr + i * step };
            D3D12_CPU_DESCRIPTOR_HANDLE shown = { visible->GetCPUDescriptorHandleForHeapStart().ptr + i * step };
            D3D12_GPU_DESCRIPTOR_HANDLE gpu = { visible->GetGPUDescriptorHandleForHeapStart().ptr + i * step };

            context->device->CreateUnorderedAccessView(resources[i], NULL, &views[i], cpu);
            context->device->CreateUnorderedAccessView(resources[i], NULL, &views[i], shown);
            context->list->ClearUnorderedAccessViewUint(gpu, cpu, resources[i], zero_values, 0, NULL);
            if (test->kind == CLEAR_FLOAT)
                context->list->ClearUnorderedAccessViewFloat(gpu, cpu, resources[i], float_colors[test->color],
                    i ? 0 : RTL_NUMBER_OF(clear_rects), i ? NULL : clear_rects);
            else
                context->list->ClearUnorderedAccessViewUint(gpu, cpu, resources[i], uint_colors[test->color],
                    i ? 0 : RTL_NUMBER_OF(clear_rects), i ? NULL : clear_rects);
        }
        d3d12_test_transition(context->list, buffer, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        context->list->CopyBufferRegion(readback, 4096, buffer, 0, 1024);
    }
    d3d12_test_transition(context->list, texture, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    CopyOut(context, texture, 1, readback, &footprint);
    if (!Execute(context, test->name)) goto done;
    hr = readback->Map(0, NULL, reinterpret_cast<void **>(&data));
    ok(hr == S_OK, "%s: Map %#lx\n", test->name, hr);
    if (FAILED(hr)) goto done;
    memset(zero, '0', sizeof(zero));
    zero[2 * test->bytes] = 0;
    CheckTexels(data, &footprint.Footprint, test->bytes, test->expected, zero, test->name);
    if (!target)
    {
        UINT wrong = 0;

        for (UINT i = 0; i < elements; ++i)
        {
            Hex(data + 4096 + i * test->bytes, test->bytes, text);
            if (strcmp(text, i && i != elements - 1 ? test->expected : zero)) ++wrong;
        }
        ok(!wrong, "%s: %u buffer elements differ from %s\n", test->name, wrong, test->expected);
    }
    readback->Unmap(0, NULL);

done:
    if (buffer) buffer->Release();
    if (readback) readback->Release();
    texture->Release();
}

struct plane_case
{
    DXGI_FORMAT format;
    const char *name;
    UINT planes;
    UINT bytes;
    const char *cleared, *rect, *uploaded;
};

static const struct plane_case plane_cases[] =
{
    { DXGI_FORMAT_D16_UNORM, "D16", 1, 2, "0060", "ffbf", "1122" },
    { DXGI_FORMAT_D32_FLOAT, "D32", 1, 4, "0000c03e", "0000403f", "0000803e" },
    { DXGI_FORMAT_D24_UNORM_S8_UINT, "D24S8", 2, 4, "00006000", "ffffbf00", "11223300" },
    { DXGI_FORMAT_D32_FLOAT_S8X24_UINT, "D32S8", 2, 4, "0000c03e", "0000403f", "0000803e" },
};

static void ReadPlanes(struct d3d12_test_context *context, ID3D12Resource *texture, const struct plane_case *test,
    const char *step, const char *depth_inside, const char *depth_outside, const char *stencil_inside,
    const char *stencil_outside)
{
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprints[2];
    D3D12_RESOURCE_DESC desc = texture->GetDesc();
    ID3D12Resource *readback;
    UINT64 total;
    BYTE *data;
    char name[64];
    HRESULT hr;

    context->device->GetCopyableFootprints(&desc, 0, test->planes, 0, footprints, NULL, NULL, &total);
    if (!(readback = CreateBuffer(context->device, D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_FLAG_NONE))) return;
    for (UINT i = 0; i < test->planes; ++i) CopyOut(context, texture, i, readback, &footprints[i]);
    if (Execute(context, test->name))
    {
        hr = readback->Map(0, NULL, reinterpret_cast<void **>(&data));
        ok(hr == S_OK, "%s: Map %#lx\n", test->name, hr);
        if (SUCCEEDED(hr))
        {
            sprintf(name, "%s %s, depth", test->name, step);
            CheckTexels(data + footprints[0].Offset, &footprints[0].Footprint, test->bytes, depth_inside, depth_outside, name);
            sprintf(name, "%s %s, stencil", test->name, step);
            if (test->planes > 1)
                CheckTexels(data + footprints[1].Offset, &footprints[1].Footprint, 1, stencil_inside, stencil_outside, name);
            readback->Unmap(0, NULL);
        }
    }
    readback->Release();
}

static void UploadPlane(struct d3d12_test_context *context, ID3D12Resource *texture, const struct plane_case *test,
    UINT plane, ID3D12Resource *upload, BOOL whole)
{
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    D3D12_RESOURCE_DESC desc = texture->GetDesc();
    const UINT bytes = plane ? 1 : test->bytes;
    UINT64 total;
    BYTE *data;
    HRESULT hr;

    context->device->GetCopyableFootprints(&desc, plane, 1, 0, &footprint, NULL, NULL, &total);
    hr = upload->Map(0, NULL, reinterpret_cast<void **>(&data));
    ok(hr == S_OK, "%s: Map(upload) %#lx\n", test->name, hr);
    if (FAILED(hr)) return;
    for (UINT y = 0; y < HEIGHT; ++y)
        for (UINT x = 0; x < WIDTH; ++x)
            for (UINT i = 0; i < bytes; ++i)
            {
                UINT value = 0x77;

                if (!plane) sscanf(test->uploaded + 2 * i, "%2x", &value);
                data[y * footprint.Footprint.RowPitch + x * bytes + i] = static_cast<BYTE>(value);
            }
    upload->Unmap(0, NULL);
    d3d12_test_transition(context->list, texture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    for (UINT i = 0; i < (whole ? 1 : RTL_NUMBER_OF(clear_rects)); ++i)
    {
        D3D12_TEXTURE_COPY_LOCATION to = {}, from = {};
        D3D12_BOX box = { static_cast<UINT>(clear_rects[i].left), static_cast<UINT>(clear_rects[i].top), 0,
            min(static_cast<UINT>(clear_rects[i].right), WIDTH), static_cast<UINT>(clear_rects[i].bottom), 1 };

        to.pResource = texture;
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = plane;
        from.pResource = upload;
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = footprint;
        context->list->CopyTextureRegion(&to, whole ? 0 : box.left, whole ? 0 : box.top, 0, &from, whole ? NULL : &box);
    }
    d3d12_test_transition(context->list, texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
}

static void TestPlanes(struct d3d12_test_context *context, const struct plane_case *test)
{
    const D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    const D3D12_CLEAR_FLAGS all = test->planes > 1 ? D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL
        : D3D12_CLEAR_FLAG_DEPTH;
    D3D12_FEATURE_DATA_D3D12_OPTIONS2 options = {};
    D3D12_CPU_DESCRIPTOR_HANDLE dsv, dsv2;
    ID3D12DescriptorHeap *heap = CreateHeap(context->device, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, FALSE);
    ID3D12Resource *texture, *second, *upload;

    texture = CreateTexture(context->device, test->format, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, state);
    second = CreateTexture(context->device, test->format, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, state);
    upload = CreateBuffer(context->device, D3D12_HEAP_TYPE_UPLOAD, 8192, D3D12_RESOURCE_FLAG_NONE);
    if (!heap || !texture || !second || !upload) goto done;
    dsv = heap->GetCPUDescriptorHandleForHeapStart();
    dsv2.ptr = dsv.ptr + context->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    context->device->CreateDepthStencilView(texture, NULL, dsv);
    context->device->CreateDepthStencilView(second, NULL, dsv2);
    context->list->ClearDepthStencilView(dsv, all, 0.375f, 0x5a, 0, NULL);
    context->list->ClearDepthStencilView(dsv, all, 0.75f, 0xc3, RTL_NUMBER_OF(clear_rects), clear_rects);
    context->list->ClearDepthStencilView(dsv2, all, 0.375f, 0x5a, 0, NULL);
    d3d12_test_transition(context->list, texture, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    d3d12_test_transition(context->list, second, state, D3D12_RESOURCE_STATE_COPY_DEST);
    ReadPlanes(context, texture, test, "cleared", test->rect, test->cleared, "c3", "5a");

    for (UINT plane = 0; plane < test->planes; ++plane)
    {
        D3D12_TEXTURE_COPY_LOCATION to = {}, from = {};

        to.pResource = second;
        from.pResource = texture;
        to.Type = from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = from.SubresourceIndex = plane;
        context->list->CopyTextureRegion(&to, 0, 0, 0, &from, NULL);
        d3d12_test_transition(context->list, second, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        ReadPlanes(context, second, test, plane ? "stencil plane copied" : "depth plane copied", test->rect, test->cleared,
            plane ? "c3" : "5a", "5a");
        d3d12_test_transition(context->list, second, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    context->list->CopyResource(second, texture);
    d3d12_test_transition(context->list, second, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    ReadPlanes(context, second, test, "copied whole", test->rect, test->cleared, "c3", "5a");

    if (SUCCEEDED(context->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS2, &options, sizeof(options)))
        && options.ProgrammableSamplePositionsTier != D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED)
    {
        UploadPlane(context, second, test, 0, upload, FALSE);
        ReadPlanes(context, second, test, "depth uploaded", test->uploaded, test->cleared, "c3", "5a");
        if (test->planes > 1)
        {
            UploadPlane(context, second, test, 1, upload, FALSE);
            ReadPlanes(context, second, test, "stencil uploaded", test->uploaded, test->cleared, "77", "5a");
        }
    }
    UploadPlane(context, texture, test, 0, upload, TRUE);
    ReadPlanes(context, texture, test, "depth uploaded whole", test->uploaded, test->uploaded, "c3", "5a");
    if (test->planes > 1)
    {
        UploadPlane(context, texture, test, 1, upload, TRUE);
        ReadPlanes(context, texture, test, "stencil uploaded whole", test->uploaded, test->uploaded, "77", "77");
    }

done:
    if (upload) upload->Release();
    if (second) second->Release();
    if (texture) texture->Release();
    if (heap) heap->Release();
}

static void RunClearFormats(void *)
{
    struct d3d12_test_context context;
    ID3D12DescriptorHeap *visible, *hidden;

    if (!d3d12_test_init(&context)) return;
    visible = CreateHeap(context.device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, TRUE);
    hidden = CreateHeap(context.device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, FALSE);
    if (visible && hidden)
    {
        const BOOL software = d3d12_test_is_software(context.device);

        for (UINT i = 0; i < RTL_NUMBER_OF(cases); ++i)
            if (software || InRange(&cases[i])) TestClear(&context, visible, hidden, &cases[i]);
        for (UINT i = 0; i < RTL_NUMBER_OF(plane_cases); ++i) TestPlanes(&context, &plane_cases[i]);
    }
    if (hidden) hidden->Release();
    if (visible) visible->Release();
    d3d12_test_destroy(&context);
}

START_TEST(clear_formats)
{
    d3d12_test_bounded("clears and copies", RunClearFormats, NULL, D3D12_TEST_BUDGET);
}
