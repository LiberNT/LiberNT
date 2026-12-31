/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for LiberPy OPENCLOSE/CONVERSION compartment & Language Bar sync
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <cguid.h>
#include <olectl.h>
#include <ctffunc.h>
#include "../../../../base/ctf/liberpy/liberpy_guids.h"

static const CLSID s_ClsidProd = {
    0x5e025536, 0xef92, 0x4a42, { 0xb0, 0x2e, 0x54, 0x96, 0x17, 0xcd, 0x07, 0x6d }
};
static const CLSID s_ClsidTest = {
    0x9b41e8a2, 0x7d35, 0x4c19, { 0x8f, 0x64, 0x2a, 0x10, 0xe5, 0xd7, 0xc3, 0x91 }
};
static const GUID s_GuidToggleProd = {
    0xfdb0c87e, 0x404b, 0x46eb, { 0xa0, 0xb3, 0xba, 0xba, 0x96, 0x25, 0x13, 0xd7 }
};
static const GUID s_GuidToggleTest = {
    0x8d29b6f4, 0x1c73, 0x4e85, { 0xa5, 0x40, 0x6f, 0x31, 0xc8, 0xd2, 0xe7, 0x14 }
};

typedef HRESULT (WINAPI *FN_DLLGETCLASSOBJECT)(REFCLSID, REFIID, LPVOID *);
typedef HRESULT (WINAPI *FN_DLLCANUNLOADNOW)(void);

class CMockCompartment final : public ITfCompartment, public ITfSource
{
public:
    explicit CMockCompartment(REFGUID rguid)
        : m_cRefs(1)
        , m_guid(rguid)
        , m_bFailGet(FALSE)
        , m_bFailSet(FALSE)
        , m_cSetCalls(0)
        , m_cSinks(0)
        , m_dwNextCookie(1)
    {
        VariantInit(&m_var);
        for (ULONG i = 0; i < _countof(m_sinks); ++i)
        {
            m_sinks[i] = NULL;
            m_cookies[i] = 0;
        }
    }

    ~CMockCompartment()
    {
        for (ULONG i = 0; i < m_cSinks; ++i)
        {
            if (m_sinks[i])
                m_sinks[i]->Release();
        }
        VariantClear(&m_var);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfCompartment))
            *ppv = static_cast<ITfCompartment *>(this);
        else if (IsEqualIID(riid, IID_ITfSource))
            *ppv = static_cast<ITfSource *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG c = (ULONG)InterlockedDecrement(&m_cRefs);
        if (!c)
            delete this;
        return c;
    }

    STDMETHODIMP SetValue(TfClientId tid, const VARIANT *pvarValue) override
    {
        UNREFERENCED_PARAMETER(tid);
        ++m_cSetCalls;
        if (m_bFailSet)
            return E_FAIL;
        if (!pvarValue)
            return E_INVALIDARG;
        HRESULT hr = VariantCopy(&m_var, const_cast<VARIANT *>(pvarValue));
        if (SUCCEEDED(hr))
            FireChange();
        return hr;
    }

    STDMETHODIMP GetValue(VARIANT *pvarValue) override
    {
        if (!pvarValue)
            return E_INVALIDARG;
        VariantInit(pvarValue);
        if (m_bFailGet)
            return E_FAIL;
        if (m_var.vt == VT_EMPTY)
            return S_FALSE;
        return VariantCopy(pvarValue, &m_var);
    }

    STDMETHODIMP AdviseSink(REFIID riid, IUnknown *punk, DWORD *pdwCookie) override
    {
        if (!punk || !pdwCookie)
            return E_INVALIDARG;
        *pdwCookie = TF_INVALID_COOKIE;
        if (!IsEqualIID(riid, IID_ITfCompartmentEventSink))
            return CONNECT_E_CANNOTCONNECT;
        if (m_cSinks >= _countof(m_sinks))
            return CONNECT_E_ADVISELIMIT;
        ITfCompartmentEventSink *pSink = NULL;
        HRESULT hr = punk->QueryInterface(IID_ITfCompartmentEventSink, (void **)&pSink);
        if (FAILED(hr))
            return hr;
        DWORD dwCookie = m_dwNextCookie++;
        m_sinks[m_cSinks] = pSink;
        m_cookies[m_cSinks] = dwCookie;
        ++m_cSinks;
        *pdwCookie = dwCookie;
        return S_OK;
    }

    STDMETHODIMP UnadviseSink(DWORD dwCookie) override
    {
        for (ULONG i = 0; i < m_cSinks; ++i)
        {
            if (m_cookies[i] == dwCookie)
            {
                m_sinks[i]->Release();
                for (ULONG j = i + 1; j < m_cSinks; ++j)
                {
                    m_sinks[j - 1] = m_sinks[j];
                    m_cookies[j - 1] = m_cookies[j];
                }
                --m_cSinks;
                m_sinks[m_cSinks] = NULL;
                m_cookies[m_cSinks] = 0;
                return S_OK;
            }
        }
        return CONNECT_E_NOCONNECTION;
    }

    void PresetI4(LONG val)
    {
        VariantClear(&m_var);
        m_var.vt = VT_I4;
        m_var.lVal = val;
    }

    BOOL PresetBstr(LPCWSTR psz)
    {
        BSTR bstr = SysAllocString(psz);
        if (!bstr)
            return FALSE;
        VariantClear(&m_var);
        m_var.vt = VT_BSTR;
        m_var.bstrVal = bstr;
        return TRUE;
    }

    void ClearPreset()
    {
        VariantClear(&m_var);
    }

    void ExternalSetI4(LONG val)
    {
        PresetI4(val);
        FireChange();
    }

    void FireChange()
    {
        ITfCompartmentEventSink *copy[8];
        ULONG count = m_cSinks;
        for (ULONG i = 0; i < count; ++i)
        {
            copy[i] = m_sinks[i];
            copy[i]->AddRef();
        }
        for (ULONG i = 0; i < count; ++i)
        {
            copy[i]->OnChange(m_guid);
            copy[i]->Release();
        }
    }

    BOOL HasValue() const { return m_var.vt == VT_I4; }
    LONG ValueI4() const { return (m_var.vt == VT_I4) ? m_var.lVal : -1; }
    VARTYPE ValueType() const { return m_var.vt; }
    LPCWSTR ValueBstr() const { return (m_var.vt == VT_BSTR) ? m_var.bstrVal : NULL; }
    ULONG ActiveSinkCount() const { return m_cSinks; }

    LONG m_cRefs;
    GUID m_guid;
    VARIANT m_var;
    BOOL m_bFailGet;
    BOOL m_bFailSet;
    ULONG m_cSetCalls;
    ITfCompartmentEventSink *m_sinks[8];
    DWORD m_cookies[8];
    ULONG m_cSinks;
    DWORD m_dwNextCookie;
};

class CMockLangBarSink final : public ITfLangBarItemSink
{
public:
    typedef void (*PFN_ONUPDATE)(CMockLangBarSink *pSelf, DWORD dwFlags, void *pCtx);

    CMockLangBarSink()
        : m_cRefs(1)
        , m_cUpdates(0)
        , m_dwLastFlags(0)
        , m_pfnHook(NULL)
        , m_pHookCtx(NULL)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfLangBarItemSink))
        {
            *ppv = static_cast<ITfLangBarItemSink *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG c = (ULONG)InterlockedDecrement(&m_cRefs);
        if (!c)
            delete this;
        return c;
    }

    STDMETHODIMP OnUpdate(DWORD dwFlags) override
    {
        ++m_cUpdates;
        m_dwLastFlags = dwFlags;
        if (m_pfnHook)
            m_pfnHook(this, dwFlags, m_pHookCtx);
        return S_OK;
    }

    LONG m_cRefs;
    ULONG m_cUpdates;
    DWORD m_dwLastFlags;
    PFN_ONUPDATE m_pfnHook;
    void *m_pHookCtx;
};

class CMockMenu final : public ITfMenu
{
public:
    struct ITEM
    {
        UINT uId;
        DWORD dwFlags;
        WCHAR szText[64];
    };

    CMockMenu() : m_cRefs(1), m_cItems(0) { ZeroMemory(m_items, sizeof(m_items)); }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfMenu))
        {
            *ppv = static_cast<ITfMenu *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG c = (ULONG)InterlockedDecrement(&m_cRefs);
        if (!c)
            delete this;
        return c;
    }

    STDMETHODIMP AddMenuItem(UINT uId, DWORD dwFlags, HBITMAP hbmp, HBITMAP hbmpMask,
                             const WCHAR *pch, ULONG cch, ITfMenu **ppMenu) override
    {
        UNREFERENCED_PARAMETER(hbmp);
        UNREFERENCED_PARAMETER(hbmpMask);
        if (ppMenu)
            *ppMenu = NULL;
        if (m_cItems >= _countof(m_items))
            return E_OUTOFMEMORY;
        ITEM &it = m_items[m_cItems++];
        it.uId = uId;
        it.dwFlags = dwFlags;
        ZeroMemory(it.szText, sizeof(it.szText));
        if (pch && cch > 0)
        {
            ULONG copy = (cch < _countof(it.szText) - 1) ? cch : (_countof(it.szText) - 1);
            CopyMemory(it.szText, pch, copy * sizeof(WCHAR));
        }
        return S_OK;
    }

    LONG m_cRefs;
    ITEM m_items[16];
    ULONG m_cItems;
};

class CMockThreadMgr final
    : public ITfThreadMgr
    , public ITfSource
    , public ITfKeystrokeMgr
    , public ITfCompartmentMgr
    , public ITfLangBarItemMgr
{
public:
    CMockThreadMgr()
        : m_cRefs(1)
        , m_pKeySink(NULL)
        , m_pFocusSink(NULL)
        , m_pMgrSink(NULL)
        , m_pFocusDoc(NULL)
        , m_pInputModeItem(NULL)
        , m_cAddItem(0)
        , m_cRemoveItem(0)
        , m_cThreadSinks(0)
        , m_dwNextCookie(1)
    {
        m_pCompOpen = new CMockCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE);
        m_pCompConv = new CMockCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION);
    }

    CMockThreadMgr(const CMockThreadMgr &) = delete;
    CMockThreadMgr &operator=(const CMockThreadMgr &) = delete;

    ~CMockThreadMgr()
    {
        if (m_pKeySink)
            m_pKeySink->Release();
        if (m_pFocusSink)
            m_pFocusSink->Release();
        if (m_pMgrSink)
            m_pMgrSink->Release();
        if (m_pFocusDoc)
            m_pFocusDoc->Release();
        if (m_pInputModeItem)
            m_pInputModeItem->Release();
        if (m_pCompOpen)
            m_pCompOpen->Release();
        if (m_pCompConv)
            m_pCompConv->Release();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfThreadMgr))
            *ppv = static_cast<ITfThreadMgr *>(this);
        else if (IsEqualIID(riid, IID_ITfSource))
            *ppv = static_cast<ITfSource *>(this);
        else if (IsEqualIID(riid, IID_ITfKeystrokeMgr))
            *ppv = static_cast<ITfKeystrokeMgr *>(this);
        else if (IsEqualIID(riid, IID_ITfCompartmentMgr))
            *ppv = static_cast<ITfCompartmentMgr *>(this);
        else if (IsEqualIID(riid, IID_ITfLangBarItemMgr))
            *ppv = static_cast<ITfLangBarItemMgr *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG c = (ULONG)InterlockedDecrement(&m_cRefs);
        if (!c)
            delete this;
        return c;
    }

    /* ITfThreadMgr */
    STDMETHODIMP Activate(TfClientId *ptid) override { if (ptid) *ptid = 1; return S_OK; }
    STDMETHODIMP Deactivate() override { return S_OK; }
    STDMETHODIMP CreateDocumentMgr(ITfDocumentMgr **ppdim) override { if (ppdim) *ppdim = NULL; return E_NOTIMPL; }
    STDMETHODIMP EnumDocumentMgrs(IEnumTfDocumentMgrs **ppEnum) override { if (ppEnum) *ppEnum = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetFocus(ITfDocumentMgr **ppdimFocus) override
    {
        if (!ppdimFocus)
            return E_INVALIDARG;
        *ppdimFocus = m_pFocusDoc;
        if (*ppdimFocus)
            (*ppdimFocus)->AddRef();
        return S_OK;
    }
    STDMETHODIMP SetFocus(ITfDocumentMgr *pdimFocus) override
    {
        ITfDocumentMgr *pPrev = m_pFocusDoc;
        m_pFocusDoc = pdimFocus;
        if (m_pFocusDoc)
            m_pFocusDoc->AddRef();
        if (m_pMgrSink)
            m_pMgrSink->OnSetFocus(pdimFocus, pPrev);
        if (pPrev)
            pPrev->Release();
        return S_OK;
    }
    STDMETHODIMP AssociateFocus(HWND, ITfDocumentMgr *, ITfDocumentMgr **pp) override { if (pp) *pp = NULL; return E_NOTIMPL; }
    STDMETHODIMP IsThreadFocus(BOOL *pf) override { if (pf) *pf = TRUE; return S_OK; }
    STDMETHODIMP GetFunctionProvider(REFCLSID, ITfFunctionProvider **pp) override { if (pp) *pp = NULL; return E_NOTIMPL; }
    STDMETHODIMP EnumFunctionProviders(IEnumTfFunctionProviders **pp) override { if (pp) *pp = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetGlobalCompartment(ITfCompartmentMgr **pp) override { if (pp) *pp = NULL; return E_NOTIMPL; }

    /* ITfSource */
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown *punk, DWORD *pdwCookie) override
    {
        if (!punk || !pdwCookie)
            return E_INVALIDARG;
        if (IsEqualIID(riid, IID_ITfThreadMgrEventSink))
        {
            if (m_pMgrSink) m_pMgrSink->Release();
            punk->QueryInterface(IID_ITfThreadMgrEventSink, (void **)&m_pMgrSink);
            *pdwCookie = 101;
            ++m_cThreadSinks;
            return S_OK;
        }
        if (IsEqualIID(riid, IID_ITfThreadFocusSink))
        {
            if (m_pFocusSink) m_pFocusSink->Release();
            punk->QueryInterface(IID_ITfThreadFocusSink, (void **)&m_pFocusSink);
            *pdwCookie = 102;
            ++m_cThreadSinks;
            return S_OK;
        }
        return CONNECT_E_CANNOTCONNECT;
    }
    STDMETHODIMP UnadviseSink(DWORD dwCookie) override
    {
        if (dwCookie == 101 && m_pMgrSink)
        {
            m_pMgrSink->Release();
            m_pMgrSink = NULL;
            --m_cThreadSinks;
            return S_OK;
        }
        if (dwCookie == 102 && m_pFocusSink)
        {
            m_pFocusSink->Release();
            m_pFocusSink = NULL;
            --m_cThreadSinks;
            return S_OK;
        }
        return CONNECT_E_NOCONNECTION;
    }

    /* ITfKeystrokeMgr */
    STDMETHODIMP AdviseKeyEventSink(TfClientId, ITfKeyEventSink *pSink, BOOL) override
    {
        if (m_pKeySink) m_pKeySink->Release();
        m_pKeySink = pSink;
        if (m_pKeySink) m_pKeySink->AddRef();
        return S_OK;
    }
    STDMETHODIMP UnadviseKeyEventSink(TfClientId) override
    {
        if (m_pKeySink)
        {
            m_pKeySink->Release();
            m_pKeySink = NULL;
        }
        return S_OK;
    }
    STDMETHODIMP GetForeground(CLSID *pclsid) override { if (pclsid) *pclsid = GUID_NULL; return S_OK; }
    STDMETHODIMP TestKeyDown(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP TestKeyUp(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP KeyDown(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP KeyUp(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP GetPreservedKey(ITfContext *, const TF_PRESERVEDKEY *, GUID *) override { return S_FALSE; }
    STDMETHODIMP IsPreservedKey(REFGUID, const TF_PRESERVEDKEY *, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP PreserveKey(TfClientId, REFGUID, const TF_PRESERVEDKEY *, const WCHAR *, ULONG) override { return S_OK; }
    STDMETHODIMP UnpreserveKey(REFGUID, const TF_PRESERVEDKEY *) override { return S_OK; }
    STDMETHODIMP SetPreservedKeyDescription(REFGUID, const WCHAR *, ULONG) override { return S_OK; }
    STDMETHODIMP GetPreservedKeyDescription(REFGUID, BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP SimulatePreservedKey(ITfContext *, REFGUID, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }

    /* ITfCompartmentMgr */
    STDMETHODIMP GetCompartment(REFGUID rguid, ITfCompartment **ppcomp) override
    {
        if (!ppcomp)
            return E_INVALIDARG;
        *ppcomp = NULL;
        if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE))
        {
            *ppcomp = m_pCompOpen;
            m_pCompOpen->AddRef();
            return S_OK;
        }
        if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION))
        {
            *ppcomp = m_pCompConv;
            m_pCompConv->AddRef();
            return S_OK;
        }
        return E_FAIL;
    }
    STDMETHODIMP ClearCompartment(TfClientId, REFGUID) override { return S_OK; }
    STDMETHODIMP EnumCompartments(IEnumGUID **pp) override { if (pp) *pp = NULL; return E_NOTIMPL; }

    /* ITfLangBarItemMgr */
    STDMETHODIMP EnumItems(IEnumTfLangBarItems **pp) override { if (pp) *pp = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetItem(REFGUID rguid, ITfLangBarItem **ppItem) override
    {
        if (!ppItem)
            return E_INVALIDARG;
        *ppItem = NULL;
        if (IsEqualGUID(rguid, GUID_LBI_INPUTMODE) && m_pInputModeItem)
        {
            *ppItem = m_pInputModeItem;
            m_pInputModeItem->AddRef();
            return S_OK;
        }
        return S_FALSE;
    }
    STDMETHODIMP AddItem(ITfLangBarItem *punk) override
    {
        if (!punk)
            return E_INVALIDARG;
        TF_LANGBARITEMINFO info;
        ZeroMemory(&info, sizeof(info));
        HRESULT hr = punk->GetInfo(&info);
        if (FAILED(hr))
            return hr;
        if (IsEqualGUID(info.guidItem, GUID_LBI_INPUTMODE))
        {
            if (m_pInputModeItem)
                return E_FAIL;
            m_pInputModeItem = punk;
            m_pInputModeItem->AddRef();
            ++m_cAddItem;
            return S_OK;
        }
        return S_OK;
    }
    STDMETHODIMP RemoveItem(ITfLangBarItem *punk) override
    {
        if (punk && punk == m_pInputModeItem)
        {
            m_pInputModeItem->Release();
            m_pInputModeItem = NULL;
            ++m_cRemoveItem;
            return S_OK;
        }
        return E_INVALIDARG;
    }
    STDMETHODIMP AdviseItemSink(ITfLangBarItemSink *, DWORD *, REFGUID) override { return E_NOTIMPL; }
    STDMETHODIMP UnadviseItemSink(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetItemFloatingRect(DWORD, REFGUID, RECT *) override { return E_NOTIMPL; }
    STDMETHODIMP GetItemsStatus(ULONG, const GUID *, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP GetItemNum(ULONG *pul) override { if (pul) *pul = m_pInputModeItem ? 1 : 0; return S_OK; }
    STDMETHODIMP GetItems(ULONG, ITfLangBarItem **, TF_LANGBARITEMINFO *, DWORD *, ULONG *pc) override
    {
        if (pc) *pc = 0;
        return S_OK;
    }
    STDMETHODIMP AdviseItemsSink(ULONG, ITfLangBarItemSink **, const GUID *, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP UnadviseItemsSink(ULONG, DWORD *) override { return E_NOTIMPL; }

    LONG m_cRefs;
    ITfKeyEventSink *m_pKeySink;
    ITfThreadFocusSink *m_pFocusSink;
    ITfThreadMgrEventSink *m_pMgrSink;
    ITfDocumentMgr *m_pFocusDoc;
    ITfLangBarItem *m_pInputModeItem;
    CMockCompartment *m_pCompOpen;
    CMockCompartment *m_pCompConv;
    ULONG m_cAddItem;
    ULONG m_cRemoveItem;
    ULONG m_cThreadSinks;
    DWORD m_dwNextCookie;
};

static ULONG
CountModeCompositions(_In_ ITfContext *pContext)
{
    ITfContextComposition *pCtxComp = NULL;
    IEnumITfCompositionView *pEnum = NULL;
    ITfCompositionView *pView = NULL;
    ULONG cFetched = 0, cViews = 0;

    if (FAILED(pContext->QueryInterface(IID_ITfContextComposition, (void **)&pCtxComp)) || !pCtxComp)
        return (ULONG)-1;
    if (SUCCEEDED(pCtxComp->EnumCompositions(&pEnum)) && pEnum)
    {
        while (pEnum->Next(1, &pView, &cFetched) == S_OK && cFetched)
        {
            ++cViews;
            pView->Release();
        }
        pEnum->Release();
    }
    pCtxComp->Release();
    return cViews;
}

static BOOL
CreateTipFromModule(
    _In_ HMODULE hMod,
    _In_ REFCLSID rclsid,
    _Outptr_ ITfTextInputProcessor **ppTip)
{
    FN_DLLGETCLASSOBJECT pfnGetClass = (FN_DLLGETCLASSOBJECT)GetProcAddress(hMod, "DllGetClassObject");
    IClassFactory *pFactory = NULL;
    HRESULT hr;

    *ppTip = NULL;
    if (!pfnGetClass)
        return FALSE;
    hr = pfnGetClass(rclsid, IID_IClassFactory, (void **)&pFactory);
    if (FAILED(hr) || !pFactory)
        return FALSE;
    hr = pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)ppTip);
    pFactory->Release();
    return SUCCEEDED(hr) && *ppTip != NULL;
}

static void
CheckButtonState(
    _In_ ITfLangBarItem *pItem,
    _In_ LPCWSTR pszExpectedText,
    _In_ BOOL bExpectIcon,
    _In_ LPCSTR pszLabel)
{
    ITfLangBarItemButton *pBtn = NULL;
    BSTR bstrText = NULL;
    BSTR bstrTip = NULL;
    HICON hIcon = NULL;
    DWORD dwStatus = 0xFFFFFFFF;
    HRESULT hr;

    hr = pItem->QueryInterface(IID_ITfLangBarItemButton, (void **)&pBtn);
    ok(SUCCEEDED(hr) && pBtn != NULL, "%s: QI ITfLangBarItemButton failed 0x%08lx\n", pszLabel, hr);
    if (!pBtn)
        return;

    ok_hr(pBtn->GetStatus(&dwStatus), S_OK);
    ok((dwStatus & TF_LBI_STATUS_HIDDEN) == 0, "%s: unexpected hidden status 0x%lx\n", pszLabel, dwStatus);

    hr = pBtn->GetText(&bstrText);
    ok(SUCCEEDED(hr) && bstrText != NULL, "%s: GetText failed 0x%08lx\n", pszLabel, hr);
    if (bstrText)
    {
        ok(wcscmp(bstrText, pszExpectedText) == 0,
           "%s: GetText got '%ls', expected '%ls'\n", pszLabel, bstrText, pszExpectedText);
        SysFreeString(bstrText);
    }

    hr = pBtn->GetTooltipString(&bstrTip);
    ok(SUCCEEDED(hr) && bstrTip != NULL && bstrTip[0] != UNICODE_NULL,
       "%s: GetTooltipString failed 0x%08lx\n", pszLabel, hr);
    if (bstrTip)
        SysFreeString(bstrTip);

    if (bExpectIcon)
    {
        hr = pBtn->GetIcon(&hIcon);
        ok(SUCCEEDED(hr) && hIcon != NULL, "%s: GetIcon failed 0x%08lx\n", pszLabel, hr);
        if (hIcon)
        {
            ICONINFO ii;
            ZeroMemory(&ii, sizeof(ii));
            ok(GetIconInfo(hIcon, &ii) != FALSE, "%s: GetIconInfo failed\n", pszLabel);
            if (ii.hbmColor) DeleteObject(ii.hbmColor);
            if (ii.hbmMask) DeleteObject(ii.hbmMask);
            ok(DestroyIcon(hIcon) != FALSE, "%s: DestroyIcon failed\n", pszLabel);
        }
    }

    pBtn->Release();
}

static void
TapShift(ITfKeyEventSink *pKeySink, ITfContext *pCtx)
{
    BOOL fEaten = FALSE;
    BYTE keys[256], orig[256];
    GetKeyboardState(orig);
    ZeroMemory(keys, sizeof(keys));
    keys[VK_SHIFT] = 0x80;
    SetKeyboardState(keys);
    pKeySink->OnKeyDown(pCtx, VK_SHIFT, 1, &fEaten);
    keys[VK_SHIFT] = 0;
    SetKeyboardState(keys);
    pKeySink->OnKeyUp(pCtx, VK_SHIFT, 0xC0000001L, &fEaten);
    SetKeyboardState(orig);
}

struct REENTRANT_CTX
{
    ITfTextInputProcessor *pTip;
    CMockThreadMgr *pMgr;
    int mode; /* 1 = external conv write on first update, 2 = deactivate on first update */
    BOOL bFired;
};

static void
ReentrantUpdateHook(CMockLangBarSink *pSelf, DWORD dwFlags, void *pCtx)
{
    REENTRANT_CTX *ctx = static_cast<REENTRANT_CTX *>(pCtx);
    UNREFERENCED_PARAMETER(pSelf);
    UNREFERENCED_PARAMETER(dwFlags);
    if (!ctx || ctx->bFired)
        return;
    ctx->bFired = TRUE;
    if (ctx->mode == 1)
        ctx->pMgr->m_pCompConv->ExternalSetI4(TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_FULLSHAPE);
    else if (ctx->mode == 2)
        ctx->pTip->Deactivate();
}

static void
RunMockModeAndCompartmentTests(
    _In_ HMODULE hMod,
    _In_ REFCLSID rclsid,
    _In_ REFGUID rguidToggle,
    _In_opt_ FN_DLLCANUNLOADNOW pfnCanUnload)
{
    ITfThreadMgr *pRealTm = NULL;
    ITfDocumentMgr *pRealDoc = NULL;
    ITfContext *pRealCtx = NULL;
    CTestStore *pStore = NULL;
    TfEditCookie ecStore = 0;
    TfClientId realTid = 0;
    TfClientId testTid = 1;

    /* Create a real document/context on real msctf so composition/keystroke paths run for real */
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER,
                                   IID_ITfThreadMgr, (void **)&pRealTm)) && pRealTm)
    {
        if (SUCCEEDED(pRealTm->Activate(&realTid)))
        {
            testTid = realTid ? realTid : 1;
            if (SUCCEEDED(pRealTm->CreateDocumentMgr(&pRealDoc)) && pRealDoc)
            {
                pStore = new CTestStore(L"");
                if (SUCCEEDED(pRealDoc->CreateContext(realTid, 0, static_cast<ITextStoreACP *>(pStore),
                                                      &pRealCtx, &ecStore)))
                {
                    pRealDoc->Push(pRealCtx);
                }
            }
        }
    }

    /* 1. Default initialization when compartments are unset (VT_EMPTY) */
    {
        CMockThreadMgr *pMgr = new CMockThreadMgr();
        ITfTextInputProcessor *pTip = NULL;
        ok(CreateTipFromModule(hMod, rclsid, &pTip), "1: CreateTip failed\n");
        if (pTip)
        {
            ok_hr(pTip->Activate(pMgr, testTid), S_OK);
            ok(pMgr->m_pCompOpen->HasValue() && pMgr->m_pCompOpen->ValueI4() == 1,
               "1: OPENCLOSE not initialized to 1 (vt_has=%d val=%ld)\n",
               pMgr->m_pCompOpen->HasValue(), pMgr->m_pCompOpen->ValueI4());
            ok(pMgr->m_pCompOpen->m_cSetCalls == 1,
               "1: OPENCLOSE write count=%lu expected 1\n", pMgr->m_pCompOpen->m_cSetCalls);
            ok(pMgr->m_pCompConv->HasValue() &&
               (pMgr->m_pCompConv->ValueI4() & TF_CONVERSIONMODE_NATIVE) != 0,
               "1: CONVERSION missing NATIVE (vt_has=%d val=0x%lx)\n",
               pMgr->m_pCompConv->HasValue(), (unsigned long)pMgr->m_pCompConv->ValueI4());
            ok(pMgr->m_pCompConv->m_cSetCalls == 1,
               "1: CONVERSION write count=%lu expected 1\n", pMgr->m_pCompConv->m_cSetCalls);
            ok(pMgr->m_pCompOpen->ActiveSinkCount() == 1,
               "1: OPENCLOSE sink count=%lu\n", pMgr->m_pCompOpen->ActiveSinkCount());
            ok(pMgr->m_pCompConv->ActiveSinkCount() == 1,
               "1: CONVERSION sink count=%lu\n", pMgr->m_pCompConv->ActiveSinkCount());
            ok(pMgr->m_cAddItem == 1 && pMgr->m_pInputModeItem != NULL,
               "1: GUID_LBI_INPUTMODE button not added (add=%lu)\n", pMgr->m_cAddItem);

            if (pMgr->m_pInputModeItem)
            {
                TF_LANGBARITEMINFO info;
                ZeroMemory(&info, sizeof(info));
                ok_hr(pMgr->m_pInputModeItem->GetInfo(&info), S_OK);
                ok(IsEqualCLSID(info.clsidService, rclsid), "1: info.clsidService mismatch\n");
                ok(IsEqualGUID(info.guidItem, GUID_LBI_INPUTMODE), "1: info.guidItem mismatch\n");
                ok((info.dwStyle & (TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY)) ==
                   (TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY),
                   "1: unexpected dwStyle 0x%lx\n", info.dwStyle);
                CheckButtonState(pMgr->m_pInputModeItem, L"中", TRUE, "1-default");
            }

            ok_hr(pTip->Deactivate(), S_OK);
            ok(pMgr->m_cRemoveItem == 1 && pMgr->m_pInputModeItem == NULL,
               "1: button not removed on Deactivate (remove=%lu)\n", pMgr->m_cRemoveItem);
            ok(pMgr->m_pCompOpen->ActiveSinkCount() == 0,
               "1: OPENCLOSE sink leaked\n");
            ok(pMgr->m_pCompConv->ActiveSinkCount() == 0,
               "1: CONVERSION sink leaked\n");
            pTip->Release();
        }
        pMgr->Release();
        if (pfnCanUnload)
            ok_hr(pfnCanUnload(), S_OK);
    }

    /* 2. Exhaustive pre-initialized (OPEN, CONV) preservation on Activate() — NEVER clobber! */
    {
        static const struct {
            LONG initOpen;
            LONG initConv;
            LPCWSTR expectText;
            BOOL expectEatA;
            LPCSTR label;
        } cases[] = {
            { 0, 9, L"英", FALSE, "2-preset(0,9)" },
            { 1, 8, L"英", FALSE, "2-preset(1,8)" },
            { 0, 8, L"英", FALSE, "2-preset(0,8)" },
            { 1, 9, L"中", TRUE,  "2-preset(1,9)" },
        };

        for (size_t i = 0; i < _countof(cases); ++i)
        {
            CMockThreadMgr *pMgr = new CMockThreadMgr();
            ITfTextInputProcessor *pTip = NULL;
            pMgr->m_pCompOpen->PresetI4(cases[i].initOpen);
            pMgr->m_pCompConv->PresetI4(cases[i].initConv);
            pMgr->m_pCompOpen->m_cSetCalls = 0;
            pMgr->m_pCompConv->m_cSetCalls = 0;

            if (CreateTipFromModule(hMod, rclsid, &pTip))
            {
                ok_hr(pTip->Activate(pMgr, testTid), S_OK);
                ok(pMgr->m_pCompOpen->ValueI4() == cases[i].initOpen,
                   "%s: Activate clobbered OPEN to %ld\n", cases[i].label, pMgr->m_pCompOpen->ValueI4());
                ok(pMgr->m_pCompConv->ValueI4() == cases[i].initConv,
                   "%s: Activate clobbered CONV to 0x%lx\n", cases[i].label, (unsigned long)pMgr->m_pCompConv->ValueI4());
                ok(pMgr->m_pCompOpen->m_cSetCalls == 0,
                   "%s: Activate unexpectedly wrote OPEN (%lu)\n", cases[i].label, pMgr->m_pCompOpen->m_cSetCalls);
                ok(pMgr->m_pCompConv->m_cSetCalls == 0,
                   "%s: Activate unexpectedly wrote CONV (%lu)\n", cases[i].label, pMgr->m_pCompConv->m_cSetCalls);

                if (pMgr->m_pInputModeItem)
                    CheckButtonState(pMgr->m_pInputModeItem, cases[i].expectText, FALSE, cases[i].label);

                if (pMgr->m_pKeySink && pRealCtx)
                {
                    BOOL fEat = FALSE;
                    ok_hr(pMgr->m_pKeySink->OnTestKeyDown(pRealCtx, 'A', 1, &fEat), S_OK);
                    ok(fEat == cases[i].expectEatA,
                       "%s: OnTestKeyDown('A')=%d expected %d\n", cases[i].label, fEat, cases[i].expectEatA);
                }

                ok_hr(pTip->Deactivate(), S_OK);
                pTip->Release();
            }
            pMgr->Release();
        }
    }

    /* 2b. A failed read or an unexpected type must not initialize that setting. */
    {
        enum ReadState { Unset, ReadError, WrongType };
        static const struct {
            ReadState open;
            ReadState conversion;
            LPCSTR label;
        } cases[] = {
            { ReadError, ReadError, "2b-failread(both)" },
            { ReadError, Unset,     "2b-failread(open)" },
            { Unset,     ReadError, "2b-failread(conv)" },
            { WrongType, WrongType, "2c-bstr(both)" },
            { WrongType, Unset,     "2c-bstr(open)" },
            { Unset,     WrongType, "2c-bstr(conv)" },
        };
        static const LONG defaults[] = { 1, TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_SYMBOL };
        static const LONG presets[] = { 0, 8 };
        static const LPCSTR names[] = { "OPEN", "CONV" };
        static const LPCWSTR strings[] = { L"keep-open", L"keep-conv" };

        for (size_t i = 0; i < _countof(cases); ++i)
        {
            CMockThreadMgr *pMgr = new CMockThreadMgr();
            ITfTextInputProcessor *pTip = NULL;
            CMockCompartment *comps[] = { pMgr->m_pCompOpen, pMgr->m_pCompConv };
            const ReadState states[] = { cases[i].open, cases[i].conversion };

            for (size_t j = 0; j < _countof(comps); ++j)
            {
                if (states[j] == ReadError)
                {
                    comps[j]->PresetI4(presets[j]);
                    comps[j]->m_bFailGet = TRUE;
                }
                else if (states[j] == WrongType)
                {
                    ok(comps[j]->PresetBstr(strings[j]), "%s: %s preset failed\n", cases[i].label, names[j]);
                }
            }

            ok(CreateTipFromModule(hMod, rclsid, &pTip), "%s: CreateTip failed\n", cases[i].label);
            if (pTip)
            {
                ok_hr(pTip->Activate(pMgr, testTid), S_OK);
                for (size_t j = 0; j < _countof(comps); ++j)
                {
                    CMockCompartment *comp = comps[j];
                    const ULONG writes = states[j] == Unset ? 1 : 0;
                    ok(comp->m_cSetCalls == writes, "%s: %s writes %lu, expected %lu\n",
                       cases[i].label, names[j], comp->m_cSetCalls, writes);
                    if (states[j] == WrongType)
                    {
                        ok(comp->ValueType() == VT_BSTR && comp->ValueBstr() &&
                           wcscmp(comp->ValueBstr(), strings[j]) == 0,
                           "%s: %s VT_BSTR changed\n", cases[i].label, names[j]);
                    }
                    else
                    {
                        const LONG expected = states[j] == Unset ? defaults[j] : presets[j];
                        ok(comp->ValueI4() == expected, "%s: %s value %ld, expected %ld\n",
                           cases[i].label, names[j], comp->ValueI4(), expected);
                    }
                }

                pMgr->m_pCompOpen->FireChange();
                pMgr->m_pCompConv->FireChange();
                for (size_t j = 0; j < _countof(comps); ++j)
                    ok(comps[j]->m_cSetCalls == (states[j] == Unset ? 1UL : 0UL),
                       "%s: OnChange %s writes %lu\n", cases[i].label, names[j], comps[j]->m_cSetCalls);

                ok_hr(pTip->Deactivate(), S_OK);
                pTip->Release();
            }
            pMgr->Release();
            if (pfnCanUnload)
                ok_hr(pfnCanUnload(), S_OK);
        }
    }

    /* 3. Independent external writes, Shift, Ctrl+Space, OnClick, InitMenu/OnMenuSelect, and focus */
    {
        CMockThreadMgr *pMgr = new CMockThreadMgr();
        ITfTextInputProcessor *pTip = NULL;
        CMockLangBarSink *pLbSink = new CMockLangBarSink();
        DWORD dwLbCookie = TF_INVALID_COOKIE;

        pMgr->m_pCompOpen->PresetI4(1);
        pMgr->m_pCompConv->PresetI4(TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_FULLSHAPE | TF_CONVERSIONMODE_SYMBOL);

        if (CreateTipFromModule(hMod, rclsid, &pTip))
        {
            ok_hr(pTip->Activate(pMgr, testTid), S_OK);
            ITfSource *pBtnSrc = NULL;
            ITfLangBarItemButton *pBtn = NULL;
            if (pMgr->m_pInputModeItem)
            {
                pMgr->m_pInputModeItem->QueryInterface(IID_ITfSource, (void **)&pBtnSrc);
                pMgr->m_pInputModeItem->QueryInterface(IID_ITfLangBarItemButton, (void **)&pBtn);
                if (pBtnSrc)
                    ok_hr(pBtnSrc->AdviseSink(IID_ITfLangBarItemSink, pLbSink, &dwLbCookie), S_OK);
            }

            /* 3a. External OPENCLOSE=0 preserves CONV bits (0x409) and shows '英' */
            pMgr->m_pCompConv->m_cSetCalls = 0;
            pLbSink->m_cUpdates = 0;
            pMgr->m_pCompOpen->ExternalSetI4(0);
            ok(pMgr->m_pCompConv->ValueI4() == 0x409,
               "3a: closing clobbered CONV to 0x%lx\n", (unsigned long)pMgr->m_pCompConv->ValueI4());
            ok(pMgr->m_pCompConv->m_cSetCalls == 0,
               "3a: closing unexpectedly wrote CONV\n");
            ok(pLbSink->m_cUpdates >= 1, "3a: LangBar sink not updated on OPEN=0\n");
            if (pMgr->m_pInputModeItem)
                CheckButtonState(pMgr->m_pInputModeItem, L"英", TRUE, "3a-closed");

            /* 3b. External CONVERSION=0x408 while closed keeps OPEN=0 */
            pMgr->m_pCompOpen->m_cSetCalls = 0;
            pMgr->m_pCompConv->ExternalSetI4(0x408);
            ok(pMgr->m_pCompOpen->ValueI4() == 0 && pMgr->m_pCompOpen->m_cSetCalls == 0,
               "3b: CONV write while closed altered OPEN (%ld, writes=%lu)\n",
               pMgr->m_pCompOpen->ValueI4(), pMgr->m_pCompOpen->m_cSetCalls);

            /* 3c. External OPENCLOSE=1 keeps CONV=0x408 (EN) -> still '英' */
            pMgr->m_pCompConv->m_cSetCalls = 0;
            pMgr->m_pCompOpen->ExternalSetI4(1);
            ok(pMgr->m_pCompConv->ValueI4() == 0x408 && pMgr->m_pCompConv->m_cSetCalls == 0,
               "3c: reopen clobbered CONV (0x%lx)\n", (unsigned long)pMgr->m_pCompConv->ValueI4());
            if (pMgr->m_pInputModeItem)
                CheckButtonState(pMgr->m_pInputModeItem, L"英", FALSE, "3c-reopen-en");

            /* 3d. Shift tap toggles 0x408 -> 0x409 (preserving non-NATIVE bits) without touching OPEN */
            if (pMgr->m_pKeySink && pRealCtx)
            {
                pMgr->m_pCompOpen->m_cSetCalls = 0;
                pLbSink->m_cUpdates = 0;
                TapShift(pMgr->m_pKeySink, pRealCtx);
                ok(pMgr->m_pCompConv->ValueI4() == 0x409,
                   "3d: Shift did not preserve bits / set NATIVE (0x%lx)\n",
                   (unsigned long)pMgr->m_pCompConv->ValueI4());
                ok(pMgr->m_pCompOpen->m_cSetCalls == 0, "3d: Shift unexpectedly wrote OPEN\n");
                ok(pLbSink->m_cUpdates >= 1, "3d: Shift did not notify LangBar\n");
                if (pMgr->m_pInputModeItem)
                    CheckButtonState(pMgr->m_pInputModeItem, L"中", TRUE, "3d-shift-cn");
            }

            /* 3e. Ctrl+Space toggles 0x409 -> 0x408; when closed, opens IME preserving CONV */
            if (pMgr->m_pKeySink && pRealCtx)
            {
                BOOL fEat = FALSE;
                pMgr->m_pCompOpen->m_cSetCalls = 0;
                ok_hr(pMgr->m_pKeySink->OnPreservedKey(pRealCtx, rguidToggle, &fEat), S_OK);
                ok(fEat && pMgr->m_pCompConv->ValueI4() == 0x408 && pMgr->m_pCompOpen->m_cSetCalls == 0,
                   "3e: Ctrl+Space failed (eat=%d conv=0x%lx openWrites=%lu)\n",
                   fEat, (unsigned long)pMgr->m_pCompConv->ValueI4(), pMgr->m_pCompOpen->m_cSetCalls);
                if (pMgr->m_pInputModeItem)
                    CheckButtonState(pMgr->m_pInputModeItem, L"英", FALSE, "3e-ctrlspace-en");

                /* Close while CONV=0x409, then Ctrl+Space should reopen preserving 0x409 */
                pMgr->m_pCompConv->ExternalSetI4(0x409);
                pMgr->m_pCompOpen->ExternalSetI4(0);
                pMgr->m_pCompConv->m_cSetCalls = 0;
                fEat = FALSE;
                ok_hr(pMgr->m_pKeySink->OnPreservedKey(pRealCtx, rguidToggle, &fEat), S_OK);
                ok(fEat && pMgr->m_pCompOpen->ValueI4() == 1 && pMgr->m_pCompConv->ValueI4() == 0x409,
                   "3e: Ctrl+Space reopen failed (eat=%d open=%ld conv=0x%lx)\n",
                   fEat, pMgr->m_pCompOpen->ValueI4(), (unsigned long)pMgr->m_pCompConv->ValueI4());
                if (pMgr->m_pInputModeItem)
                    CheckButtonState(pMgr->m_pInputModeItem, L"中", FALSE, "3e-ctrlspace-reopen");
            }

            /* 3f. Language Bar OnClick(LEFT) & InitMenu/OnMenuSelect */
            if (pBtn)
            {
                POINT pt = { 10, 10 };
                RECT rc = { 0, 0, 24, 24 };
                pMgr->m_pCompOpen->m_cSetCalls = 0;
                ok_hr(pBtn->OnClick(TF_LBI_CLK_LEFT, pt, &rc), S_OK);
                ok(pMgr->m_pCompConv->ValueI4() == 0x408 && pMgr->m_pCompOpen->m_cSetCalls == 0,
                   "3f: OnClick CN->EN failed (conv=0x%lx)\n", (unsigned long)pMgr->m_pCompConv->ValueI4());
                CheckButtonState(pMgr->m_pInputModeItem, L"英", FALSE, "3f-click-en");

                /* Close IME while EN (0, 0x408), then OnClick opens IME and switches to CN (1, 0x409) */
                pMgr->m_pCompOpen->ExternalSetI4(0);
                ok_hr(pBtn->OnClick(TF_LBI_CLK_LEFT, pt, &rc), S_OK);
                ok(pMgr->m_pCompOpen->ValueI4() == 1 && pMgr->m_pCompConv->ValueI4() == 0x409,
                   "3f: OnClick closed->open CN failed (open=%ld conv=0x%lx)\n",
                   pMgr->m_pCompOpen->ValueI4(), (unsigned long)pMgr->m_pCompConv->ValueI4());
                CheckButtonState(pMgr->m_pInputModeItem, L"中", FALSE, "3f-click-open-cn");

                /* Menu inspection & selection */
                CMockMenu *pMenu = new CMockMenu();
                ok_hr(pBtn->InitMenu(pMenu), S_OK);
                ok(pMenu->m_cItems >= 2, "3f: InitMenu added %lu items\n", pMenu->m_cItems);
                if (pMenu->m_cItems >= 1)
                {
                    ok_hr(pBtn->OnMenuSelect(pMenu->m_items[0].uId), S_OK);
                    ok(pMgr->m_pCompConv->ValueI4() == 0x408,
                       "3f: OnMenuSelect toggle failed (conv=0x%lx)\n",
                       (unsigned long)pMgr->m_pCompConv->ValueI4());
                }
                pMenu->Release();
            }

            /* 3g. Mid-composition external OPEN=0 cancels composition & preserves CONV; CONV=0x408 commits raw */
            if (pMgr->m_pKeySink && pRealCtx && pStore && pRealDoc)
            {
                BOOL fEat = FALSE;
                TS_TEXTCHANGE tc;
                pMgr->SetFocus(pRealDoc);
                pMgr->m_pCompOpen->ExternalSetI4(1);
                pMgr->m_pCompConv->ExternalSetI4(0x409);
                pStore->SetText(0, 0, lstrlenW(pStore->Text()), L"", 0, &tc);
                pStore->m_selection.acpStart = 0;
                pStore->m_selection.acpEnd = 0;
                pMgr->m_pKeySink->OnKeyDown(pRealCtx, 'N', 1, &fEat);
                pMgr->m_pKeySink->OnKeyDown(pRealCtx, 'I', 1, &fEat);
                ok_wstr(pStore->Text(), L"ni");
                ok_long(CountModeCompositions(pRealCtx), 1);

                pMgr->m_pCompOpen->ExternalSetI4(0);
                ok_wstr(pStore->Text(), L"");
                ok_long(CountModeCompositions(pRealCtx), 0);
                ok(pMgr->m_pCompConv->ValueI4() == 0x409, "3g: cancel on close wiped CONV\n");

                pMgr->m_pCompOpen->ExternalSetI4(1);
                pMgr->m_pKeySink->OnKeyDown(pRealCtx, 'N', 1, &fEat);
                pMgr->m_pKeySink->OnKeyDown(pRealCtx, 'I', 1, &fEat);
                ok_wstr(pStore->Text(), L"ni");
                pMgr->m_pCompConv->ExternalSetI4(0x408);
                ok_wstr(pStore->Text(), L"ni");
                ok_long(CountModeCompositions(pRealCtx), 0);
                ok(pMgr->m_pCompOpen->ValueI4() == 1, "3g: CONV switch altered OPEN\n");
            }

            /* 3h. Focus switch refreshes LangBar sink without clobbering state */
            if (pMgr->m_pFocusSink)
            {
                pLbSink->m_cUpdates = 0;
                pMgr->m_pFocusSink->OnKillThreadFocus();
                pMgr->m_pFocusSink->OnSetThreadFocus();
                ok(pLbSink->m_cUpdates >= 1, "3h: OnSetThreadFocus did not refresh LangBar\n");
            }

            /* 3i. SetValue failure keeps state consistent with compartment */
            if (pBtn)
            {
                POINT pt = { 0, 0 };
                RECT rc = { 0, 0, 16, 16 };
                pMgr->m_pCompOpen->ExternalSetI4(1);
                pMgr->m_pCompConv->ExternalSetI4(0x409);
                pMgr->m_pCompConv->m_bFailSet = TRUE;
                pBtn->OnClick(TF_LBI_CLK_LEFT, pt, &rc);
                pMgr->m_pCompConv->m_bFailSet = FALSE;
                ok(pMgr->m_pCompConv->ValueI4() == 0x409, "3i: compartment unexpectedly changed on failed SetValue\n");
                CheckButtonState(pMgr->m_pInputModeItem, L"中", FALSE, "3i-setvalue-fail-rollback");
            }

            /* 3j. Duplicate OnChange notifications are idempotent */
            {
                pMgr->m_pCompOpen->ExternalSetI4(1);
                pMgr->m_pCompConv->ExternalSetI4(0x409);
                pLbSink->m_cUpdates = 0;
                pMgr->m_pCompOpen->FireChange();
                pMgr->m_pCompConv->FireChange();
                ok(pMgr->m_pCompOpen->ValueI4() == 1 && pMgr->m_pCompConv->ValueI4() == 0x409,
                   "3j: duplicate OnChange mutated state\n");
            }

            /* 3k. Reentrant external write during OnUpdate converges cleanly */
            if (pBtn)
            {
                REENTRANT_CTX rctx = { pTip, pMgr, 1, FALSE };
                POINT pt = { 0, 0 };
                RECT rc = { 0, 0, 16, 16 };
                pLbSink->m_pfnHook = ReentrantUpdateHook;
                pLbSink->m_pHookCtx = &rctx;
                pBtn->OnClick(TF_LBI_CLK_LEFT, pt, &rc);
                pLbSink->m_pfnHook = NULL;
                ok(rctx.bFired, "3k: reentrant hook did not fire\n");
                ok(pMgr->m_pCompConv->ValueI4() == (TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_FULLSHAPE),
                   "3k: reentrant write did not converge (0x%lx)\n",
                   (unsigned long)pMgr->m_pCompConv->ValueI4());
                CheckButtonState(pMgr->m_pInputModeItem, L"中", FALSE, "3k-reentrant-write");
            }

            /* 3l. Reentrant Deactivate() during OnUpdate detaches button safely without UAF */
            if (pBtn)
            {
                REENTRANT_CTX rctx = { pTip, pMgr, 2, FALSE };
                POINT pt = { 0, 0 };
                RECT rc = { 0, 0, 16, 16 };
                DWORD dwStatus = 0;
                pLbSink->m_pfnHook = ReentrantUpdateHook;
                pLbSink->m_pHookCtx = &rctx;
                pBtn->OnClick(TF_LBI_CLK_LEFT, pt, &rc);
                pLbSink->m_pfnHook = NULL;
                ok(rctx.bFired, "3l: reentrant deactivate hook did not fire\n");
                ok_hr(pBtn->GetStatus(&dwStatus), S_OK);
                ok((dwStatus & TF_LBI_STATUS_HIDDEN) != 0, "3l: detached button not hidden (0x%lx)\n", dwStatus);
                ok_hr(pBtn->OnClick(TF_LBI_CLK_LEFT, pt, &rc), S_OK);
            }

            if (pBtnSrc && dwLbCookie != TF_INVALID_COOKIE)
                pBtnSrc->UnadviseSink(dwLbCookie);
            if (pBtnSrc) pBtnSrc->Release();
            if (pBtn) pBtn->Release();
            pTip->Deactivate();
            pTip->Release();
        }
        pLbSink->Release();
        pMgr->Release();
        if (pfnCanUnload)
            ok_hr(pfnCanUnload(), S_OK);
    }

    if (pRealDoc)
    {
        pRealDoc->Pop(TF_POPF_ALL);
        pRealDoc->Release();
    }
    if (pRealCtx) pRealCtx->Release();
    if (pStore) pStore->Release();
    if (pRealTm)
    {
        pRealTm->Deactivate();
        pRealTm->Release();
    }
}

class CRealMsctfThreadMgrProxy final
    : public ITfThreadMgr
    , public ITfKeystrokeMgr
{
public:
    explicit CRealMsctfThreadMgrProxy(ITfThreadMgr *pReal)
        : m_cRefs(1), m_pReal(pReal)
    {
        m_pReal->AddRef();
    }

    ~CRealMsctfThreadMgrProxy()
    {
        m_pReal->Release();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfThreadMgr))
        {
            *ppv = static_cast<ITfThreadMgr *>(this);
            AddRef();
            return S_OK;
        }
        if (IsEqualIID(riid, IID_ITfKeystrokeMgr))
        {
            *ppv = static_cast<ITfKeystrokeMgr *>(this);
            AddRef();
            return S_OK;
        }
        /* Delegate ITfCompartmentMgr, ITfLangBarItemMgr, ITfSource directly to real msctf ThreadMgr */
        return m_pReal->QueryInterface(riid, ppv);
    }

    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG c = (ULONG)InterlockedDecrement(&m_cRefs);
        if (!c)
            delete this;
        return c;
    }

    /* ITfThreadMgr -> delegate directly to real msctf */
    STDMETHODIMP Activate(TfClientId *ptid) override { return m_pReal->Activate(ptid); }
    STDMETHODIMP Deactivate() override { return m_pReal->Deactivate(); }
    STDMETHODIMP CreateDocumentMgr(ITfDocumentMgr **ppdim) override { return m_pReal->CreateDocumentMgr(ppdim); }
    STDMETHODIMP EnumDocumentMgrs(IEnumTfDocumentMgrs **ppEnum) override { return m_pReal->EnumDocumentMgrs(ppEnum); }
    STDMETHODIMP GetFocus(ITfDocumentMgr **ppdimFocus) override { return m_pReal->GetFocus(ppdimFocus); }
    STDMETHODIMP SetFocus(ITfDocumentMgr *pdimFocus) override { return m_pReal->SetFocus(pdimFocus); }
    STDMETHODIMP AssociateFocus(HWND h, ITfDocumentMgr *p, ITfDocumentMgr **pp) override { return m_pReal->AssociateFocus(h, p, pp); }
    STDMETHODIMP IsThreadFocus(BOOL *pf) override { return m_pReal->IsThreadFocus(pf); }
    STDMETHODIMP GetFunctionProvider(REFCLSID r, ITfFunctionProvider **pp) override { return m_pReal->GetFunctionProvider(r, pp); }
    STDMETHODIMP EnumFunctionProviders(IEnumTfFunctionProviders **pp) override { return m_pReal->EnumFunctionProviders(pp); }
    STDMETHODIMP GetGlobalCompartment(ITfCompartmentMgr **pp) override { return m_pReal->GetGlobalCompartment(pp); }

    /* ITfKeystrokeMgr -> allow direct Activate without registry ActivateLanguageProfile */
    STDMETHODIMP AdviseKeyEventSink(TfClientId, ITfKeyEventSink *, BOOL) override { return S_OK; }
    STDMETHODIMP UnadviseKeyEventSink(TfClientId) override { return S_OK; }
    STDMETHODIMP GetForeground(CLSID *pclsid) override { if (pclsid) *pclsid = GUID_NULL; return S_OK; }
    STDMETHODIMP TestKeyDown(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP TestKeyUp(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP KeyDown(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP KeyUp(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP GetPreservedKey(ITfContext *, const TF_PRESERVEDKEY *, GUID *) override { return S_FALSE; }
    STDMETHODIMP IsPreservedKey(REFGUID, const TF_PRESERVEDKEY *, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP PreserveKey(TfClientId, REFGUID, const TF_PRESERVEDKEY *, const WCHAR *, ULONG) override { return S_OK; }
    STDMETHODIMP UnpreserveKey(REFGUID, const TF_PRESERVEDKEY *) override { return S_OK; }
    STDMETHODIMP SetPreservedKeyDescription(REFGUID, const WCHAR *, ULONG) override { return S_OK; }
    STDMETHODIMP GetPreservedKeyDescription(REFGUID, BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP SimulatePreservedKey(ITfContext *, REFGUID, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }

private:
    LONG m_cRefs;
    ITfThreadMgr *m_pReal;
};

static void
RunRealMsctfIntegration(
    _In_ HMODULE hMod,
    _In_ REFCLSID rclsid,
    _In_opt_ FN_DLLCANUNLOADNOW pfnCanUnload)
{
    ITfThreadMgr *pTm = NULL;
    CRealMsctfThreadMgrProxy *pProxy = NULL;
    ITfCompartmentMgr *pCm = NULL;
    ITfLangBarItemMgr *pLbm = NULL;
    ITfTextInputProcessor *pTip = NULL;
    ITfLangBarItem *pItem = NULL;
    ITfCompartment *pOpen = NULL;
    ITfCompartment *pConv = NULL;
    TfClientId tid = 0;
    VARIANT var;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER,
                          IID_ITfThreadMgr, (void **)&pTm);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !pTm)
        return;

    hr = pTm->Activate(&tid);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        pTm->Release();
        return;
    }

    pProxy = new CRealMsctfThreadMgrProxy(pTm);
    ok_hr(pTm->QueryInterface(IID_ITfCompartmentMgr, (void **)&pCm), S_OK);

    /* Do NOT hold an external ITfLangBarItemMgr reference across Activate() so we verify
     * that the TIP itself retains ITfLangBarItemMgr (keeping CLangBarItemMgr and its
     * CTipInputModeIndicator tray bridge alive on threads with no external LangBar client). */
    if (pProxy && pCm && CreateTipFromModule(hMod, rclsid, &pTip))
    {
        ok_hr(pCm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &pOpen), S_OK);
        ok_hr(pCm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &pConv), S_OK);

        /* Pre-seed (OPEN=0, CONV=9) on real msctf ThreadMgr before Activate() */
        if (pOpen && pConv)
        {
            VariantInit(&var);
            var.vt = VT_I4;
            var.lVal = 0;
            ok_hr(pOpen->SetValue(tid, &var), S_OK);
            var.lVal = 9;
            ok_hr(pConv->SetValue(tid, &var), S_OK);
        }

        ok_hr(pTip->Activate(pProxy, tid), S_OK);
        ok_hr(pTm->QueryInterface(IID_ITfLangBarItemMgr, (void **)&pLbm), S_OK);

        if (pOpen && pConv)
        {
            VariantInit(&var);
            ok_hr(pOpen->GetValue(&var), S_OK);
            ok(var.vt == VT_I4 && var.lVal == 0, "Real msctf: Activate clobbered OPEN (%ld)\n", var.lVal);
            VariantClear(&var);
            ok_hr(pConv->GetValue(&var), S_OK);
            ok(var.vt == VT_I4 && var.lVal == 9, "Real msctf: Activate clobbered CONV (0x%lx)\n", (unsigned long)var.lVal);
            VariantClear(&var);
        }

        if (pLbm)
            hr = pLbm->GetItem(GUID_LBI_INPUTMODE, &pItem);
        else
            hr = E_NOINTERFACE;
        ok(hr == S_OK && pItem != NULL, "Real msctf: GUID_LBI_INPUTMODE missing (hr=0x%08lx)\n", hr);
        if (pItem)
        {
            CheckButtonState(pItem, L"英", TRUE, "real-msctf-preset(0,9)");

            /* Open via real msctf compartment -> button becomes '中' while CONV remains 9 */
            if (pOpen)
            {
                VariantInit(&var);
                var.vt = VT_I4;
                var.lVal = 1;
                ok_hr(pOpen->SetValue(tid, &var), S_OK);
            }
            CheckButtonState(pItem, L"中", TRUE, "real-msctf-open(1,9)");

            /* Click button -> switches to '英' and updates real msctf CONV to 8 */
            ITfLangBarItemButton *pBtn = NULL;
            if (SUCCEEDED(pItem->QueryInterface(IID_ITfLangBarItemButton, (void **)&pBtn)) && pBtn)
            {
                POINT pt = { 0, 0 };
                RECT rc = { 0, 0, 16, 16 };
                ok_hr(pBtn->OnClick(TF_LBI_CLK_LEFT, pt, &rc), S_OK);
                pBtn->Release();
            }
            CheckButtonState(pItem, L"英", FALSE, "real-msctf-click-en");
            if (pConv)
            {
                VariantInit(&var);
                ok_hr(pConv->GetValue(&var), S_OK);
                ok(var.vt == VT_I4 && var.lVal == 8, "Real msctf: CONV expected 8, got 0x%lx\n", (unsigned long)var.lVal);
                VariantClear(&var);
            }

            pItem->Release();
            pItem = NULL;
        }

        ok_hr(pTip->Deactivate(), S_OK);
        if (pLbm)
        {
            hr = pLbm->GetItem(GUID_LBI_INPUTMODE, &pItem);
            ok(hr == S_FALSE && pItem == NULL, "Real msctf: GUID_LBI_INPUTMODE remained after Deactivate (0x%08lx)\n", hr);
        }
        if (pItem)
            pItem->Release();
        pTip->Release();
    }

    if (pOpen) pOpen->Release();
    if (pConv) pConv->Release();
    if (pLbm) pLbm->Release();
    if (pCm) pCm->Release();
    if (pProxy) pProxy->Release();
    pTm->Deactivate();
    pTm->Release();

    if (pfnCanUnload)
        ok_hr(pfnCanUnload(), S_OK);
}

START_TEST(liberpy_mode)
{
    WCHAR szPath[MAX_PATH];
    HMODULE hMod = NULL;
    CLSID clsid = s_ClsidProd;
    GUID guidToggle = s_GuidToggleProd;
    FN_DLLCANUNLOADNOW pfnCanUnload = NULL;

    CoInitialize(NULL);

    /* Prefer installed System32\liberpy.dll so identical PE tests LiberNT before vs after directly.
     * Fall back to co-located liberpy_test.dll on Windows 11 where liberpy.dll is not installed. */
    if (GetSystemDirectoryW(szPath, _countof(szPath)) &&
        SUCCEEDED(StringCchCatW(szPath, _countof(szPath), L"\\liberpy.dll")) &&
        GetFileAttributesW(szPath) != INVALID_FILE_ATTRIBUTES)
    {
        hMod = LoadLibraryW(szPath);
        clsid = s_ClsidProd;
        guidToggle = s_GuidToggleProd;
    }
    else
    {
        DWORD cch = GetModuleFileNameW(NULL, szPath, _countof(szPath));
        WCHAR *pSlash = (cch && cch < _countof(szPath)) ? wcsrchr(szPath, L'\\') : NULL;
        if (pSlash && SUCCEEDED(StringCchCopyW(pSlash + 1, _countof(szPath) - (SIZE_T)(pSlash + 1 - szPath),
                                               L"liberpy_test.dll")))
        {
            hMod = LoadLibraryW(szPath);
            clsid = s_ClsidTest;
            guidToggle = s_GuidToggleTest;
        }
    }

    ok(hMod != NULL, "Failed to load liberpy DLL (%ls, err=%lu)\n", szPath, GetLastError());
    if (!hMod)
    {
        CoUninitialize();
        return;
    }

    pfnCanUnload = (FN_DLLCANUNLOADNOW)GetProcAddress(hMod, "DllCanUnloadNow");
    RunMockModeAndCompartmentTests(hMod, clsid, guidToggle, pfnCanUnload);
    RunRealMsctfIntegration(hMod, clsid, pfnCanUnload);

    FreeLibrary(hMod);
    CoUninitialize();
}
