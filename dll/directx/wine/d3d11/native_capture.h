/*
 * PROJECT:     LiberNT Direct3D runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a presented full-screen surface only on a duplication request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../dxgi/scanout.h"

class NativeCapture
{
    NativeDevice *device = NULL;
    NativeTexture2D *current = NULL;
    NativeTexture2D *staging = NULL;
    LONG64 *generation = NULL;
    LONG64 id = 0;
    HANDLE control = NULL;
    HANDLE request = NULL;
    HANDLE wait = NULL;
    HANDLE section = NULL;
    DXGI_SCANOUT_FRAME *frame = NULL;
    LARGE_INTEGER time = {};
    UINT number = 0;
    bool masked = false;

    bool Read(D3D11_MAPPED_SUBRESOURCE *mapped)
    {
        if (!staging)
        {
            D3D11_TEXTURE2D_DESC desc = current->desc;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = desc.MiscFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ID3D11Texture2D *created = NULL;
            if (FAILED(device->CreateTexture(&desc, NULL, &created, false))) return false;
            staging = static_cast<NativeTexture2D *>(created);
            staging->Retain();
            created->Release();
        }
        assert(staging->desc.Width == current->desc.Width);
        assert(staging->desc.Height == current->desc.Height);
        device->context->CopyResource(staging, current);
        return SUCCEEDED(device->operation_error) && SUCCEEDED(device->context->Map(staging, 0, D3D11_MAP_READ, 0, mapped));
    }

    void Copy()
    {
        if (!current || frame->number == number) return;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (!masked && !Read(&mapped)) return;
        UINT width = current->desc.Width, height = current->desc.Height;
        if (!masked && (!mapped.pData || mapped.RowPitch < width * sizeof(DWORD)))
        {
            device->context->Unmap(staging, 0);
            return;
        }
        DWORD *pixels = reinterpret_cast<DWORD *>(frame + 1);
        InterlockedIncrement(&frame->version);
        for (UINT y = 0; y < height; ++y)
        {
            const DWORD *row = masked ? NULL : reinterpret_cast<const DWORD *>(static_cast<const BYTE *>(mapped.pData) + (SIZE_T)y * mapped.RowPitch);
            for (UINT x = 0; x < width; ++x)
                *pixels++ = 0xff000000 | (masked ? 0 : row[x]);
        }
        frame->time = time;
        frame->number = number;
        frame->masked = masked;
        InterlockedIncrement(&frame->version);
        if (!masked) device->context->Unmap(staging, 0);
    }

    static VOID CALLBACK Requested(void *context, BOOLEAN)
    {
        NativeCapture *capture = static_cast<NativeCapture *>(context);
        NativeDevice *device = capture->device;
        /* LeaveExclusive drains this wait while holding the device lock. */
        if (!TryEnterCriticalSection(&device->lock)) return;
        HRESULT saved = device->operation_error;
        device->BeginCall();
        capture->Copy();
        device->operation_error = saved;
        LeaveCriticalSection(&device->lock);
    }

public:
    void Start(NativeDevice *owner, LUID adapter, UINT source, UINT width, UINT height, UINT flags)
    {
        WCHAR name[96];
        LARGE_INTEGER now;
        DWORD size = dxgi_scanout_size(width, height);
        assert(owner != NULL);
        assert(device == NULL);
        assert(current == NULL);
        assert(wait == NULL);
        if (!size) return;
        device = owner;
        masked = !!(flags & (DXGI_SWAP_CHAIN_FLAG_RESTRICTED_CONTENT | DXGI_SWAP_CHAIN_FLAG_DISPLAY_ONLY | DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED));
        generation = dxgi_scanout_generation(adapter, source, &control);
        if (!generation) return;
        QueryPerformanceCounter(&now);
        id = now.QuadPart;
        dxgi_scanout_name(name, adapter, source, id, L'F');
        section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, size, name);
        if (!section || GetLastError() == ERROR_ALREADY_EXISTS) return;
        frame = static_cast<DXGI_SCANOUT_FRAME *>(MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, size));
        if (!frame) return;
        frame->width = width;
        frame->height = height;
        dxgi_scanout_name(name, adapter, source, id, L'R');
        request = CreateEventW(NULL, FALSE, FALSE, name);
        if (!request || GetLastError() == ERROR_ALREADY_EXISTS) return;
        HANDLE registered;
        if (!RegisterWaitForSingleObject(&registered, request, Requested, this, INFINITE, WT_EXECUTEDEFAULT)) return;
        wait = registered;
        InterlockedExchange64(generation, id);
    }

    void Presented(NativeTexture2D *texture)
    {
        if (!wait) return;
        assert(texture != NULL);
        assert(texture->desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM);
        assert(frame != NULL);
        current = texture;
        QueryPerformanceCounter(&time);
        if (!++number) ++number;
        InterlockedExchange(&frame->presented, number);
    }

    void Stop()
    {
        if (wait)
        {
            InterlockedCompareExchange64(generation, -id, id);
            BOOL drained = UnregisterWaitEx(wait, INVALID_HANDLE_VALUE);
            assert(drained);
            (void)drained;
        }
        if (staging) staging->Drop();
        if (request) CloseHandle(request);
        if (frame) UnmapViewOfFile(frame);
        if (section) CloseHandle(section);
        if (generation) UnmapViewOfFile(generation);
        if (control) CloseHandle(control);
        *this = NativeCapture();
    }
};
