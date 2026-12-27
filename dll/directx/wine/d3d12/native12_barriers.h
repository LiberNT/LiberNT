/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resource states as the sync, access and layout of enhanced barriers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#include <assert.h>

enum Native12BarrierTarget
{
    NATIVE12_BARRIER_TEXTURE,
    NATIVE12_BARRIER_SIMULTANEOUS_TEXTURE,
    NATIVE12_BARRIER_BUFFER,
};

struct Native12BarrierScope
{
    D3D12DDI_BARRIER_SYNC sync;
    D3D12DDI_BARRIER_ACCESS access;
    D3D12DDI_BARRIER_LAYOUT layout;
};

static inline D3D12DDI_BARRIER_LAYOUT Native12StateLayout(UINT states)
{
    const UINT buffer_only = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_INDEX_BUFFER
            | D3D12_RESOURCE_STATE_STREAM_OUT | D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
    const UINT direct_only = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
            | D3D12_RESOURCE_STATE_RESOLVE_SOURCE | D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE;
    const UINT reads = direct_only | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE;

    states &= ~buffer_only;
    switch (states)
    {
        case D3D12_RESOURCE_STATE_COMMON: return D3D12DDI_BARRIER_LAYOUT_COMMON;
        case D3D12_RESOURCE_STATE_RENDER_TARGET: return D3D12DDI_BARRIER_LAYOUT_RENDER_TARGET;
        case D3D12_RESOURCE_STATE_UNORDERED_ACCESS: return D3D12DDI_BARRIER_LAYOUT_UNORDERED_ACCESS;
        case D3D12_RESOURCE_STATE_DEPTH_WRITE: return D3D12DDI_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE;
        case D3D12_RESOURCE_STATE_DEPTH_READ: return D3D12DDI_BARRIER_LAYOUT_DEPTH_STENCIL_READ;
        case D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE: return D3D12DDI_BARRIER_LAYOUT_LEGACY_SHADER_RESOURCE;
        case D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE: return D3D12DDI_BARRIER_LAYOUT_LEGACY_PIXEL_SHADER_RESOURCE;
        case D3D12_RESOURCE_STATE_COPY_DEST: return D3D12DDI_BARRIER_LAYOUT_LEGACY_COPY_DEST;
        case D3D12_RESOURCE_STATE_COPY_SOURCE: return D3D12DDI_BARRIER_LAYOUT_LEGACY_COPY_SOURCE;
        case D3D12_RESOURCE_STATE_RESOLVE_DEST: return D3D12DDI_BARRIER_LAYOUT_RESOLVE_DEST;
        case D3D12_RESOURCE_STATE_RESOLVE_SOURCE: return D3D12DDI_BARRIER_LAYOUT_RESOLVE_SOURCE;
        case D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE: return D3D12DDI_BARRIER_LAYOUT_SHADING_RATE_SOURCE;
        default: break;
    }
    if (states == static_cast<UINT>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_COPY_SOURCE))
        return D3D12DDI_BARRIER_LAYOUT_GENERIC_READ;
    if (states & ~reads) return D3D12DDI_BARRIER_LAYOUT_COMMON;
    if (!(states & ~direct_only)) return D3D12DDI_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ;
    return D3D12DDI_BARRIER_LAYOUT_LEGACY_DIRECT_QUEUE_GENERIC_READ_COMPUTE_QUEUE_ACCESSIBLE;
}

static inline Native12BarrierScope Native12StateScope(UINT states, Native12BarrierTarget target)
{
    static const struct { UINT state, sync, access; bool buffer_only; } parts[] =
    {
        {D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, D3D12DDI_BARRIER_SYNC_ALL_SHADING,
                D3D12DDI_BARRIER_ACCESS_VERTEX_BUFFER | D3D12DDI_BARRIER_ACCESS_CONSTANT_BUFFER, true},
        {D3D12_RESOURCE_STATE_INDEX_BUFFER, D3D12DDI_BARRIER_SYNC_INDEX_INPUT, D3D12DDI_BARRIER_ACCESS_INDEX_BUFFER, true},
        {D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12DDI_BARRIER_SYNC_RENDER_TARGET, D3D12DDI_BARRIER_ACCESS_RENDER_TARGET, false},
        {D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12DDI_BARRIER_SYNC_ALL_SHADING | D3D12DDI_BARRIER_SYNC_CLEAR_UNORDERED_ACCESS_VIEW,
                D3D12DDI_BARRIER_ACCESS_UNORDERED_ACCESS, false},
        {D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12DDI_BARRIER_SYNC_DEPTH_STENCIL, D3D12DDI_BARRIER_ACCESS_DEPTH_STENCIL_WRITE, false},
        {D3D12_RESOURCE_STATE_DEPTH_READ, D3D12DDI_BARRIER_SYNC_DEPTH_STENCIL, D3D12DDI_BARRIER_ACCESS_DEPTH_STENCIL_READ, false},
        {D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                D3D12DDI_BARRIER_SYNC_VERTEX_SHADING | D3D12DDI_BARRIER_SYNC_COMPUTE_SHADING,
                D3D12DDI_BARRIER_ACCESS_SHADER_RESOURCE, false},
        {D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12DDI_BARRIER_SYNC_PIXEL_SHADING,
                D3D12DDI_BARRIER_ACCESS_SHADER_RESOURCE, false},
        {D3D12_RESOURCE_STATE_STREAM_OUT, D3D12DDI_BARRIER_SYNC_VERTEX_SHADING, D3D12DDI_BARRIER_ACCESS_STREAM_OUTPUT, true},
        {D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, D3D12DDI_BARRIER_SYNC_EXECUTE_INDIRECT,
                D3D12DDI_BARRIER_ACCESS_INDIRECT_ARGUMENT, true},
        {D3D12_RESOURCE_STATE_COPY_DEST, D3D12DDI_BARRIER_SYNC_COPY, D3D12DDI_BARRIER_ACCESS_COPY_DEST, false},
        {D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12DDI_BARRIER_SYNC_COPY, D3D12DDI_BARRIER_ACCESS_COPY_SOURCE, false},
        {D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12DDI_BARRIER_SYNC_RESOLVE, D3D12DDI_BARRIER_ACCESS_RESOLVE_DEST, false},
        {D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12DDI_BARRIER_SYNC_RESOLVE, D3D12DDI_BARRIER_ACCESS_RESOLVE_SOURCE, false},
        {D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE, D3D12DDI_BARRIER_SYNC_PIXEL_SHADING,
                D3D12DDI_BARRIER_ACCESS_SHADING_RATE_SOURCE, false},
    };
    UINT sync = 0, access = 0;
    Native12BarrierScope scope;

    for (UINT i = 0; i < ARRAYSIZE(parts); ++i)
    {
        if (!(states & parts[i].state) || (parts[i].buffer_only && target != NATIVE12_BARRIER_BUFFER)) continue;
        sync |= parts[i].sync;
        access |= parts[i].access;
    }
    if ((states & D3D12_RESOURCE_STATE_UNORDERED_ACCESS) && target == NATIVE12_BARRIER_BUFFER)
        sync |= D3D12DDI_BARRIER_SYNC_EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO
                | D3D12DDI_BARRIER_SYNC_BUILD_RAYTRACING_ACCELERATION_STRUCTURE
                | D3D12DDI_BARRIER_SYNC_COPY_RAYTRACING_ACCELERATION_STRUCTURE;
    scope.sync = static_cast<D3D12DDI_BARRIER_SYNC>(sync ? sync : D3D12DDI_BARRIER_SYNC_ALL);
    scope.access = static_cast<D3D12DDI_BARRIER_ACCESS>(access);
    scope.layout = target == NATIVE12_BARRIER_TEXTURE ? Native12StateLayout(states) : D3D12DDI_BARRIER_LAYOUT_COMMON;
    return scope;
}

static inline void Native12GlobalBarrier(UINT sync, UINT access, D3D12DDIARG_BARRIER_0094 *out)
{
    out->Type = D3D12DDI_BARRIER_TYPE_GLOBAL;
    out->GlobalBarrier.SyncBefore = out->GlobalBarrier.SyncAfter = static_cast<D3D12DDI_BARRIER_SYNC>(sync);
    out->GlobalBarrier.AccessBefore = out->GlobalBarrier.AccessAfter = static_cast<D3D12DDI_BARRIER_ACCESS>(access);
}

static inline void Native12ScopedBarrier(Native12BarrierTarget target, D3D12DDI_HRESOURCE resource, UINT subresource,
        const Native12BarrierScope &before, const Native12BarrierScope &after, D3D12DDIARG_BARRIER_0094 *out)
{
    if (target == NATIVE12_BARRIER_BUFFER)
    {
        out->Type = D3D12DDI_BARRIER_TYPE_BUFFER;
        out->BufferBarrier.SyncBefore = before.sync;
        out->BufferBarrier.SyncAfter = after.sync;
        out->BufferBarrier.AccessBefore = before.access;
        out->BufferBarrier.AccessAfter = after.access;
        out->BufferBarrier.hResource = resource;
        return;
    }
    out->Type = D3D12DDI_BARRIER_TYPE_TEXTURE;
    out->TextureBarrier.SyncBefore = before.sync;
    out->TextureBarrier.SyncAfter = after.sync;
    out->TextureBarrier.AccessBefore = before.access;
    out->TextureBarrier.AccessAfter = after.access;
    out->TextureBarrier.LayoutBefore = before.layout;
    out->TextureBarrier.LayoutAfter = after.layout;
    out->TextureBarrier.hResource = resource;
    out->TextureBarrier.Subresources.IndexOrFirstMipLevel = subresource;
}

static inline void Native12EnhancedBarrier(const D3D12_RESOURCE_BARRIER *barrier, Native12BarrierTarget target,
        D3D12DDI_HRESOURCE resource, D3D12DDIARG_BARRIER_0094 *out)
{
    const UINT any_sync = D3D12DDI_BARRIER_SYNC_ALL_SHADING | D3D12DDI_BARRIER_SYNC_CLEAR_UNORDERED_ACCESS_VIEW
            | D3D12DDI_BARRIER_SYNC_EMIT_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO
            | D3D12DDI_BARRIER_SYNC_BUILD_RAYTRACING_ACCELERATION_STRUCTURE
            | D3D12DDI_BARRIER_SYNC_COPY_RAYTRACING_ACCELERATION_STRUCTURE;
    const UINT any_access = D3D12DDI_BARRIER_ACCESS_UNORDERED_ACCESS
            | D3D12DDI_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_READ
            | D3D12DDI_BARRIER_ACCESS_RAYTRACING_ACCELERATION_STRUCTURE_WRITE;
    Native12BarrierScope before, after;

    ZeroMemory(out, sizeof(*out));
    if (barrier->Type == D3D12_RESOURCE_BARRIER_TYPE_ALIASING)
    {
        Native12GlobalBarrier(D3D12DDI_BARRIER_SYNC_ALL, D3D12DDI_BARRIER_ACCESS_COMMON, out);
        return;
    }
    if (barrier->Type == D3D12_RESOURCE_BARRIER_TYPE_UAV)
    {
        if (!resource.pDrvPrivate)
        {
            Native12GlobalBarrier(any_sync, any_access, out);
            return;
        }
        before = Native12StateScope(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, target);
        if (target == NATIVE12_BARRIER_BUFFER) before.access = static_cast<D3D12DDI_BARRIER_ACCESS>(any_access);
        else before.layout = D3D12DDI_BARRIER_LAYOUT_UNORDERED_ACCESS;
        Native12ScopedBarrier(target, resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, before, out);
        return;
    }
    assert(barrier->Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION);
    assert(resource.pDrvPrivate);
    before = Native12StateScope(barrier->Transition.StateBefore, target);
    after = Native12StateScope(barrier->Transition.StateAfter, target);
    if (barrier->Flags & D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY) after.sync = D3D12DDI_BARRIER_SYNC_SPLIT;
    if (barrier->Flags & D3D12_RESOURCE_BARRIER_FLAG_END_ONLY) before.sync = D3D12DDI_BARRIER_SYNC_SPLIT;
    Native12ScopedBarrier(target, resource, barrier->Transition.Subresource, before, after, out);
}
