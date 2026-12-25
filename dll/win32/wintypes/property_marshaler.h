/*
 * PROJECT:     LiberNT Windows Runtime
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Publish a single free-threaded marshaler for a property value
 * SOURCE:     IMarshal branch of property_value_QueryInterface in
 *             dll/win32/wintypes/main.c at e3cafa44a8d
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static HRESULT query_property_marshaler(IUnknown *owner, IUnknown **slot, REFIID riid, void **out)
{
    IUnknown *marshaler, *created;
    HRESULT hr;

    *out = NULL;
    marshaler = InterlockedCompareExchangePointer((void **)slot, NULL, NULL);
    if (!marshaler)
    {
        hr = CoCreateFreeThreadedMarshaler(owner, &created);
        if (FAILED(hr))
            return hr;
        marshaler = InterlockedCompareExchangePointer((void **)slot, created, NULL);
        if (marshaler)
            IUnknown_Release(created);
        else
            marshaler = created;
    }
    return IUnknown_QueryInterface(marshaler, riid, out);
}
