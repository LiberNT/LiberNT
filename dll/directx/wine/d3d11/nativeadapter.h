/*
 * PROJECT:     LiberNT Direct3D runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resolve a display adapter's software rendering partner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline HRESULT NativeOutputError(D3DKMT_HANDLE adapter, UINT index, HRESULT hr)
{
    if (!index && hr == DXGI_ERROR_NOT_FOUND)
    {
        D3DKMT_ADAPTERTYPE type = {};
        D3DKMT_QUERYADAPTERINFO query = {};
        query.hAdapter = adapter;
        query.Type = KMTQAITYPE_ADAPTERTYPE;
        query.pPrivateDriverData = &type;
        query.PrivateDriverDataSize = sizeof(type);
        if (D3DKMTQueryAdapterInfo(&query) >= 0 && type.SoftwareDevice && type.RenderSupported && !type.DisplaySupported)
            return DXGI_ERROR_UNSUPPORTED;
    }
    return hr;
}

static inline HRESULT NativeOpenRenderAdapter(LUID *luid, D3DKMT_HANDLE *handle)
{
    D3DKMT_OPENADAPTERFROMLUID open = {};
    D3DKMT_QUERYADAPTERINFO query = {};
    D3DKMT_ADAPTERTYPE type = {};
    D3DKMT_CLOSEADAPTER close = {};
    D3DKMT_ENUMADAPTERS2 list = {};
    GUID partner = {};

    open.AdapterLuid = *luid;
    NTSTATUS status = D3DKMTOpenAdapterFromLuid(&open);
    if (status < 0)
        return HRESULT_FROM_NT(status);
    query.hAdapter = open.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    if (D3DKMTQueryAdapterInfo(&query) < 0 || type.RenderSupported || !type.DisplaySupported || type.IndirectDisplayDevice)
    {
        *handle = open.hAdapter;
        return S_OK;
    }
    query.Type = KMTQAITYPE_ADAPTERTYPE_RENDER;
    if (D3DKMTQueryAdapterInfo(&query) < 0 || !type.RenderSupported || !type.SoftwareDevice)
    {
        *handle = open.hAdapter;
        return S_OK;
    }
    query.Type = KMTQAITYPE_ADAPTERGUID_RENDER;
    query.pPrivateDriverData = &partner;
    query.PrivateDriverDataSize = sizeof(partner);
    status = D3DKMTQueryAdapterInfo(&query);
    close.hAdapter = open.hAdapter;
    D3DKMTCloseAdapter(&close);
    if (status < 0 || D3DKMTEnumAdapters2(&list) < 0 || !list.NumAdapters)
        return DXGI_ERROR_UNSUPPORTED;

    ULONG capacity = list.NumAdapters;
    list.pAdapters = static_cast<D3DKMT_ADAPTERINFO *>(calloc(capacity, sizeof(*list.pAdapters)));
    if (!list.pAdapters)
        return E_OUTOFMEMORY;
    HRESULT hr = DXGI_ERROR_UNSUPPORTED;
    if (D3DKMTEnumAdapters2(&list) >= 0)
    {
        for (ULONG i = 0; i < list.NumAdapters && i < capacity; ++i)
        {
            const D3DKMT_ADAPTERINFO &entry = list.pAdapters[i];
            GUID guid = {};
            query.hAdapter = entry.hAdapter;
            query.Type = KMTQAITYPE_ADAPTERGUID;
            query.pPrivateDriverData = &guid;
            query.PrivateDriverDataSize = sizeof(guid);
            if (FAILED(hr) && D3DKMTQueryAdapterInfo(&query) >= 0 && IsEqualGUID(guid, partner))
            {
                query.Type = KMTQAITYPE_ADAPTERTYPE;
                query.pPrivateDriverData = &type;
                query.PrivateDriverDataSize = sizeof(type);
                if (D3DKMTQueryAdapterInfo(&query) >= 0 && type.RenderSupported && type.SoftwareDevice && !type.DisplaySupported)
                {
                    *luid = entry.AdapterLuid;
                    *handle = entry.hAdapter;
                    hr = S_OK;
                    continue;
                }
            }
            close.hAdapter = entry.hAdapter;
            D3DKMTCloseAdapter(&close);
        }
    }
    free(list.pAdapters);
    return hr;
}
