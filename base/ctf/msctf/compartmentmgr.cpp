/*
 * PROJECT:     ReactOS CTF
 * LICENSE:     LGPL-2.0-or-later (https://spdx.org/licenses/LGPL-2.0-or-later)
 * PURPOSE:     ITfCompartmentMgr implementation
 * COPYRIGHT:   Copyright 2009 Aric Stewart, CodeWeavers
 *              Copyright 2025 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 */

#include "precomp.h"
#include "sinksnapshot.h"

#include <wine/debug.h>
WINE_DEFAULT_DEBUG_CHANNEL(msctf);

////////////////////////////////////////////////////////////////////////////

typedef struct tagCompartmentValue
{
    struct list entry;
    GUID guid;
    class CCompartment *compartment;
} CompartmentValue;

////////////////////////////////////////////////////////////////////////////

class CCompartmentMgr
    : public ITfCompartmentMgr
{
public:
    CCompartmentMgr(IUnknown *pUnkOuter = NULL);
    virtual ~CCompartmentMgr();

    static HRESULT CreateInstance(IUnknown *pUnkOuter, REFIID riid, IUnknown **ppOut);

    // ** IUnknown methods **
    STDMETHODIMP QueryInterface(REFIID iid, LPVOID *ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ** ITfCompartmentMgr methods **
    STDMETHODIMP GetCompartment(_In_ REFGUID rguid, _Out_ ITfCompartment **ppcomp) override;
    STDMETHODIMP ClearCompartment(_In_ TfClientId tid, _In_ REFGUID rguid) override;
    STDMETHODIMP EnumCompartments(_Out_ IEnumGUID **ppEnum) override;

protected:
    LONG m_cRefs;
    IUnknown *m_pUnkOuter;
    SRWLOCK m_lock;
    struct list m_values;

    CompartmentValue *FindLocked(REFGUID rguid);
};

////////////////////////////////////////////////////////////////////////////

class CCompartmentEnumGuid
    : public IEnumGUID
{
public:
    CCompartmentEnumGuid();
    virtual ~CCompartmentEnumGuid();

    static HRESULT CreateInstance(const GUID *guids, ULONG count, ULONG position, IEnumGUID **ppOut);

    // ** IUnknown methods **
    STDMETHODIMP QueryInterface(REFIID iid, LPVOID *ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ** IEnumGUID methods **
    STDMETHODIMP Next(
        _In_ ULONG celt,
        _Out_ GUID *rgelt,
        _Out_ ULONG *pceltFetched) override;
    STDMETHODIMP Skip(_In_ ULONG celt) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Clone(_Out_ IEnumGUID **ppenum) override;

protected:
    LONG m_cRefs;
    GUID *m_guids;
    ULONG m_count;
    ULONG m_position;
};

////////////////////////////////////////////////////////////////////////////

class CCompartment
    : public ITfCompartment
    , public ITfSource
{
public:
    CCompartment(REFGUID guid);
    virtual ~CCompartment();

    static HRESULT CreateInstance(REFGUID guid, CCompartment **ppOut);
    void SetCleared();

    // ** IUnknown methods **
    STDMETHODIMP QueryInterface(REFIID iid, LPVOID *ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ** ITfCompartment methods **
    STDMETHODIMP SetValue(_In_ TfClientId tid, _In_ const VARIANT *pvarValue) override;
    STDMETHODIMP GetValue(_Out_ VARIANT *pvarValue) override;

    // ** ITfSource methods **
    STDMETHODIMP AdviseSink(
        _In_ REFIID riid,
        _In_ IUnknown *punk,
        _Out_ DWORD *pdwCookie) override;
    STDMETHODIMP UnadviseSink(_In_ DWORD dwCookie) override;

protected:
    LONG m_cRefs;
    VARIANT m_variant; // Only VT_I4, VT_UNKNOWN and VT_BSTR data types are allowed
    SRWLOCK m_lock;
    GUID m_guid;
    BOOL m_cleared;
    struct list m_CompartmentEventSink;
    BOOL m_bNotifying;
};

////////////////////////////////////////////////////////////////////////////

CCompartmentMgr::CCompartmentMgr(IUnknown *pUnkOuter)
    : m_cRefs(1)
    , m_pUnkOuter(pUnkOuter)
{
    InitializeSRWLock(&m_lock);
    list_init(&m_values);
}

CCompartmentMgr::~CCompartmentMgr()
{
    struct list *cursor, *cursor2;

    LIST_FOR_EACH_SAFE(cursor, cursor2, &m_values)
    {
        CompartmentValue *value = LIST_ENTRY(cursor, CompartmentValue, entry);
        list_remove(cursor);
        value->compartment->Release();
        cicMemFree(value);
    }
}

HRESULT CCompartmentMgr::CreateInstance(IUnknown *pUnkOuter, REFIID riid, IUnknown **ppOut)
{
    if (!ppOut)
        return E_POINTER;

    if (pUnkOuter && riid != IID_IUnknown)
        return CLASS_E_NOAGGREGATION;

    CCompartmentMgr *This = new(cicNoThrow) CCompartmentMgr(pUnkOuter);
    if (!This)
        return E_OUTOFMEMORY;

    if (pUnkOuter)
    {
        *ppOut = static_cast<ITfCompartmentMgr *>(This);
        TRACE("returning %p\n", *ppOut);
        return S_OK;
    }
    else
    {
        HRESULT hr;
        hr = This->QueryInterface(riid, (void **)ppOut);
        if (FAILED(hr))
            delete This;
        return hr;
    }
}

STDMETHODIMP CCompartmentMgr::QueryInterface(REFIID iid, LPVOID *ppvOut)
{
    if (m_pUnkOuter)
        return m_pUnkOuter->QueryInterface(iid, ppvOut);

    *ppvOut = NULL;

    if (iid == IID_IUnknown || iid == IID_ITfCompartmentMgr)
        *ppvOut = static_cast<ITfCompartmentMgr *>(this);

    if (*ppvOut)
    {
        AddRef();
        return S_OK;
    }

    WARN("unsupported interface: %s\n", debugstr_guid(&iid));
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CCompartmentMgr::AddRef()
{
    if (m_pUnkOuter)
        return m_pUnkOuter->AddRef();
    return ::InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CCompartmentMgr::Release()
{
    if (m_pUnkOuter)
        return m_pUnkOuter->Release();
    ULONG ret = ::InterlockedDecrement(&m_cRefs);
    if (!ret)
        delete this;
    return ret;
}

HRESULT CCompartmentMgr::GetCompartment(_In_ REFGUID rguid, _Out_ ITfCompartment **ppcomp)
{
    if (!ppcomp)
        return E_POINTER;
    CompartmentValue *value, *created;
    HRESULT hr;

    TRACE("(%p) %s %p\n", this, debugstr_guid(&rguid), ppcomp);

    *ppcomp = NULL;
    AcquireSRWLockShared(&m_lock);
    value = FindLocked(rguid);
    if (value)
    {
        value->compartment->AddRef();
        *ppcomp = value->compartment;
    }
    ReleaseSRWLockShared(&m_lock);
    if (*ppcomp)
        return S_OK;

    created = (CompartmentValue *)cicMemAlloc(sizeof(CompartmentValue));
    if (!created)
        return E_OUTOFMEMORY;

    created->guid = rguid;
    hr = CCompartment::CreateInstance(rguid, &created->compartment);
    if (FAILED(hr))
    {
        cicMemFree(created);
        return hr;
    }

    AcquireSRWLockExclusive(&m_lock);
    value = FindLocked(rguid);
    if (!value)
    {
        value = created;
        list_add_head(&m_values, &value->entry);
    }
    value->compartment->AddRef();
    *ppcomp = value->compartment;
    ReleaseSRWLockExclusive(&m_lock);

    if (value != created)
    {
        created->compartment->Release();
        cicMemFree(created);
    }
    return S_OK;
}

CompartmentValue *CCompartmentMgr::FindLocked(REFGUID rguid)
{
    struct list *cursor;

    LIST_FOR_EACH(cursor, &m_values)
    {
        CompartmentValue *value = LIST_ENTRY(cursor, CompartmentValue, entry);
        if (rguid == value->guid)
            return value;
    }
    return NULL;
}

HRESULT CCompartmentMgr::ClearCompartment(_In_ TfClientId tid, _In_ REFGUID rguid)
{
    CompartmentValue *value;

    TRACE("(%p) %i %s\n", this, tid, debugstr_guid(&rguid));

    AcquireSRWLockExclusive(&m_lock);
    value = FindLocked(rguid);
    if (value)
        list_remove(&value->entry);
    ReleaseSRWLockExclusive(&m_lock);
    if (!value)
        return CONNECT_E_NOCONNECTION;

    value->compartment->SetCleared();
    value->compartment->Release();
    cicMemFree(value);
    return S_OK;
}

HRESULT CCompartmentMgr::EnumCompartments(_Out_ IEnumGUID **ppEnum)
{
    struct list *cursor;
    GUID *guids = NULL;
    ULONG count, index = 0;
    HRESULT hr = S_OK;

    TRACE("(%p) %p\n", this, ppEnum);
    if (!ppEnum)
        return E_INVALIDARG;

    AcquireSRWLockShared(&m_lock);
    count = list_count(&m_values);
    if (count)
    {
        guids = (GUID *)cicMemAlloc(count * sizeof(GUID));
        if (guids)
        {
            LIST_FOR_EACH(cursor, &m_values)
                guids[index++] = LIST_ENTRY(cursor, CompartmentValue, entry)->guid;
        }
        else
            hr = E_OUTOFMEMORY;
    }
    ReleaseSRWLockShared(&m_lock);

    if (SUCCEEDED(hr))
        hr = CCompartmentEnumGuid::CreateInstance(guids, count, 0, ppEnum);
    cicMemFree(guids);
    return hr;
}

////////////////////////////////////////////////////////////////////////////

CCompartmentEnumGuid::CCompartmentEnumGuid()
    : m_cRefs(1)
    , m_guids(NULL)
    , m_count(0)
    , m_position(0)
{
}

CCompartmentEnumGuid::~CCompartmentEnumGuid()
{
    TRACE("destroying %p\n", this);
    cicMemFree(m_guids);
}

HRESULT
CCompartmentEnumGuid::CreateInstance(const GUID *guids, ULONG count, ULONG position, IEnumGUID **ppOut)
{
    CCompartmentEnumGuid *This = new(cicNoThrow) CCompartmentEnumGuid();
    if (!This)
        return E_OUTOFMEMORY;

    if (count)
    {
        This->m_guids = (GUID *)cicMemAlloc(count * sizeof(GUID));
        if (!This->m_guids)
        {
            This->Release();
            return E_OUTOFMEMORY;
        }
        memcpy(This->m_guids, guids, count * sizeof(GUID));
    }
    This->m_count = count;
    This->m_position = position;

    *ppOut = static_cast<IEnumGUID *>(This);
    TRACE("returning %p\n", *ppOut);
    return S_OK;
}

STDMETHODIMP CCompartmentEnumGuid::QueryInterface(REFIID iid, LPVOID *ppvObj)
{
    *ppvObj = NULL;

    if (iid == IID_IUnknown || iid == IID_IEnumGUID)
        *ppvObj = static_cast<IEnumGUID *>(this);

    if (*ppvObj)
    {
        AddRef();
        return S_OK;
    }

    WARN("unsupported interface: %s\n", debugstr_guid(&iid));
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CCompartmentEnumGuid::AddRef()
{
    return ::InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CCompartmentEnumGuid::Release()
{
    ULONG ret = ::InterlockedDecrement(&m_cRefs);
    if (!ret)
        delete this;
    return ret;
}

STDMETHODIMP CCompartmentEnumGuid::Next(
    _In_ ULONG celt,
    _Out_ GUID *rgelt,
    _Out_ ULONG *pceltFetched)
{
    ULONG fetched = 0;

    TRACE("(%p)\n", this);

    if (!rgelt)
        return E_POINTER;

    while (fetched < celt && m_position < m_count)
        rgelt[fetched++] = m_guids[m_position++];

    if (pceltFetched)
        *pceltFetched = fetched;
    return fetched == celt ? S_OK : S_FALSE;
}

STDMETHODIMP CCompartmentEnumGuid::Skip(_In_ ULONG celt)
{
    TRACE("(%p)\n", this);
    if (celt > m_count - m_position)
    {
        m_position = m_count;
        return S_FALSE;
    }
    m_position += celt;
    return S_OK;
}

STDMETHODIMP CCompartmentEnumGuid::Reset()
{
    TRACE("(%p)\n", this);
    m_position = 0;
    return S_OK;
}

STDMETHODIMP CCompartmentEnumGuid::Clone(_Out_ IEnumGUID **ppenum)
{
    TRACE("(%p)\n", this);

    if (!ppenum)
        return E_POINTER;

    return CCompartmentEnumGuid::CreateInstance(m_guids, m_count, m_position, ppenum);
}

////////////////////////////////////////////////////////////////////////////

CCompartment::CCompartment(REFGUID guid)
    : m_cRefs(1)
    , m_guid(guid)
    , m_cleared(FALSE)
    , m_bNotifying(FALSE)
{
    InitializeSRWLock(&m_lock);
    VariantInit(&m_variant);
    list_init(&m_CompartmentEventSink);
}

CCompartment::~CCompartment()
{
    TRACE("destroying %p\n", this);
    VariantClear(&m_variant);
    free_sinks(&m_CompartmentEventSink);
}

HRESULT CCompartment::CreateInstance(REFGUID guid, CCompartment **ppOut)
{
    CCompartment *This = new(cicNoThrow) CCompartment(guid);
    if (!This)
        return E_OUTOFMEMORY;

    *ppOut = This;
    TRACE("returning %p\n", *ppOut);
    return S_OK;
}

void CCompartment::SetCleared()
{
    AcquireSRWLockExclusive(&m_lock);
    m_cleared = TRUE;
    ReleaseSRWLockExclusive(&m_lock);
}

STDMETHODIMP CCompartment::QueryInterface(REFIID iid, LPVOID *ppvObj)
{
    *ppvObj = NULL;

    if (iid == IID_IUnknown || iid == IID_ITfCompartment)
        *ppvObj = static_cast<ITfCompartment *>(this);
    else if (iid == IID_ITfSource)
        *ppvObj = static_cast<ITfSource *>(this);

    if (*ppvObj)
    {
        AddRef();
        return S_OK;
    }

    WARN("unsupported interface: %s\n", debugstr_guid(&iid));
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CCompartment::AddRef()
{
    return ::InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CCompartment::Release()
{
    ULONG ret = ::InterlockedDecrement(&m_cRefs);
    if (!ret)
        delete this;
    return ret;
}

STDMETHODIMP CCompartment::SetValue(_In_ TfClientId tid, _In_ const VARIANT *pvarValue)
{
    CSinkSnapshot sinks;
    HRESULT hr;

    TRACE("(%p) %i %p\n", this, tid, pvarValue);

    if (!pvarValue)
        return E_INVALIDARG;

    if (!(V_VT(pvarValue) == VT_BSTR || V_VT(pvarValue) == VT_I4 || V_VT(pvarValue) == VT_UNKNOWN))
        return E_INVALIDARG;

    VARIANT value = *pvarValue, old;
    if (V_VT(pvarValue) == VT_BSTR)
    {
        V_BSTR(&value) = ::SysAllocStringByteLen((char*)V_BSTR(pvarValue),
                ::SysStringByteLen(V_BSTR(pvarValue)));
    }
    else if (V_VT(pvarValue) == VT_UNKNOWN && V_UNKNOWN(&value))
    {
        V_UNKNOWN(&value)->AddRef();
    }

    AcquireSRWLockExclusive(&m_lock);
    if (m_cleared || m_bNotifying)
    {
        ReleaseSRWLockExclusive(&m_lock);
        ::VariantClear(&value);
        return E_UNEXPECTED;
    }
    old = m_variant;
    m_variant = value;
    hr = sinks.Capture(&m_CompartmentEventSink);
    m_bNotifying = SUCCEEDED(hr);
    ReleaseSRWLockExclusive(&m_lock);
    ::VariantClear(&old);
    if (FAILED(hr))
        return hr;

    AddRef();
    for (ULONG i = 0; i < sinks.Count(); ++i)
        static_cast<ITfCompartmentEventSink *>(sinks[i])->OnChange(m_guid);
    AcquireSRWLockExclusive(&m_lock);
    m_bNotifying = FALSE;
    ReleaseSRWLockExclusive(&m_lock);
    Release();

    return S_OK;
}

STDMETHODIMP CCompartment::GetValue(_Out_ VARIANT *pvarValue)
{
    TRACE("(%p) %p\n", this, pvarValue);

    if (!pvarValue)
        return E_INVALIDARG;

    ::VariantInit(pvarValue);
    HRESULT hr;
    AcquireSRWLockShared(&m_lock);
    if (m_cleared)
        hr = E_UNEXPECTED;
    else if (V_VT(&m_variant) == VT_EMPTY)
        hr = S_FALSE;
    else
        hr = ::VariantCopy(pvarValue, &m_variant);
    ReleaseSRWLockShared(&m_lock);
    return hr;
}

STDMETHODIMP CCompartment::AdviseSink(
    _In_ REFIID riid,
    _In_ IUnknown *punk,
    _Out_ DWORD *pdwCookie)
{
    TRACE("(%p) %s %p %p\n", this, debugstr_guid(&riid), punk, pdwCookie);

    if (cicIsNullPtr(&riid) || !punk || !pdwCookie)
        return E_INVALIDARG;

    if (riid == IID_ITfCompartmentEventSink)
    {
        return advise_sink(&m_CompartmentEventSink, IID_ITfCompartmentEventSink,
                           COOKIE_MAGIC_COMPARTMENTSINK, punk, pdwCookie, &m_lock);
    }

    FIXME("(%p) Unhandled Sink: %s\n", this, debugstr_guid(&riid));
    return E_NOTIMPL;
}

STDMETHODIMP CCompartment::UnadviseSink(_In_ DWORD dwCookie)
{
    TRACE("(%p) %x\n", this, dwCookie);

    if (get_Cookie_magic(dwCookie) != COOKIE_MAGIC_COMPARTMENTSINK)
        return E_INVALIDARG;

    return unadvise_sink(dwCookie, &m_lock);
}

////////////////////////////////////////////////////////////////////////////

EXTERN_C
HRESULT CompartmentMgr_Constructor(IUnknown *pUnkOuter, REFIID riid, IUnknown **ppOut)
{
    return CCompartmentMgr::CreateInstance(pUnkOuter, riid, ppOut);
}

EXTERN_C
HRESULT CompartmentMgr_Destructor(ITfCompartmentMgr *iface)
{
    iface->Release();
    return S_OK;
}
