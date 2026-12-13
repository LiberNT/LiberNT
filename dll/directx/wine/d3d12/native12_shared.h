/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runtime data of the resources and heaps Direct3D 12 shares, read by both runtimes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static const UINT native12_shared_object_signature = 0x53323144;

enum Native12SharedType
{
    NATIVE12_SHARED_RESOURCE = 1,
    NATIVE12_SHARED_HEAP = 2,
};

struct Native12SharedObjectData
{
    UINT signature;
    UINT version;
    UINT type;
    UINT d3d11_openable;
    D3D12_HEAP_PROPERTIES heap_properties;
    D3D12_HEAP_FLAGS heap_flags;
    D3D12_RESOURCE_DESC resource;
    UINT64 heap_size;
    UINT64 heap_alignment;
};

static_assert(sizeof(Native12SharedObjectData) == 112, "32-bit and 64-bit processes share this data");

static inline bool Native12ValidSharedObject(const Native12SharedObjectData &data)
{
    return data.signature == native12_shared_object_signature && data.version == 1
            && (data.type == NATIVE12_SHARED_RESOURCE || data.type == NATIVE12_SHARED_HEAP);
}

static inline UINT Native12SharedBindFlags(UINT flags)
{
    UINT bind = 0;
    if (!(flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) bind |= D3D11_BIND_SHADER_RESOURCE;
    if (flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) bind |= D3D11_BIND_RENDER_TARGET;
    if (flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) bind |= D3D11_BIND_DEPTH_STENCIL;
    if (flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) bind |= D3D11_BIND_UNORDERED_ACCESS;
    return bind;
}
