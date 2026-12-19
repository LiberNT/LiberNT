/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which calls make a Direct3D 12 command list fail to close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

struct rules
{
    struct d3d12_test_context context;
    ID3D12GraphicsCommandList4 *list;
    ID3D12Resource *upload, *buffer, *other, *large, *readback;
    ID3D12Resource *color, *color2, *color_uint, *color_bgra, *word, *half, *single_mip, *volume;
    ID3D12Resource *block, *samples, *samples2, *samples_uint, *resolved, *resolved_uint, *depth, *depth2, *unordered;
    ID3D12QueryHeap *occlusion, *timestamps;
    ID3D12CommandSignature *dispatch;
    ID3D12DescriptorHeap *visible, *visible2, *hidden, *samplers;
    ID3D12CommandAllocator *compute_allocator, *copy_allocator, *bundle_allocator;
    ID3D12GraphicsCommandList *bundle, *open_bundle, *failed_bundle;
    ID3D12Device *device;
    BOOL any_pitch, sample_positions;
};

struct rule
{
    const char *name;
    HRESULT expected;
    void (*record)(struct rules *);
    BOOL rules::*capability;
};

static ID3D12Resource *Buffer(struct rules *r, D3D12_HEAP_TYPE type, UINT64 size, D3D12_RESOURCE_FLAGS flags)
{
    D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 },
        D3D12_TEXTURE_LAYOUT_ROW_MAJOR, flags };
    D3D12_RESOURCE_STATES state = type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ
        : type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON;
    ID3D12Resource *resource = NULL;
    HRESULT hr = r->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));

    ok(hr == S_OK, "buffer of type %u: %#lx\n", type, hr);
    return resource;
}

static ID3D12Resource *Texture(struct rules *r, DXGI_FORMAT format, UINT size, UINT16 layers, UINT16 mips, UINT samples,
        D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_DIMENSION dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = { dimension, 0, size, size, layers, mips, format, { samples, 0 },
        D3D12_TEXTURE_LAYOUT_UNKNOWN, flags };
    ID3D12Resource *resource = NULL;
    HRESULT hr = r->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));

    ok(hr == S_OK, "texture of format %u with %u samples: %#lx\n", format, samples, hr);
    return resource;
}

static ID3D12DescriptorHeap *Heap(struct rules *r, D3D12_DESCRIPTOR_HEAP_TYPE type, BOOL visible)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = { type, 4,
        visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE };
    ID3D12DescriptorHeap *heap = NULL;
    HRESULT hr = r->context.device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap),
        reinterpret_cast<void **>(&heap));

    ok(hr == S_OK, "descriptor heap of type %u: %#lx\n", type, hr);
    return heap;
}

static ID3D12QueryHeap *Queries(struct rules *r, D3D12_QUERY_HEAP_TYPE type)
{
    D3D12_QUERY_HEAP_DESC desc = { type, 4 };
    ID3D12QueryHeap *heap = NULL;
    HRESULT hr = r->context.device->CreateQueryHeap(&desc, __uuidof(ID3D12QueryHeap), reinterpret_cast<void **>(&heap));

    ok(hr == S_OK, "query heap of type %u: %#lx\n", type, hr);
    return heap;
}

static D3D12_TEXTURE_COPY_LOCATION Sub(ID3D12Resource *resource, UINT index)
{
    D3D12_TEXTURE_COPY_LOCATION location = {};

    location.pResource = resource;
    location.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    location.SubresourceIndex = index;
    return location;
}

static D3D12_TEXTURE_COPY_LOCATION Placed(ID3D12Resource *resource, UINT64 offset, UINT size, UINT pitch,
        DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM)
{
    D3D12_TEXTURE_COPY_LOCATION location = {};

    location.pResource = resource;
    location.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    location.PlacedFootprint.Offset = offset;
    location.PlacedFootprint.Footprint.Format = format;
    location.PlacedFootprint.Footprint.Width = size;
    location.PlacedFootprint.Footprint.Height = size;
    location.PlacedFootprint.Footprint.Depth = 1;
    location.PlacedFootprint.Footprint.RowPitch = pitch;
    return location;
}

static void Copy(struct rules *r, D3D12_TEXTURE_COPY_LOCATION dst, UINT x, UINT y, D3D12_TEXTURE_COPY_LOCATION src,
        UINT left, UINT top, UINT right, UINT bottom)
{
    D3D12_BOX box = { left, top, 0, right, bottom, 1 };

    r->list->CopyTextureRegion(&dst, x, y, 0, &src, right || left ? &box : NULL);
}

static void Region(struct rules *r, ID3D12Resource *dst, UINT x, UINT y, ID3D12Resource *src, LONG left, LONG top,
        LONG right, LONG bottom, DXGI_FORMAT format, D3D12_RESOLVE_MODE mode)
{
    D3D12_RECT rect = { left, top, right, bottom };

    r->list->ResolveSubresourceRegion(dst, 0, x, y, src, 0, right || left ? &rect : NULL, format, mode);
}

static void Transition(struct rules *r, ID3D12Resource *resource, UINT index, UINT before, UINT after, UINT flags)
{
    D3D12_RESOURCE_BARRIER barrier = {};

    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = static_cast<D3D12_RESOURCE_BARRIER_FLAGS>(flags);
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = index;
    barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(before);
    barrier.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(after);
    r->list->ResourceBarrier(1, &barrier);
}

static void Other(struct rules *r, UINT type, ID3D12Resource *first, ID3D12Resource *second)
{
    D3D12_RESOURCE_BARRIER barrier = {};

    barrier.Type = static_cast<D3D12_RESOURCE_BARRIER_TYPE>(type);
    barrier.Aliasing.pResourceBefore = first;
    barrier.Aliasing.pResourceAfter = second;
    r->list->ResourceBarrier(1, &barrier);
}

static void Heaps(struct rules *r, UINT count, ID3D12DescriptorHeap *first, ID3D12DescriptorHeap *second)
{
    ID3D12DescriptorHeap *heaps[2] = { first, second };

    r->list->SetDescriptorHeaps(count, heaps);
}

#define COLOR_FORMAT DXGI_FORMAT_R8G8B8A8_UNORM
#define UINT_FORMAT DXGI_FORMAT_R8G8B8A8_UINT
#define RULE(text, expected, ...) { text, expected, [](struct rules *r) { __VA_ARGS__; }, NULL }
#define RULE_CAP(text, capability, ...) { text, S_OK, [](struct rules *r) { __VA_ARGS__; }, &rules::capability }

static const struct rule buffer_rules[] =
{
    RULE("copy a buffer range", S_OK, r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 256)),
    RULE("copy no bytes", S_OK, r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 0)),
    RULE("copy no bytes at the end", S_OK, r->list->CopyBufferRegion(r->buffer, 256, r->upload, 256, 0)),
    RULE("copy no bytes past the end", S_OK, r->list->CopyBufferRegion(r->buffer, 260, r->upload, 0, 0)),
    RULE("copy past the source", E_INVALIDARG, r->list->CopyBufferRegion(r->buffer, 0, r->upload, 4, 256)),
    RULE("copy past the destination", E_INVALIDARG, r->list->CopyBufferRegion(r->buffer, 4, r->large, 0, 256)),
    RULE("copy range wraps", E_INVALIDARG, r->list->CopyBufferRegion(r->buffer, ~0ull - 3, r->upload, 0, 8)),
    RULE("copy to NULL", E_INVALIDARG, r->list->CopyBufferRegion(NULL, 0, r->upload, 0, 8)),
    RULE("copy from NULL", E_INVALIDARG, r->list->CopyBufferRegion(r->buffer, 0, NULL, 0, 8)),
    RULE("copy to a texture", E_INVALIDARG, r->list->CopyBufferRegion(r->color, 0, r->upload, 0, 8)),
    RULE("copy from a texture", E_INVALIDARG, r->list->CopyBufferRegion(r->buffer, 0, r->color, 0, 8)),
    RULE("copy to an upload buffer", S_OK, r->list->CopyBufferRegion(r->upload, 0, r->buffer, 0, 8)),
    RULE("copy from a readback buffer", S_OK, r->list->CopyBufferRegion(r->buffer, 0, r->readback, 0, 8)),
    RULE("copy inside a buffer", S_OK, r->list->CopyBufferRegion(r->buffer, 0, r->buffer, 128, 128)),
    RULE("copy onto itself", S_OK, r->list->CopyBufferRegion(r->buffer, 0, r->buffer, 4, 128)),
    RULE("whole buffer", S_OK, r->list->CopyResource(r->buffer, r->upload)),
    RULE("whole buffer, other size", S_OK, r->list->CopyResource(r->large, r->upload)),
    RULE("whole texture", S_OK, r->list->CopyResource(r->color, r->color2)),
    RULE("whole texture, same family", S_OK, r->list->CopyResource(r->color, r->color_uint)),
    RULE("whole texture, other family", S_OK, r->list->CopyResource(r->color, r->color_bgra)),
    RULE("whole texture, other size", S_OK, r->list->CopyResource(r->color, r->half)),
    RULE("whole texture, other mips", S_OK, r->list->CopyResource(r->color, r->single_mip)),
    RULE("whole texture, other samples", S_OK, r->list->CopyResource(r->resolved, r->samples)),
    RULE("whole multisampled texture", S_OK, r->list->CopyResource(r->samples2, r->samples)),
    RULE("whole texture to buffer", S_OK, r->list->CopyResource(r->buffer, r->color)),
    RULE("whole to itself", S_OK, r->list->CopyResource(r->buffer, r->buffer)),
    RULE("whole to NULL", E_INVALIDARG, r->list->CopyResource(NULL, r->buffer)),
    RULE("whole from NULL", E_INVALIDARG, r->list->CopyResource(r->buffer, NULL)),
    RULE("whole to an upload buffer", E_INVALIDARG, r->list->CopyResource(r->upload, r->buffer)),
    RULE("whole from a readback buffer", E_INVALIDARG, r->list->CopyResource(r->buffer, r->readback)),
};

static const struct rule texture_rules[] =
{
    RULE("subresource", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color2, 0), 0, 0, 0, 0)),
    RULE("subresource box", S_OK, Copy(r, Sub(r->color, 0), 4, 4, Sub(r->color2, 0), 0, 0, 12, 12)),
    RULE("smaller mip into larger", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color2, 1), 0, 0, 0, 0)),
    RULE("larger mip into smaller", E_INVALIDARG, Copy(r, Sub(r->color, 1), 0, 0, Sub(r->color2, 0), 0, 0, 0, 0)),
    RULE("box past the source", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color2, 0), 8, 0, 17, 16)),
    RULE("texture past the destination", E_INVALIDARG, Copy(r, Sub(r->color, 0), 8, 0, Sub(r->color2, 0), 0, 0, 9, 8)),
    RULE("empty box", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color2, 0), 4, 4, 4, 8)),
    RULE("reversed box", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color2, 0), 8, 4, 4, 8)),
    RULE("same family", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color_uint, 0), 0, 0, 0, 0)),
    RULE("other family", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color_bgra, 0), 0, 0, 0, 0)),
    RULE("word into color", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->word, 0), 0, 0, 0, 0)),
    RULE("same subresource", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color, 0), 8, 8, 12, 12)),
    RULE("other subresource", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color, 1), 0, 0, 0, 0)),
    RULE("source index past the end", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->color2, 4), 0, 0, 0, 0)),
    RULE("destination index past the end", E_INVALIDARG, Copy(r, Sub(r->color, 4), 0, 0, Sub(r->color2, 0), 0, 0, 0, 0)),
    RULE("multisampled", S_OK, Copy(r, Sub(r->samples2, 0), 0, 0, Sub(r->samples, 0), 0, 0, 0, 0)),
    RULE_CAP("multisampled box", sample_positions, Copy(r, Sub(r->samples2, 0), 0, 0, Sub(r->samples, 0), 0, 0, 8, 8)),
    RULE("multisampled whole box", S_OK, Copy(r, Sub(r->samples2, 0), 0, 0, Sub(r->samples, 0), 0, 0, 16, 16)),
    RULE("multisampled into one sample", E_INVALIDARG, Copy(r, Sub(r->resolved, 0), 0, 0, Sub(r->samples, 0), 0, 0, 0, 0)),
    RULE("depth", S_OK, Copy(r, Sub(r->depth, 0), 0, 0, Sub(r->depth2, 0), 0, 0, 0, 0)),
    RULE_CAP("depth box", sample_positions, Copy(r, Sub(r->depth, 0), 0, 0, Sub(r->depth2, 0), 0, 0, 8, 8)),
    RULE("depth into word", S_OK, Copy(r, Sub(r->word, 0), 0, 0, Sub(r->depth, 0), 0, 0, 0, 0)),
    RULE("block", S_OK, Copy(r, Sub(r->block, 0), 4, 4, Sub(r->block, 1), 0, 0, 4, 4)),
    RULE("block position not aligned", E_INVALIDARG, Copy(r, Sub(r->block, 0), 2, 0, Sub(r->block, 1), 0, 0, 4, 4)),
    RULE("block box not aligned", E_INVALIDARG, Copy(r, Sub(r->block, 0), 0, 0, Sub(r->block, 1), 0, 0, 6, 4)),
    RULE("block footprint into a smaller mip", S_OK, Copy(r, Sub(r->block, 3), 0, 0, Placed(r->large, 0, 4, 256, DXGI_FORMAT_BC1_UNORM), 0, 0, 0, 0)),
    RULE("smaller block mip", S_OK, Copy(r, Sub(r->block, 3), 0, 0, Sub(r->block, 4), 0, 0, 0, 0)),
    RULE("block into four words", S_OK, Copy(r, Sub(r->block, 0), 0, 0, Placed(r->large, 0, 4, 256, DXGI_FORMAT_R32G32_UINT), 0, 0, 0, 0)),
    RULE("too many words into blocks", E_INVALIDARG, Copy(r, Sub(r->block, 0), 4, 0, Placed(r->large, 0, 4, 256, DXGI_FORMAT_R32G32_UINT), 0, 0, 0, 0)),
    RULE("block footprint not aligned", S_OK, Copy(r, Sub(r->block, 0), 0, 0, Placed(r->large, 0, 6, 256, DXGI_FORMAT_BC1_UNORM), 0, 0, 0, 0)),
    RULE("depth from a depth footprint", S_OK, Copy(r, Sub(r->depth, 0), 0, 0, Placed(r->large, 0, 16, 256, DXGI_FORMAT_D32_FLOAT), 0, 0, 0, 0)),
    RULE("depth from a word footprint", S_OK, Copy(r, Sub(r->depth, 0), 0, 0, Placed(r->large, 0, 16, 256, DXGI_FORMAT_R32_FLOAT), 0, 0, 0, 0)),
    RULE("placed without a size", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 0, 256), 0, 0, 0, 0)),
    RULE("placed unknown format", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 8, 256, static_cast<DXGI_FORMAT>(1000)), 0, 0, 0, 0)),
    RULE("unknown copy type", E_INVALIDARG, D3D12_TEXTURE_COPY_LOCATION source = Sub(r->color2, 0);
        source.Type = static_cast<D3D12_TEXTURE_COPY_TYPE>(2); Copy(r, Sub(r->color, 0), 0, 0, source, 0, 0, 0, 0)),
    RULE("volume into slice", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->volume, 0), 0, 0, 8, 8)),
    RULE("whole volume into slice", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->volume, 0), 0, 0, 0, 0)),
    RULE("placed source", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 16, 256), 0, 0, 0, 0)),
    RULE("placed destination", S_OK, Copy(r, Placed(r->large, 0, 16, 256), 0, 0, Sub(r->color, 0), 0, 0, 0, 0)),
    RULE("placed on both sides", S_OK, Copy(r, Placed(r->large, 0, 8, 256), 0, 0, Placed(r->other, 0, 8, 256), 0, 0, 0, 0)),
    RULE_CAP("placed offset not aligned", any_pitch, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 256, 8, 256), 0, 0, 0, 0)),
    RULE_CAP("placed pitch not aligned", any_pitch, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 8, 128), 0, 0, 0, 0)),
    RULE("placed pitch too small", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 128, 256), 0, 0, 8, 8)),
    RULE("placed past the buffer", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->upload, 0, 8, 256), 0, 0, 0, 0)),
    RULE("placed offset past the buffer", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 8192, 8, 256), 0, 0, 0, 0)),
    RULE("placed other family", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 8, 256, DXGI_FORMAT_R32_FLOAT), 0, 0, 0, 0)),
    RULE("placed typeless", S_OK, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 8, 256, DXGI_FORMAT_R8G8B8A8_TYPELESS), 0, 0, 0, 0)),
    RULE("placed without a format", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->large, 0, 8, 256, DXGI_FORMAT_UNKNOWN), 0, 0, 0, 0)),
    RULE("placed in a texture", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->color2, 0, 8, 256), 0, 0, 0, 0)),
    RULE("index in a buffer", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Sub(r->large, 0), 0, 0, 0, 0)),
    RULE("source NULL", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Sub(NULL, 0), 0, 0, 0, 0)),
    RULE("destination NULL", E_INVALIDARG, Copy(r, Sub(NULL, 0), 0, 0, Sub(r->color, 0), 0, 0, 0, 0)),
    RULE("source in readback memory", E_INVALIDARG, Copy(r, Sub(r->color, 0), 0, 0, Placed(r->readback, 0, 1, 256), 0, 0, 0, 0)),
    RULE("destination in upload memory", E_INVALIDARG, Copy(r, Placed(r->upload, 0, 1, 256), 0, 0, Sub(r->color, 0), 0, 0, 1, 1)),
};

static const struct rule resolve_rules[] =
{
    RULE("resolve", S_OK, r->list->ResolveSubresource(r->resolved, 0, r->samples, 0, COLOR_FORMAT)),
    RULE("resolve one sample", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, r->single_mip, 0, COLOR_FORMAT)),
    RULE("resolve into samples", E_INVALIDARG, r->list->ResolveSubresource(r->samples2, 0, r->samples, 0, COLOR_FORMAT)),
    RULE("resolve integers", E_INVALIDARG, r->list->ResolveSubresource(r->resolved_uint, 0, r->samples_uint, 0, UINT_FORMAT)),
    RULE("resolve as the other family", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, r->samples, 0, DXGI_FORMAT_R32_FLOAT)),
    RULE("resolve as integers", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, r->samples, 0, UINT_FORMAT)),
    RULE("resolve typeless", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, r->samples, 0, DXGI_FORMAT_R8G8B8A8_TYPELESS)),
    RULE("resolve without a format", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, r->samples, 0, DXGI_FORMAT_UNKNOWN)),
    RULE("resolve unknown format", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, r->samples, 0, static_cast<DXGI_FORMAT>(1000))),
    RULE("resolve into another size", E_INVALIDARG, r->list->ResolveSubresource(r->half, 0, r->samples, 0, COLOR_FORMAT)),
    RULE("resolve source index", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, r->samples, 1, COLOR_FORMAT)),
    RULE("resolve destination index", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 1, r->samples, 0, COLOR_FORMAT)),
    RULE("resolve to NULL", E_INVALIDARG, r->list->ResolveSubresource(NULL, 0, r->samples, 0, COLOR_FORMAT)),
    RULE("resolve from NULL", E_INVALIDARG, r->list->ResolveSubresource(r->resolved, 0, NULL, 0, COLOR_FORMAT)),
    RULE("resolve into a buffer", E_INVALIDARG, r->list->ResolveSubresource(r->buffer, 0, r->samples, 0, COLOR_FORMAT)),
    RULE("region average", S_OK, Region(r, r->resolved, 0, 0, r->samples, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region average rect", S_OK, Region(r, r->resolved, 4, 4, r->samples, 2, 2, 8, 8, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region minimum", S_OK, Region(r, r->resolved, 0, 0, r->samples, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_MIN)),
    RULE("region maximum", S_OK, Region(r, r->resolved, 0, 0, r->samples, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_MAX)),
    RULE("region average of integers", E_INVALIDARG, Region(r, r->resolved_uint, 0, 0, r->samples_uint, 0, 0, 0, 0, UINT_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region minimum of integers", S_OK, Region(r, r->resolved_uint, 0, 0, r->samples_uint, 0, 0, 0, 0, UINT_FORMAT, D3D12_RESOLVE_MODE_MIN)),
    RULE("region past the destination", E_INVALIDARG, Region(r, r->resolved, 8, 0, r->samples, 0, 0, 9, 8, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region below the destination", E_INVALIDARG, Region(r, r->resolved, 0, 8, r->samples, 0, 0, 8, 9, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("whole region past the destination", E_INVALIDARG, Region(r, r->resolved, 0, 1, r->samples, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region without a width", E_INVALIDARG, Region(r, r->resolved, 0, 0, r->samples, 4, 0, 4, 4, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region without a height", E_INVALIDARG, Region(r, r->resolved, 0, 0, r->samples, 0, 4, 4, 4, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region of one sample", E_INVALIDARG, Region(r, r->resolved, 0, 0, r->single_mip, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region into samples", E_INVALIDARG, Region(r, r->samples2, 0, 0, r->samples, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region as the other family", E_INVALIDARG, Region(r, r->resolved, 0, 0, r->samples, 0, 0, 0, 0, DXGI_FORMAT_R32_FLOAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region typeless", E_INVALIDARG, Region(r, r->resolved, 0, 0, r->samples, 0, 0, 0, 0, DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region decompress into one sample", E_INVALIDARG, Region(r, r->resolved, 0, 0, r->samples, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_DECOMPRESS)),
    RULE("region to NULL", E_INVALIDARG, Region(r, NULL, 0, 0, r->samples, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
    RULE("region from NULL", E_INVALIDARG, Region(r, r->resolved, 0, 0, NULL, 0, 0, 0, 0, COLOR_FORMAT, D3D12_RESOLVE_MODE_AVERAGE)),
};

static const struct rule indirect_rules[] =
{
    RULE("no commands", S_OK, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, NULL, 0)),
    RULE("no commands past the end", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 512, NULL, 0)),
    RULE("too many commands", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 22, r->upload, 0, NULL, 0)),
    RULE("too many commands after the offset", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 1, r->upload, 248, NULL, 0)),
    RULE("argument offset not aligned", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 2, NULL, 0)),
    RULE("arguments in a texture", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->color, 0, NULL, 0)),
    RULE("arguments in readback memory", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->readback, 0, NULL, 0)),
    RULE("count offset without a buffer", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, NULL, 4)),
    RULE("count offset not aligned", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, r->upload, 2)),
    RULE("count past the end", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, r->upload, 256)),
    RULE("count in a texture", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, r->color, 0)),
    RULE("count in readback memory", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, r->readback, 0)),
};

static const struct rule query_rules[] =
{
    RULE("timestamp", S_OK, r->list->EndQuery(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 3)),
    RULE("timestamp index", E_INVALIDARG, r->list->EndQuery(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 4)),
    RULE("timestamp begun", E_INVALIDARG, r->list->BeginQuery(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0)),
    RULE("timestamp as occlusion", E_INVALIDARG, r->list->EndQuery(r->timestamps, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("occlusion", S_OK, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0);
        r->list->EndQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("occlusion index", E_INVALIDARG, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 4)),
    RULE("occlusion as timestamp", E_INVALIDARG, r->list->EndQuery(r->occlusion, D3D12_QUERY_TYPE_TIMESTAMP, 0)),
    RULE("occlusion as statistics", E_INVALIDARG, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0)),
    RULE("occlusion left open", E_FAIL, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("occlusion begun twice", E_FAIL, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0);
        r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0);
        r->list->EndQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("occlusion never begun", E_FAIL, r->list->EndQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("occlusion ended as binary", S_OK, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0);
        r->list->EndQuery(r->occlusion, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 0)),
    RULE("unknown query", E_INVALIDARG, r->list->BeginQuery(r->occlusion, static_cast<D3D12_QUERY_TYPE>(100), 0)),
    RULE("read queries", S_OK, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0, 4, r->buffer, 0)),
    RULE("read no queries", S_OK, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0, 0, r->buffer, 0)),
    RULE("read past the heap", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 1, 4, r->buffer, 0)),
    RULE("read no queries past the heap", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 5, 0, r->buffer, 0)),
    RULE("read past the buffer", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0, 4, r->buffer, 232)),
    RULE("read offset not aligned", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0, 1, r->buffer, 4)),
    RULE("read into a texture", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0, 1, r->color, 0)),
    RULE("read into upload memory", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0, 1, r->upload, 0)),
    RULE("read as another type", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_TIMESTAMP, 0, 1, r->buffer, 0)),
    RULE("read as binary", S_OK, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 0, 1, r->buffer, 0)),
    RULE("predicate", S_OK, r->list->SetPredication(r->buffer, 8, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("predicate offset not aligned", E_INVALIDARG, r->list->SetPredication(r->buffer, 4, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("predicate past the end", E_INVALIDARG, r->list->SetPredication(r->buffer, 256, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("predicate operation", E_INVALIDARG, r->list->SetPredication(r->buffer, 0, static_cast<D3D12_PREDICATION_OP>(2))),
    RULE("predicate in a texture", E_INVALIDARG, r->list->SetPredication(r->color, 0, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("predicate in readback memory", E_INVALIDARG, r->list->SetPredication(r->readback, 0, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("no predicate", S_OK, r->list->SetPredication(NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("no predicate, offset", E_INVALIDARG, r->list->SetPredication(NULL, 8, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("no predicate, operation", E_INVALIDARG, r->list->SetPredication(NULL, 0, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO)),
    RULE("no predicate, unknown operation", E_INVALIDARG, r->list->SetPredication(NULL, 0, static_cast<D3D12_PREDICATION_OP>(2))),
};

static const struct rule state_rules[] =
{
    RULE("transition", S_OK, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("transition of every subresource", S_OK, Transition(r, r->color, ~0u, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("transition index", E_INVALIDARG, Transition(r, r->color, 4, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("transition of NULL", E_INVALIDARG, Transition(r, NULL, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("transition to the same state", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("transition to two write states", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_RENDER_TARGET, 0)),
    RULE("transition to an unknown state", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, 0x40000000, 0)),
    RULE("transition to a state without its flag", E_INVALIDARG, Transition(r, r->color2, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, 0)),
    RULE("transition to depth of a color", E_INVALIDARG, Transition(r, r->color2, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_DEPTH_WRITE, 0)),
    RULE("transition of an upload buffer", E_INVALIDARG, Transition(r, r->upload, 0, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("transition begins", S_OK, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 1)),
    RULE("transition begins and ends", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 3)),
    RULE("transition with an unknown flag", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 4)),
    RULE("transition ends with an unknown state", S_OK, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, 0x40000000, 2)),
    RULE("transition of one sample to resolve source", S_OK, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, 0)),
    RULE_CAP("transition of samples to resolve destination", sample_positions, Transition(r, r->samples, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_DEST, 0)),
    RULE("transition of a buffer to resolve destination", E_INVALIDARG, Transition(r, r->buffer, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_DEST, 0)),
    RULE("transition of a buffer to resolve source", E_INVALIDARG, Transition(r, r->buffer, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, 0)),
    RULE("transition of a buffer to render target", E_INVALIDARG, Transition(r, r->buffer, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET, 0)),
    RULE("transition of a buffer to index buffer", S_OK, Transition(r, r->buffer, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_INDEX_BUFFER, 0)),
    RULE("transition of a buffer to stream output", S_OK, Transition(r, r->buffer, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_STREAM_OUT, 0)),
    RULE("transition of a texture to index buffer", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_INDEX_BUFFER, 0)),
    RULE("transition of a texture to indirect argument", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, 0)),
    RULE("transition of a texture to generic read", S_OK, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_GENERIC_READ, 0)),
    RULE("transition to a read and a write state", E_INVALIDARG, Transition(r, r->depth, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_DEPTH_WRITE, 0)),
    RULE("transition to two read states", S_OK, Transition(r, r->depth, 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, 0)),
    RULE("transition of a readback buffer", E_INVALIDARG, Transition(r, r->readback, 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE, 0)),
    RULE("transition of an upload buffer to common", S_OK, Transition(r, r->upload, 0, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_COMMON, 0)),
    RULE("unordered access", S_OK, Other(r, D3D12_RESOURCE_BARRIER_TYPE_UAV, r->unordered, NULL)),
    RULE("unordered access of all", S_OK, Other(r, D3D12_RESOURCE_BARRIER_TYPE_UAV, NULL, NULL)),
    RULE("unordered access without its flag", E_INVALIDARG, Other(r, D3D12_RESOURCE_BARRIER_TYPE_UAV, r->color2, NULL)),
    RULE("aliasing of all", S_OK, Other(r, D3D12_RESOURCE_BARRIER_TYPE_ALIASING, NULL, NULL)),
    RULE("aliasing of committed resources", E_INVALIDARG, Other(r, D3D12_RESOURCE_BARRIER_TYPE_ALIASING, r->color, r->color2)),
    RULE("unknown barrier", E_INVALIDARG, Other(r, 3, r->color, r->color2)),
    RULE("descriptor heaps", S_OK, Heaps(r, 2, r->visible, r->samplers)),
    RULE("no descriptor heaps", S_OK, Heaps(r, 0, NULL, NULL)),
    RULE("descriptor heaps of one type", E_INVALIDARG, Heaps(r, 2, r->visible, r->visible2)),
    RULE("hidden descriptor heap", E_INVALIDARG, Heaps(r, 1, r->hidden, NULL)),
    RULE("nine render targets", E_FAIL, D3D12_CPU_DESCRIPTOR_HANDLE views[9] = {};
        for (UINT i = 0; i < 9; ++i) views[i] = d3d12_test_rtv(&r->context, 0);
        r->list->OMSetRenderTargets(9, views, FALSE, NULL)),
    RULE("discard", S_OK, r->list->DiscardResource(r->color, NULL)),
    RULE("discard without a target flag", S_OK, r->list->DiscardResource(r->color2, NULL)),
    RULE("discard a range", S_OK, D3D12_DISCARD_REGION region = {}; region.NumSubresources = 4;
        r->list->DiscardResource(r->color, &region)),
    RULE("discard past the end", E_INVALIDARG, D3D12_DISCARD_REGION region = {}; region.FirstSubresource = 3; region.NumSubresources = 2;
        r->list->DiscardResource(r->color, &region)),
    RULE("discard nothing", S_OK, D3D12_DISCARD_REGION region = {}; r->list->DiscardResource(r->color, &region)),
};

static void Pass(struct rules *r, UINT flags, D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE begin = D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE,
        D3D12_RENDER_PASS_ENDING_ACCESS_TYPE end = D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_PRESERVE)
{
    D3D12_RENDER_PASS_RENDER_TARGET_DESC target = {};

    target.cpuDescriptor = d3d12_test_rtv(&r->context, 0);
    target.BeginningAccess.Type = begin;
    target.EndingAccess.Type = end;
    r->list->BeginRenderPass(1, &target, NULL, static_cast<D3D12_RENDER_PASS_FLAGS>(flags));
}

#define SUSPENDING D3D12_RENDER_PASS_FLAG_SUSPENDING_PASS
#define RESUMING D3D12_RENDER_PASS_FLAG_RESUMING_PASS

static const struct rule pass_rules[] =
{
    RULE("pass", S_OK, Pass(r, 0); r->list->EndRenderPass()),
    RULE("pass left open", E_FAIL, Pass(r, 0)),
    RULE("pass in a pass", E_INVALIDARG, Pass(r, 0); Pass(r, 0); r->list->EndRenderPass()),
    RULE("pass never begun", E_INVALIDARG, r->list->EndRenderPass()),
    RULE("pass ended twice", E_INVALIDARG, Pass(r, 0); r->list->EndRenderPass(); r->list->EndRenderPass()),
    RULE("pass, no access at the end only", E_INVALIDARG, Pass(r, 0, D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE,
        D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_NO_ACCESS); r->list->EndRenderPass()),
    RULE("pass, no access at the start only", E_INVALIDARG, Pass(r, 0, D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_NO_ACCESS);
        r->list->EndRenderPass()),
    RULE("pass with nine targets", E_FAIL, D3D12_RENDER_PASS_RENDER_TARGET_DESC targets[9] = {};
        r->list->BeginRenderPass(9, targets, NULL, D3D12_RENDER_PASS_FLAG_NONE); r->list->EndRenderPass()),
    RULE("copy in a pass", E_FAIL, Pass(r, 0); r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 8); r->list->EndRenderPass()),
    RULE("dispatch in a pass", E_FAIL, Pass(r, 0); r->list->Dispatch(1, 1, 1); r->list->EndRenderPass()),
    RULE("clear in a pass", E_FAIL, FLOAT color[4] = {}; Pass(r, 0);
        r->list->ClearRenderTargetView(d3d12_test_rtv(&r->context, 0), color, 0, NULL); r->list->EndRenderPass()),
    RULE("render targets in a pass", E_FAIL, Pass(r, 0); r->list->OMSetRenderTargets(0, NULL, FALSE, NULL); r->list->EndRenderPass()),
    RULE("discard in a pass", E_FAIL, Pass(r, 0); r->list->DiscardResource(r->color, NULL); r->list->EndRenderPass()),
    RULE("barrier in a pass", S_OK, Pass(r, 0); Other(r, D3D12_RESOURCE_BARRIER_TYPE_UAV, r->unordered, NULL); r->list->EndRenderPass()),
    RULE("timestamp in a pass", S_OK, Pass(r, 0); r->list->EndQuery(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0); r->list->EndRenderPass()),
    RULE("read queries in a pass", E_FAIL, Pass(r, 0); r->list->ResolveQueryData(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0, 1, r->buffer, 0);
        r->list->EndRenderPass()),
    RULE("clear state in a pass", E_FAIL, Pass(r, 0); r->list->ClearState(NULL); r->list->EndRenderPass()),
    RULE("suspended pass", S_OK, Pass(r, SUSPENDING); r->list->EndRenderPass()),
    RULE("resumed pass", S_OK, Pass(r, RESUMING); r->list->EndRenderPass()),
    RULE("suspended and resumed pass", S_OK, Pass(r, SUSPENDING); r->list->EndRenderPass(); Pass(r, RESUMING); r->list->EndRenderPass()),
    RULE("suspended pass not resumed", E_INVALIDARG, Pass(r, SUSPENDING); r->list->EndRenderPass(); Pass(r, 0); r->list->EndRenderPass()),
    RULE("copy after a suspended pass", E_FAIL, Pass(r, SUSPENDING); r->list->EndRenderPass();
        r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 8)),
    RULE("barrier after a suspended pass", E_FAIL, Pass(r, SUSPENDING); r->list->EndRenderPass();
        Other(r, D3D12_RESOURCE_BARRIER_TYPE_UAV, r->unordered, NULL)),
    RULE("draw after a suspended pass", E_FAIL, Pass(r, SUSPENDING); r->list->EndRenderPass(); r->list->DrawInstanced(3, 1, 0, 0)),
    RULE("render targets after a suspended pass", S_OK, Pass(r, SUSPENDING); r->list->EndRenderPass();
        r->list->OMSetRenderTargets(0, NULL, FALSE, NULL)),
};

static const struct rule compute_rules[] =
{
    RULE("compute: copy", S_OK, r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 8)),
    RULE("compute: draw", E_FAIL, r->list->DrawInstanced(3, 1, 0, 0)),
    RULE("compute: topology", E_FAIL, r->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST)),
    RULE("compute: viewports", E_FAIL, r->list->RSSetViewports(0, NULL)),
    RULE("compute: graphics root signature", E_FAIL, r->list->SetGraphicsRootSignature(NULL)),
    RULE("compute: compute root signature", S_OK, r->list->SetComputeRootSignature(NULL)),
    RULE("compute: render targets", E_FAIL, r->list->OMSetRenderTargets(0, NULL, FALSE, NULL)),
    RULE("compute: stencil reference", E_FAIL, r->list->OMSetStencilRef(1)),
    RULE("compute: vertex buffers", E_FAIL, r->list->IASetVertexBuffers(0, 0, NULL)),
    RULE("compute: stream output", E_FAIL, r->list->SOSetTargets(0, 0, NULL)),
    RULE("compute: resolve", E_FAIL, r->list->ResolveSubresource(r->resolved, 0, r->samples, 0, COLOR_FORMAT)),
    RULE("compute: discard", S_OK, r->list->DiscardResource(r->unordered, NULL)),
    RULE("compute: predicate", S_OK, r->list->SetPredication(r->buffer, 0, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("compute: begin occlusion", E_FAIL, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("compute: end occlusion", E_INVALIDARG, r->list->EndQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("compute: timestamp", S_OK, r->list->EndQuery(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0)),
    RULE("compute: read timestamps", S_OK, r->list->ResolveQueryData(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0, 1, r->buffer, 0)),
    RULE("compute: read occlusion", E_INVALIDARG, r->list->ResolveQueryData(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0, 1, r->buffer, 0)),
    RULE("compute: transition to copy", S_OK, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("compute: transition to render target", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RENDER_TARGET, 0)),
    RULE("compute: transition to pixel shader", E_INVALIDARG, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, 0)),
    RULE("compute: bundle", E_FAIL, r->list->ExecuteBundle(r->bundle)),
    RULE("compute: descriptor heaps", S_OK, Heaps(r, 1, r->visible, NULL)),
};

static const struct rule copy_rules[] =
{
    RULE("copy list: copy", S_OK, r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 8)),
    RULE("copy list: dispatch", E_FAIL, r->list->Dispatch(1, 1, 1)),
    RULE("copy list: indirect", E_FAIL, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, NULL, 0)),
    RULE("copy list: descriptor heaps", E_FAIL, Heaps(r, 1, r->visible, NULL)),
    RULE("copy list: compute root signature", E_FAIL, r->list->SetComputeRootSignature(NULL)),
    RULE("copy list: discard", E_FAIL, r->list->DiscardResource(r->unordered, NULL)),
    RULE("copy list: predicate", E_FAIL, r->list->SetPredication(NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO)),
    RULE("copy list: clear state", E_FAIL, r->list->ClearState(NULL)),
    RULE("copy list: timestamp", E_INVALIDARG, r->list->EndQuery(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0)),
    RULE("copy list: read timestamps", E_INVALIDARG, r->list->ResolveQueryData(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0, 1, r->buffer, 0)),
    RULE("copy list: transition to copy", S_OK, Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0)),
    RULE("copy list: transition to unordered access", E_INVALIDARG, Transition(r, r->unordered, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, 0)),
};

static const struct rule bundle_rules[] =
{
    RULE("bundle: topology", S_OK, r->list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST)),
    RULE("bundle: blend factor", S_OK, FLOAT factor[4] = {}; r->list->OMSetBlendFactor(factor)),
    RULE("bundle: descriptor heaps", S_OK, Heaps(r, 1, r->visible, NULL)),
    RULE("bundle: viewports", E_FAIL, r->list->RSSetViewports(0, NULL)),
    RULE("bundle: copy", E_FAIL, r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 8)),
    RULE("bundle: begin query", E_FAIL, r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0)),
    RULE("bundle: timestamp", E_FAIL, r->list->EndQuery(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0)),
    RULE("bundle: read queries", E_FAIL, r->list->ResolveQueryData(r->timestamps, D3D12_QUERY_TYPE_TIMESTAMP, 0, 1, r->buffer, 0)),
    RULE("bundle: bundle", E_FAIL, r->list->ExecuteBundle(r->bundle)),
    RULE("bundle: clear state", E_FAIL, r->list->ClearState(NULL)),
    RULE("bundle: indirect", S_OK, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, NULL, 0)),
    RULE("bundle: indirect with a count", E_INVALIDARG, r->list->ExecuteIndirect(r->dispatch, 0, r->upload, 0, r->upload, 0)),
};

static const struct rule execute_rules[] =
{
    RULE("bundle without its heap", E_INVALIDARG, r->list->ExecuteBundle(r->bundle)),
    RULE("bundle with its heap", S_OK, Heaps(r, 1, r->visible, NULL); r->list->ExecuteBundle(r->bundle)),
    RULE("bundle with another heap", E_INVALIDARG, Heaps(r, 1, r->visible2, NULL); r->list->ExecuteBundle(r->bundle)),
    RULE("bundle still open", E_INVALIDARG, Heaps(r, 1, r->visible, NULL); r->list->ExecuteBundle(r->open_bundle)),
    RULE("failed bundle", S_OK, Heaps(r, 1, r->visible, NULL); r->list->ExecuteBundle(r->failed_bundle)),
    RULE("direct list as a bundle", E_INVALIDARG, r->list->ExecuteBundle(r->context.list)),
};

static BOOL NewList(struct rules *r, D3D12_COMMAND_LIST_TYPE type = D3D12_COMMAND_LIST_TYPE_DIRECT)
{
    ID3D12CommandAllocator *allocator = type == D3D12_COMMAND_LIST_TYPE_DIRECT ? r->context.allocator
        : type == D3D12_COMMAND_LIST_TYPE_COMPUTE ? r->compute_allocator
        : type == D3D12_COMMAND_LIST_TYPE_COPY ? r->copy_allocator : r->bundle_allocator;
    HRESULT hr;

    if (r->list) r->list->Release();
    r->list = NULL;
    ok((hr = allocator->Reset()) == S_OK, "allocator Reset: %#lx\n", hr);
    hr = r->context.device->CreateCommandList(0, type, allocator, NULL,
        __uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void **>(&r->list));
    ok(hr == S_OK, "CreateCommandList: %#lx\n", hr);
    return SUCCEEDED(hr);
}

static void Check(struct rules *r, D3D12_COMMAND_LIST_TYPE type, const struct rule *rules, UINT count)
{
    for (UINT i = 0; i < count; ++i)
    {
        HRESULT expected = rules[i].capability && !(r->*rules[i].capability) ? E_INVALIDARG : rules[i].expected, hr;

        if (!NewList(r, type)) return;
        rules[i].record(r);
        hr = r->list->Close();
        ok(hr == expected, "%s: Close %#lx, expected %#lx\n", rules[i].name, hr, expected);
    }
}

static void CheckClosedList(struct rules *r)
{
    HRESULT hr;

    if (!NewList(r)) return;
    ok((hr = r->list->Close()) == S_OK, "Close: %#lx\n", hr);
    r->list->CopyBufferRegion(r->buffer, 0, r->upload, 0, 8);
    r->list->OMSetStencilRef(1);
    Transition(r, r->color, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0);
    ok((hr = r->list->Close()) == E_FAIL, "Close of a closed list: %#lx\n", hr);
    ok((hr = r->list->Reset(r->context.allocator, NULL)) == S_OK, "Reset after calls on a closed list: %#lx\n", hr);
    ok((hr = r->list->Close()) == S_OK, "Close after calls on a closed list: %#lx\n", hr);
    Transition(r, NULL, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST, 0);
    ok((hr = r->list->Reset(r->context.allocator, NULL)) == S_OK, "Reset after a wrong barrier on a closed list: %#lx\n", hr);
    ok((hr = r->list->Close()) == S_OK, "Close after a wrong barrier on a closed list: %#lx\n", hr);
    r->list->CopyBufferRegion(r->buffer, 0, r->upload, 4, 256);
    ok((hr = r->list->Reset(r->context.allocator, NULL)) == E_INVALIDARG, "Reset after a wrong copy on a closed list: %#lx\n", hr);
}

static ID3D12CommandAllocator *Allocator(struct rules *r, D3D12_COMMAND_LIST_TYPE type)
{
    ID3D12CommandAllocator *allocator = NULL;
    HRESULT hr = r->context.device->CreateCommandAllocator(type, __uuidof(ID3D12CommandAllocator),
        reinterpret_cast<void **>(&allocator));

    ok(hr == S_OK, "allocator of type %u: %#lx\n", type, hr);
    return allocator;
}

static ID3D12GraphicsCommandList *Bundle(struct rules *r, BOOL close, HRESULT expected = S_OK)
{
    ID3D12CommandAllocator *allocator = Allocator(r, D3D12_COMMAND_LIST_TYPE_BUNDLE);
    ID3D12GraphicsCommandList *bundle = NULL;
    HRESULT hr;

    if (!allocator) return NULL;
    hr = r->context.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_BUNDLE, allocator, NULL,
        __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&bundle));
    ok(hr == S_OK, "bundle: %#lx\n", hr);
    allocator->Release();
    if (FAILED(hr)) return NULL;
    bundle->SetDescriptorHeaps(1, &r->visible);
    if (FAILED(expected)) bundle->RSSetViewports(0, NULL);
    if (close) ok((hr = bundle->Close()) == expected, "Close of the bundle: %#lx, expected %#lx\n", hr, expected);
    return bundle;
}

static void CheckDeadList(struct rules *r)
{
    ID3D12CommandAllocator *second = NULL;
    HRESULT hr = r->context.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
        __uuidof(ID3D12CommandAllocator), reinterpret_cast<void **>(&second));

    ok(hr == S_OK, "second allocator: %#lx\n", hr);
    if (FAILED(hr)) return;
    if (NewList(r))
    {
        r->list->CopyBufferRegion(r->buffer, 0, r->upload, 4, 256);
        r->list->BeginQuery(r->occlusion, D3D12_QUERY_TYPE_OCCLUSION, 0);
        ok((hr = r->list->Close()) == E_INVALIDARG, "Close reports the first error: %#lx\n", hr);
        ok((hr = r->list->Close()) == E_FAIL, "second Close: %#lx\n", hr);
        ok((hr = r->list->Reset(r->context.allocator, NULL)) == E_INVALIDARG, "Reset of a failed list: %#lx\n", hr);
        ok((hr = r->list->Reset(second, NULL)) == E_INVALIDARG, "Reset on another allocator: %#lx\n", hr);
        ok((hr = r->list->Close()) == E_FAIL, "Close after a refused Reset: %#lx\n", hr);
        ok((hr = r->context.allocator->Reset()) == S_OK, "Reset of the allocator: %#lx\n", hr);
        ok((hr = r->list->Reset(r->context.allocator, NULL)) == E_INVALIDARG, "Reset on a clean allocator: %#lx\n", hr);
    }
    if (NewList(r)) ok((hr = r->list->Close()) == S_OK, "Close of a new list on the allocator: %#lx\n", hr);
    second->Release();
}

static BOOL Init(struct rules *r)
{
    D3D12_INDIRECT_ARGUMENT_DESC argument = { D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH };
    D3D12_COMMAND_SIGNATURE_DESC signature = { sizeof(D3D12_DISPATCH_ARGUMENTS), 1, &argument, 0 };
    const D3D12_RESOURCE_FLAGS target = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, none = D3D12_RESOURCE_FLAG_NONE;
    HRESULT hr;

    if (!d3d12_test_init(&r->context)) return FALSE;
    r->device = r->context.device;
    r->device->AddRef();
    D3D12_FEATURE_DATA_D3D12_OPTIONS2 options2 = {};
    D3D12_FEATURE_DATA_D3D12_OPTIONS13 options13 = {};
    if (SUCCEEDED(r->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS2, &options2, sizeof(options2))))
        r->sample_positions = options2.ProgrammableSamplePositionsTier != D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED;
    if (SUCCEEDED(r->device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS13, &options13, sizeof(options13))))
        r->any_pitch = options13.UnrestrictedBufferTextureCopyPitchSupported;
    ok(r->context.list->Close() == S_OK, "Close(initial list)\n");
    hr = r->context.list->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void **>(&r->list));
    ok(hr == S_OK, "ID3D12GraphicsCommandList4: %#lx\n", hr);
    hr = r->context.device->CreateCommandSignature(&signature, NULL, __uuidof(ID3D12CommandSignature),
        reinterpret_cast<void **>(&r->dispatch));
    ok(hr == S_OK, "command signature: %#lx\n", hr);
    r->upload = Buffer(r, D3D12_HEAP_TYPE_UPLOAD, 256, none);
    r->buffer = Buffer(r, D3D12_HEAP_TYPE_DEFAULT, 256, none);
    r->other = Buffer(r, D3D12_HEAP_TYPE_DEFAULT, 4096, none);
    r->large = Buffer(r, D3D12_HEAP_TYPE_DEFAULT, 4096, none);
    r->readback = Buffer(r, D3D12_HEAP_TYPE_READBACK, 256, none);
    r->unordered = Buffer(r, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    r->color = Texture(r, COLOR_FORMAT, 16, 2, 2, 1, target);
    r->color2 = Texture(r, COLOR_FORMAT, 16, 2, 2, 1, none);
    r->color_uint = Texture(r, UINT_FORMAT, 16, 2, 2, 1, none);
    r->color_bgra = Texture(r, DXGI_FORMAT_B8G8R8A8_UNORM, 16, 2, 2, 1, none);
    r->word = Texture(r, DXGI_FORMAT_R32_FLOAT, 16, 1, 1, 1, none);
    r->half = Texture(r, COLOR_FORMAT, 8, 2, 2, 1, target);
    r->single_mip = Texture(r, COLOR_FORMAT, 16, 1, 1, 1, target);
    r->volume = Texture(r, COLOR_FORMAT, 16, 4, 1, 1, none, D3D12_RESOURCE_DIMENSION_TEXTURE3D);
    r->block = Texture(r, DXGI_FORMAT_BC1_UNORM, 16, 1, 5, 1, none);
    r->samples = Texture(r, COLOR_FORMAT, 16, 1, 1, 4, target);
    r->samples2 = Texture(r, COLOR_FORMAT, 16, 1, 1, 4, target);
    r->samples_uint = Texture(r, UINT_FORMAT, 16, 1, 1, 4, target);
    r->resolved = Texture(r, COLOR_FORMAT, 16, 1, 1, 1, target);
    r->resolved_uint = Texture(r, UINT_FORMAT, 16, 1, 1, 1, target);
    r->depth = Texture(r, DXGI_FORMAT_D32_FLOAT, 16, 1, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
    r->depth2 = Texture(r, DXGI_FORMAT_D32_FLOAT, 16, 1, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
    r->occlusion = Queries(r, D3D12_QUERY_HEAP_TYPE_OCCLUSION);
    r->timestamps = Queries(r, D3D12_QUERY_HEAP_TYPE_TIMESTAMP);
    r->visible = Heap(r, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, TRUE);
    r->visible2 = Heap(r, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, TRUE);
    r->hidden = Heap(r, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, FALSE);
    r->samplers = Heap(r, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, TRUE);
    if (r->color) r->context.device->CreateRenderTargetView(r->color, NULL, d3d12_test_rtv(&r->context, 0));
    r->compute_allocator = Allocator(r, D3D12_COMMAND_LIST_TYPE_COMPUTE);
    r->copy_allocator = Allocator(r, D3D12_COMMAND_LIST_TYPE_COPY);
    r->bundle_allocator = Allocator(r, D3D12_COMMAND_LIST_TYPE_BUNDLE);
    if (r->visible)
    {
        r->bundle = Bundle(r, TRUE);
        r->open_bundle = Bundle(r, FALSE);
        r->failed_bundle = Bundle(r, TRUE, E_FAIL);
    }
    for (IUnknown **object = reinterpret_cast<IUnknown **>(&r->list); object <= reinterpret_cast<IUnknown **>(&r->device); ++object)
        if (!*object) return FALSE;
    return TRUE;
}

static void CheckIndirectReset(struct rules *r)
{
    static const char source[] =
        "cbuffer values : register(b0) { uint4 v; }\n"
        "cbuffer target : register(b1) { uint slot; }\n"
        "RWByteAddressBuffer result : register(u0);\n"
        "[numthreads(1, 1, 1)] void main() { result.Store4(slot * 16, v); }\n";
    static const UINT first[4] = { 1, 2, 3, 4 }, commands[7] = { 9, 8, 7, 6, 1, 1, 1 };
    static const UINT expected[12] = { 1, 2, 3, 4, 9, 8, 7, 6, 0, 0, 0, 0 };
    D3D12_ROOT_PARAMETER parameters[3] = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = { RTL_NUMBER_OF(parameters), parameters };
    D3D12_INDIRECT_ARGUMENT_DESC arguments[2] = {};
    D3D12_COMMAND_SIGNATURE_DESC signature_desc = { sizeof(commands), RTL_NUMBER_OF(arguments), arguments };
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {};
    ID3DBlob *code = NULL, *blob = NULL;
    ID3D12RootSignature *root = NULL;
    ID3D12CommandSignature *signature = NULL;
    ID3D12PipelineState *pipeline = NULL;
    void *data;
    HRESULT hr;

    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants.Num32BitValues = 4;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[2].Constants.ShaderRegister = 1;
    parameters[2].Constants.Num32BitValues = 1;
    arguments[0].Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT;
    arguments[0].Constant.RootParameterIndex = 1;
    arguments[0].Constant.Num32BitValuesToSet = 4;
    arguments[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    hr = D3DCompile(source, sizeof(source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &code, NULL);
    ok(hr == S_OK, "compute shader: %#lx\n", hr);
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (code && blob)
    {
        hr = r->device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&root));
        ok(hr == S_OK, "root signature: %#lx\n", hr);
        pipeline_desc.pRootSignature = root;
        pipeline_desc.CS.pShaderBytecode = code->GetBufferPointer();
        pipeline_desc.CS.BytecodeLength = code->GetBufferSize();
        hr = r->device->CreateComputePipelineState(&pipeline_desc, __uuidof(ID3D12PipelineState),
            reinterpret_cast<void **>(&pipeline));
        ok(hr == S_OK, "compute pipeline: %#lx\n", hr);
        hr = r->device->CreateCommandSignature(&signature_desc, root, __uuidof(ID3D12CommandSignature),
            reinterpret_cast<void **>(&signature));
        ok(hr == S_OK, "signature with constants: %#lx\n", hr);
    }
    hr = r->upload->Map(0, NULL, &data);
    ok(hr == S_OK, "Map(upload): %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        memcpy(data, commands, sizeof(commands));
        r->upload->Unmap(0, NULL);
    }
    if (pipeline && signature && NewList(r))
    {
        r->list->SetComputeRootSignature(root);
        r->list->SetPipelineState(pipeline);
        r->list->SetComputeRootUnorderedAccessView(0, r->unordered->GetGPUVirtualAddress());
        r->list->SetComputeRoot32BitConstants(1, 4, first, 0);
        r->list->SetComputeRoot32BitConstant(2, 0, 0);
        r->list->Dispatch(1, 1, 1);
        r->list->SetComputeRoot32BitConstant(2, 1, 0);
        r->list->ExecuteIndirect(signature, 1, r->upload, 0, NULL, 0);
        r->list->SetComputeRoot32BitConstant(2, 2, 0);
        r->list->Dispatch(1, 1, 1);
        Transition(r, r->unordered, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE, 0);
        r->list->CopyBufferRegion(r->readback, 0, r->unordered, 0, sizeof(expected));
        ok(d3d12_test_execute(&r->context, r->list, D3D12_TEST_WAIT), "indirect constants did not complete\n");
        hr = r->readback->Map(0, NULL, &data);
        ok(hr == S_OK, "Map(readback): %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            for (UINT i = 0; i < RTL_NUMBER_OF(expected); ++i)
                ok(static_cast<UINT *>(data)[i] == expected[i], "indirect constants, word %u: %u, expected %u\n", i,
                    static_cast<UINT *>(data)[i], expected[i]);
            r->readback->Unmap(0, NULL);
        }
    }
    if (signature) signature->Release();
    if (pipeline) pipeline->Release();
    if (root) root->Release();
    if (blob) blob->Release();
    if (code) code->Release();
}

enum execution
{
    EXECUTE_CLOSED, EXECUTE_FAILED, EXECUTE_OPEN, EXECUTE_BUNDLE, EXECUTE_COMPUTE, EXECUTE_SUSPENDED, EXECUTE_RESUMED,
    EXECUTE_SUSPENDED_RESUMED, EXECUTE_SUSPENDED_OTHER,
};

static void CheckExecute(enum execution kind, const char *name, HRESULT expected)
{
    const D3D12_COMMAND_LIST_TYPE type = kind == EXECUTE_BUNDLE ? D3D12_COMMAND_LIST_TYPE_BUNDLE
        : kind == EXECUTE_COMPUTE ? D3D12_COMMAND_LIST_TYPE_COMPUTE : D3D12_COMMAND_LIST_TYPE_DIRECT;
    struct rules r = {};
    ID3D12CommandAllocator *allocators[2] = {};
    ID3D12GraphicsCommandList4 *lists[2] = {};
    ID3D12Resource *target = NULL;
    BOOL ready = TRUE;
    UINT count = kind == EXECUTE_SUSPENDED_RESUMED || kind == EXECUTE_SUSPENDED_OTHER ? 2 : 1;
    HRESULT hr;

    if (!d3d12_test_init(&r.context)) return;
    ok((hr = r.context.list->Close()) == S_OK, "%s: Close(initial list) %#lx\n", name, hr);
    if ((target = d3d12_test_create_target(r.context.device, COLOR_FORMAT)))
        r.context.device->CreateRenderTargetView(target, NULL, d3d12_test_rtv(&r.context, 0));
    for (UINT i = 0; i < count; ++i)
    {
        if ((allocators[i] = Allocator(&r, type)))
        {
            hr = r.context.device->CreateCommandList(0, type, allocators[i], NULL, __uuidof(ID3D12GraphicsCommandList4),
                reinterpret_cast<void **>(&lists[i]));
            ok(hr == S_OK, "%s: list %u: %#lx\n", name, i, hr);
        }
        if (!lists[i]) ready = FALSE;
    }
    if (ready && target)
    {
        ID3D12CommandList *execute[2] = { lists[0], lists[1] };

        for (UINT i = 0; i < count; ++i)
        {
            r.list = lists[i];
            if (kind == EXECUTE_FAILED) r.list->ResolveSubresource(NULL, 0, NULL, 0, COLOR_FORMAT);
            if (kind == EXECUTE_SUSPENDED || (count == 2 && !i))
            {
                Pass(&r, SUSPENDING);
                r.list->EndRenderPass();
            }
            if (kind == EXECUTE_RESUMED || (kind == EXECUTE_SUSPENDED_RESUMED && i))
            {
                Pass(&r, RESUMING);
                r.list->EndRenderPass();
            }
            if (kind == EXECUTE_OPEN) continue;
            hr = r.list->Close();
            ok(hr == (kind == EXECUTE_FAILED ? E_INVALIDARG : S_OK), "%s: Close %u: %#lx\n", name, i, hr);
        }
        r.context.queue->ExecuteCommandLists(count, execute);
        hr = r.context.device->GetDeviceRemovedReason();
        ok(hr == expected, "%s: removed reason %#lx, expected %#lx\n", name, hr, expected);
        if (SUCCEEDED(hr))
            ok(d3d12_test_wait_queue(r.context.device, r.context.queue, D3D12_TEST_WAIT), "%s: the queue did not finish\n", name);
    }
    for (UINT i = 0; i < count; ++i)
    {
        if (lists[i]) lists[i]->Release();
        if (allocators[i]) allocators[i]->Release();
    }
    if (target) target->Release();
    d3d12_test_destroy(&r.context);
}

static void RunExecute(void *)
{
    CheckExecute(EXECUTE_CLOSED, "closed list", S_OK);
    CheckExecute(EXECUTE_FAILED, "failed list", DXGI_ERROR_INVALID_CALL);
    CheckExecute(EXECUTE_OPEN, "open list", DXGI_ERROR_INVALID_CALL);
    CheckExecute(EXECUTE_BUNDLE, "bundle on a queue", DXGI_ERROR_INVALID_CALL);
    CheckExecute(EXECUTE_COMPUTE, "compute list on a direct queue", DXGI_ERROR_INVALID_CALL);
    CheckExecute(EXECUTE_SUSPENDED, "suspended pass alone", DXGI_ERROR_INVALID_CALL);
    CheckExecute(EXECUTE_RESUMED, "resumed pass alone", DXGI_ERROR_INVALID_CALL);
    CheckExecute(EXECUTE_SUSPENDED_RESUMED, "suspended and resumed pass", S_OK);
    CheckExecute(EXECUTE_SUSPENDED_OTHER, "suspended pass, other list", DXGI_ERROR_INVALID_CALL);
    CheckExecute(EXECUTE_CLOSED, "closed list on a new device", S_OK);
}

static void RunRules(void *)
{
    struct rules r = {};

    if (Init(&r))
    {
        CheckDeadList(&r);
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, buffer_rules, RTL_NUMBER_OF(buffer_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, texture_rules, RTL_NUMBER_OF(texture_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, resolve_rules, RTL_NUMBER_OF(resolve_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, indirect_rules, RTL_NUMBER_OF(indirect_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, query_rules, RTL_NUMBER_OF(query_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, state_rules, RTL_NUMBER_OF(state_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, execute_rules, RTL_NUMBER_OF(execute_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_DIRECT, pass_rules, RTL_NUMBER_OF(pass_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_COMPUTE, compute_rules, RTL_NUMBER_OF(compute_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_COPY, copy_rules, RTL_NUMBER_OF(copy_rules));
        Check(&r, D3D12_COMMAND_LIST_TYPE_BUNDLE, bundle_rules, RTL_NUMBER_OF(bundle_rules));
        CheckClosedList(&r);
        CheckIndirectReset(&r);
    }
    for (IUnknown **object = reinterpret_cast<IUnknown **>(&r.list); object <= reinterpret_cast<IUnknown **>(&r.device); ++object)
        if (*object) (*object)->Release();
    if (r.context.device) d3d12_test_destroy(&r.context);
}

START_TEST(list_rules)
{
    d3d12_test_bounded("list rules", RunRules, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("list execution", RunExecute, NULL, D3D12_TEST_BUDGET);
}
