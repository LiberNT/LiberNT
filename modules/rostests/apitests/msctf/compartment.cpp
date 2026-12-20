/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test setting a compartment from its own change notification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const GUID GUID_FirstCompartment = { 0x5a7c1d02, 0x3b1e, 0x4f0a, { 0x9c, 0x44, 0x21, 0x7e, 0x60, 0x15, 0xb3, 0x01 } };
static const GUID GUID_SecondCompartment = { 0x5a7c1d02, 0x3b1e, 0x4f0a, { 0x9c, 0x44, 0x21, 0x7e, 0x60, 0x15, 0xb3, 0x02 } };

#define MAX_DEPTH 4

static TfClientId g_client;

static HRESULT
SetInteger(ITfCompartment *compartment, LONG value)
{
    VARIANT variant;

    VariantInit(&variant);
    V_VT(&variant) = VT_I4;
    V_I4(&variant) = value;
    return compartment->SetValue(g_client, &variant);
}

static LONG
GetInteger(ITfCompartment *compartment)
{
    VARIANT variant;
    LONG value = -1;

    VariantInit(&variant);
    if (compartment->GetValue(&variant) == S_OK && V_VT(&variant) == VT_I4)
        value = V_I4(&variant);
    VariantClear(&variant);
    return value;
}

class CChangeSink : public ITfCompartmentEventSink
{
    LONG m_refs;

public:
    ITfCompartment *m_target;
    ITfSource *m_unadvise;
    DWORD m_cookie;
    LONG m_value;
    LONG m_seen;
    HRESULT m_result;
    ULONG m_calls, m_depth, m_deepest;

    CChangeSink()
        : m_refs(1), m_target(NULL), m_unadvise(NULL), m_cookie(TF_INVALID_COOKIE), m_value(0), m_seen(0)
        , m_result(S_FALSE), m_calls(0), m_depth(0), m_deepest(0)
    {
    }

    STDMETHODIMP QueryInterface(REFIID iid, void **object) override
    {
        if (iid != IID_IUnknown && iid != IID_ITfCompartmentEventSink)
        {
            *object = NULL;
            return E_NOINTERFACE;
        }
        *object = static_cast<ITfCompartmentEventSink *>(this);
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return ++m_refs; }
    STDMETHODIMP_(ULONG) Release() override { return --m_refs; }

    STDMETHODIMP OnChange(REFGUID guid) override
    {
        m_calls++;
        m_depth++;
        if (m_depth > m_deepest)
            m_deepest = m_depth;
        if (m_target != NULL && m_depth < MAX_DEPTH)
        {
            m_result = SetInteger(m_target, m_value);
            m_seen = GetInteger(m_target);
        }
        if (m_unadvise != NULL)
        {
            ITfSource *source = m_unadvise;

            m_unadvise = NULL;
            m_result = source->UnadviseSink(m_cookie);
        }
        m_depth--;
        return S_OK;
    }
};

static BOOL
Advise(ITfCompartment *compartment, CChangeSink *sink, ITfSource **source)
{
    HRESULT hr;

    *source = NULL;
    hr = compartment->QueryInterface(IID_ITfSource, (void **)source);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    hr = (*source)->AdviseSink(IID_ITfCompartmentEventSink, sink, &sink->m_cookie);
    ok_hex(hr, S_OK);
    return SUCCEEDED(hr);
}

static void
TestSetInOwnChange(ITfCompartment *compartment)
{
    ITfSource *source;
    CChangeSink sink;

    ok_hex(SetInteger(compartment, 1), S_OK);
    sink.m_target = compartment;
    sink.m_value = 7;
    if (Advise(compartment, &sink, &source))
    {
        ok_hex(SetInteger(compartment, 2), S_OK);
        ok_hex(sink.m_result, E_UNEXPECTED);
        ok_int(sink.m_seen, 2);
        ok_int(sink.m_calls, 1);
        ok_int(sink.m_deepest, 1);
        ok_int(GetInteger(compartment), 2);

        /* The compartment can be set again as soon as the notification is over */
        sink.m_result = S_FALSE;
        ok_hex(SetInteger(compartment, 3), S_OK);
        ok_hex(sink.m_result, E_UNEXPECTED);
        ok_int(sink.m_calls, 2);
        ok_int(GetInteger(compartment), 3);

        ok_hex(SetInteger(compartment, 3), S_OK);
        ok_int(sink.m_calls, 3);
        ok_hex(source->UnadviseSink(sink.m_cookie), S_OK);
    }
    if (source != NULL)
        source->Release();

    ok_hex(SetInteger(compartment, 4), S_OK);
    ok_int(GetInteger(compartment), 4);
}

static void
TestSetOther(ITfCompartment *first, ITfCompartment *second)
{
    ITfSource *first_source, *second_source = NULL;
    CChangeSink first_sink, second_sink;

    first_sink.m_target = second;
    first_sink.m_value = 20;
    second_sink.m_target = first;
    second_sink.m_value = 30;
    if (Advise(first, &first_sink, &first_source) && Advise(second, &second_sink, &second_source))
    {
        ok_hex(SetInteger(first, 10), S_OK);
        ok_hex(first_sink.m_result, S_OK);
        ok_int(first_sink.m_seen, 20);
        ok_int(first_sink.m_calls, 1);
        ok_hex(second_sink.m_result, E_UNEXPECTED);
        ok_int(second_sink.m_seen, 10);
        ok_int(second_sink.m_calls, 1);
        ok_int(GetInteger(first), 10);
        ok_int(GetInteger(second), 20);
        ok_hex(second_source->UnadviseSink(second_sink.m_cookie), S_OK);
        ok_hex(first_source->UnadviseSink(first_sink.m_cookie), S_OK);
    }
    if (second_source != NULL)
        second_source->Release();
    if (first_source != NULL)
        first_source->Release();
}

static void
TestUnadviseInChange(ITfCompartment *compartment)
{
    ITfSource *source, *other_source = NULL;
    CChangeSink sink, other;

    if (Advise(compartment, &sink, &source) && Advise(compartment, &other, &other_source))
    {
        sink.m_unadvise = source;
        ok_hex(SetInteger(compartment, 5), S_OK);
        ok_hex(sink.m_result, S_OK);
        ok_int(sink.m_calls, 1);
        ok_int(other.m_calls, 1);
        ok_hex(SetInteger(compartment, 6), S_OK);
        ok_int(sink.m_calls, 1);
        ok_int(other.m_calls, 2);
        ok_hex(other_source->UnadviseSink(other.m_cookie), S_OK);
    }
    if (other_source != NULL)
        other_source->Release();
    if (source != NULL)
        source->Release();
}

START_TEST(compartment)
{
    ITfCompartmentMgr *manager = NULL;
    ITfCompartment *first = NULL, *second = NULL;
    ITfThreadMgr *thread = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);
    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&thread);
    if (FAILED(hr))
    {
        skip("No thread manager: 0x%lx\n", hr);
        CoUninitialize();
        return;
    }
    hr = thread->Activate(&g_client);
    ok_hex(hr, S_OK);
    hr = thread->QueryInterface(IID_ITfCompartmentMgr, (void **)&manager);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = manager->GetCompartment(GUID_FirstCompartment, &first);
        ok_hex(hr, S_OK);
        hr = manager->GetCompartment(GUID_SecondCompartment, &second);
        ok_hex(hr, S_OK);
    }
    if (first != NULL && second != NULL)
    {
        TestSetInOwnChange(first);
        TestSetOther(first, second);
        TestUnadviseInChange(first);
    }

    if (second != NULL)
        second->Release();
    if (first != NULL)
        first->Release();
    if (manager != NULL)
        manager->Release();
    thread->Deactivate();
    thread->Release();
    CoUninitialize();
}
