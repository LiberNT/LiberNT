/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runtime data of the resources and heaps Direct3D 11 and 12 share, read by both runtimes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/drivers/directx/shared_texture.h>

/* The runtime data of a shared 2D texture, as Direct3D 11 lays it out. */
static const UINT native_shared_texture_signature = LNT_SHARED_TEXTURE_SIGNATURE;

struct NativeSharedTextureData
{
    UINT signature;
    UINT version;
    D3D11_TEXTURE2D_DESC desc;
    D3DKMT_HANDLE keyed_mutex;
    D3DKMT_HANDLE keyed_sync;
};

static_assert(sizeof(NativeSharedTextureData) == 60, "32-bit and 64-bit processes share this data");

struct NativeProjectedTextureData
{
    NativeSharedTextureData texture;
    LUID display;
};

static_assert(offsetof(NativeProjectedTextureData, display) == LNT_SHARED_TEXTURE_SIZE, "Shared texture prefix");
static_assert(sizeof(NativeProjectedTextureData) == LNT_SHARED_TEXTURE_SIZE + sizeof(LUID), "Shared texture owner");

/* The same for a shared buffer, 1D or 3D texture. */
static const UINT native_shared_resource_signature = 0x52313144;

struct NativeSharedResourceData
{
    UINT signature;
    UINT version;
    D3D11_RESOURCE_DIMENSION dimension;
    union
    {
        D3D11_BUFFER_DESC buffer;
        D3D11_TEXTURE1D_DESC texture1d;
        D3D11_TEXTURE3D_DESC texture3d;
    } desc;
    D3DKMT_HANDLE keyed_mutex;
    D3DKMT_HANDLE keyed_sync;
};

static_assert(sizeof(NativeSharedResourceData) == 56, "32-bit and 64-bit processes share this data");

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
