/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     TSF Text Input Processor COM server and edit-session orchestration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "tip.h"
#include <ctffunc.h>
#include <olectl.h>

EXTERN_C const CLSID CLSID_LiberPyTextService = LIBERPY_CLSID_INIT;
EXTERN_C const GUID GUID_LiberPyProfile = LIBERPY_PROFILE_INIT;
EXTERN_C const GUID GUID_LiberPyDisplayAttrInput = LIBERPY_DISPLAYATTR_INPUT_INIT;
EXTERN_C const GUID GUID_LiberPyToggleModeKey = LIBERPY_TOGGLEMODE_KEY_INIT;

HINSTANCE g_hInst = NULL;
LONG g_cDllRefs = 0;

static const TF_PRESERVEDKEY s_ToggleModeKey = { VK_SPACE, TF_MOD_CONTROL };
static const WCHAR s_szToggleModeDesc[] = L"LiberPy Chinese/English";

static BOOL
IsSameComObject(_In_opt_ IUnknown *pA, _In_opt_ IUnknown *pB)
{
    IUnknown *pUnkA = NULL;
    IUnknown *pUnkB = NULL;
    BOOL bSame;

    if (pA == pB)
        return TRUE;
    if (!pA || !pB)
        return FALSE;

    if (FAILED(pA->QueryInterface(IID_IUnknown, (void **)&pUnkA)))
        return FALSE;
    if (FAILED(pB->QueryInterface(IID_IUnknown, (void **)&pUnkB)))
    {
        pUnkA->Release();
        return FALSE;
    }

    bSame = (pUnkA == pUnkB);
    pUnkA->Release();
    pUnkB->Release();
    return bSame;
}

static BOOL
IsDocEditAction(_In_ UINT uActions)
{
    return (uActions & (LIBERPY_ACTION_START_COMP |
                        LIBERPY_ACTION_UPDATE_COMP |
                        LIBERPY_ACTION_COMMIT_TEXT |
                        LIBERPY_ACTION_CANCEL_COMP |
                        LIBERPY_ACTION_END_COMP)) != 0;
}

static void
BuildKeyEvent(
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _In_ BOOL bKeyUp,
    _Out_ LIBERPY_KEY_EVENT *pEvent)
{
    ZeroMemory(pEvent, sizeof(*pEvent));
    pEvent->uVKey = LOBYTE(wParam);
    pEvent->bKeyUp = bKeyUp;
    pEvent->bRepeat = (!bKeyUp && ((lParam & 0x40000000L) != 0));
    pEvent->bShift = ((GetKeyState(VK_SHIFT) & 0x8000) != 0);
    pEvent->bCtrl = ((GetKeyState(VK_CONTROL) & 0x8000) != 0);
    pEvent->bAlt = ((GetKeyState(VK_MENU) & 0x8000) != 0) || ((lParam & (KF_ALTDOWN << 16)) != 0);
    pEvent->bCapsLock = ((GetKeyState(VK_CAPITAL) & 0x0001) != 0);
}

class CLiberPyHeapObj
{
public:
    static void *operator new(size_t cb) noexcept
    {
        return HeapAlloc(GetProcessHeap(), 0, cb);
    }

    static void operator delete(void *p) noexcept
    {
        if (p)
            HeapFree(GetProcessHeap(), 0, p);
    }

    static void operator delete(void *p, size_t) noexcept
    {
        if (p)
            HeapFree(GetProcessHeap(), 0, p);
    }
};

class CLiberPyDisplayAttributeInfo final : public CLiberPyHeapObj, public ITfDisplayAttributeInfo
{
public:
    CLiberPyDisplayAttributeInfo()
        : m_cRefs(1)
    {
        LiberPyDllAddRef();
        Reset();
    }

    ~CLiberPyDisplayAttributeInfo()
    {
        LiberPyDllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfDisplayAttributeInfo))
        {
            *ppvObj = static_cast<ITfDisplayAttributeInfo *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_cRefs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
        if (cRefs == 0)
            delete this;
        return cRefs;
    }

    STDMETHODIMP GetGUID(GUID *pguid) override
    {
        if (!pguid)
            return E_INVALIDARG;
        *pguid = GUID_LiberPyDisplayAttrInput;
        return S_OK;
    }

    STDMETHODIMP GetDescription(BSTR *pbstrDesc) override
    {
        if (!pbstrDesc)
            return E_INVALIDARG;
        *pbstrDesc = SysAllocString(L"LiberPy Pinyin Input");
        return *pbstrDesc ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE *pda) override
    {
        if (!pda)
            return E_INVALIDARG;
        *pda = m_da;
        return S_OK;
    }

    STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE *pda) override
    {
        if (!pda)
            return E_INVALIDARG;
        m_da = *pda;
        return S_OK;
    }

    STDMETHODIMP Reset() override
    {
        ZeroMemory(&m_da, sizeof(m_da));
        m_da.crText.type = TF_CT_NONE;
        m_da.crBk.type = TF_CT_NONE;
        m_da.lsStyle = TF_LS_DOT;
        m_da.fBoldLine = FALSE;
        m_da.crLine.type = TF_CT_NONE;
        m_da.bAttr = TF_ATTR_INPUT;
        return S_OK;
    }

private:
    LONG m_cRefs;
    TF_DISPLAYATTRIBUTE m_da;
};

class CEnumLiberPyDisplayAttributeInfo final : public CLiberPyHeapObj, public IEnumTfDisplayAttributeInfo
{
public:
    explicit CEnumLiberPyDisplayAttributeInfo(ULONG ulIndex = 0)
        : m_cRefs(1)
        , m_ulIndex(ulIndex)
    {
        LiberPyDllAddRef();
    }

    ~CEnumLiberPyDisplayAttributeInfo()
    {
        LiberPyDllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumTfDisplayAttributeInfo))
        {
            *ppvObj = static_cast<IEnumTfDisplayAttributeInfo *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_cRefs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
        if (cRefs == 0)
            delete this;
        return cRefs;
    }

    STDMETHODIMP Clone(IEnumTfDisplayAttributeInfo **ppEnum) override
    {
        if (!ppEnum)
            return E_INVALIDARG;
        *ppEnum = NULL;
        CEnumLiberPyDisplayAttributeInfo *pClone = new CEnumLiberPyDisplayAttributeInfo(m_ulIndex);
        if (!pClone)
            return E_OUTOFMEMORY;
        *ppEnum = pClone;
        return S_OK;
    }

    STDMETHODIMP Next(ULONG ulCount, ITfDisplayAttributeInfo **rgInfo, ULONG *pcFetched) override
    {
        ULONG cFetched = 0;

        if (pcFetched)
            *pcFetched = 0;
        if (!rgInfo || (ulCount > 1 && !pcFetched))
            return E_INVALIDARG;

        if (ulCount > 0 && m_ulIndex == 0)
        {
            CLiberPyDisplayAttributeInfo *pInfo = new CLiberPyDisplayAttributeInfo();
            if (!pInfo)
                return E_OUTOFMEMORY;
            rgInfo[0] = pInfo;
            m_ulIndex = 1;
            cFetched = 1;
        }

        if (pcFetched)
            *pcFetched = cFetched;
        return (cFetched == ulCount) ? S_OK : S_FALSE;
    }

    STDMETHODIMP Reset() override
    {
        m_ulIndex = 0;
        return S_OK;
    }

    STDMETHODIMP Skip(ULONG ulCount) override
    {
        if (ulCount == 0)
            return S_OK;
        if (m_ulIndex == 0 && ulCount == 1)
        {
            m_ulIndex = 1;
            return S_OK;
        }
        m_ulIndex = 1;
        return S_FALSE;
    }

private:
    LONG m_cRefs;
    ULONG m_ulIndex;
};

enum LIBERPY_SESSION_OP
{
    LIBERPY_OP_KEY_EVENT = 0,
    LIBERPY_OP_SELECT_CANDIDATE,
    LIBERPY_OP_TOGGLE_MODE,
    LIBERPY_OP_SET_CHINESE_MODE,
    LIBERPY_OP_SET_OPEN,
    LIBERPY_OP_USER_SET_OPEN
};

enum LIBERPY_LANGBAR_MENU_ID
{
    LIBERPY_MENU_TOGGLE_CN_EN = 1,
    LIBERPY_MENU_TOGGLE_OPEN  = 2,
    LIBERPY_MENU_TOGGLE_PUNCT = 3
};

static const DWORD LIBERPY_DEFAULT_CONVERSION =
    TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_SYMBOL;

static HICON
CreateInputModeIcon(_In_ BOOL bChinese)
{
    INT cx = GetSystemMetrics(SM_CXSMICON);
    INT cy = GetSystemMetrics(SM_CYSMICON);
    HDC hdcScreen = NULL;
    HDC hdcMem = NULL;
    HDC hdcMask = NULL;
    HBITMAP hBmpColor = NULL;
    HBITMAP hBmpMask = NULL;
    HBITMAP hOldColor = NULL;
    HBITMAP hOldMask = NULL;
    HFONT hFont = NULL;
    HFONT hOldFont = NULL;
    HBRUSH hBrush = NULL;
    DWORD *pBits = NULL;
    BITMAPINFO bmi;
    ICONINFO ii;
    RECT rc;
    HICON hIcon = NULL;

    if (cx < 16 || cx > 64)
        cx = 16;
    if (cy < 16 || cy > 64)
        cy = 16;

    hdcScreen = GetDC(NULL);
    if (!hdcScreen)
        return NULL;

    hdcMem = CreateCompatibleDC(hdcScreen);
    hdcMask = CreateCompatibleDC(hdcScreen);
    if (!hdcMem || !hdcMask)
        goto Cleanup;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    hBmpColor = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, (void **)&pBits, NULL, 0);
    hBmpMask = CreateBitmap(cx, cy, 1, 1, NULL);
    if (!hBmpColor || !hBmpMask || !pBits)
        goto Cleanup;

    hOldColor = (HBITMAP)SelectObject(hdcMem, hBmpColor);
    hOldMask = (HBITMAP)SelectObject(hdcMask, hBmpMask);
    PatBlt(hdcMask, 0, 0, cx, cy, BLACKNESS);

    SetRect(&rc, 0, 0, cx, cy);
    hBrush = CreateSolidBrush(bChinese ? RGB(0, 103, 192) : RGB(72, 80, 92));
    if (!hBrush)
        goto Cleanup;
    FillRect(hdcMem, &rc, hBrush);

    hFont = CreateFontW(-(cy * 3) / 4,
                        0, 0, 0,
                        FW_SEMIBOLD,
                        FALSE, FALSE, FALSE,
                        GB2312_CHARSET,
                        OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_SWISS,
                        L"Noto Sans SC");
    hOldFont = (HFONT)SelectObject(hdcMem, hFont ? hFont : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, RGB(255, 255, 255));
    DrawTextW(hdcMem, bChinese ? L"中" : L"英", 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdcMem, hOldFont);
    hOldFont = NULL;

    GdiFlush();
    {
        SIZE_T count = (SIZE_T)cx * (SIZE_T)cy;
        for (SIZE_T i = 0; i < count; ++i)
            pBits[i] |= 0xFF000000u;
    }

    SelectObject(hdcMem, hOldColor);
    hOldColor = NULL;
    SelectObject(hdcMask, hOldMask);
    hOldMask = NULL;

    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmMask = hBmpMask;
    ii.hbmColor = hBmpColor;
    hIcon = CreateIconIndirect(&ii);

Cleanup:
    if (hOldFont && hdcMem)
        SelectObject(hdcMem, hOldFont);
    if (hOldColor && hdcMem)
        SelectObject(hdcMem, hOldColor);
    if (hOldMask && hdcMask)
        SelectObject(hdcMask, hOldMask);
    if (hFont)
        DeleteObject(hFont);
    if (hBrush)
        DeleteObject(hBrush);
    if (hBmpColor)
        DeleteObject(hBmpColor);
    if (hBmpMask)
        DeleteObject(hBmpMask);
    if (hdcMask)
        DeleteDC(hdcMask);
    if (hdcMem)
        DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
    return hIcon;
}

class CLiberPyTextService;

class CLiberPyInputModeButton final
    : public CLiberPyHeapObj
    , public ITfLangBarItemButton
    , public ITfSource
{
public:
    explicit CLiberPyInputModeButton(_In_ CLiberPyTextService *pTip)
        : m_cRefs(1)
        , m_pTip(pTip)
        , m_cSinks(0)
        , m_dwNextCookie(1)
    {
        LiberPyDllAddRef();
        for (ULONG i = 0; i < _countof(m_sinks); ++i)
        {
            m_sinks[i] = NULL;
            m_cookies[i] = 0;
        }
    }

    ~CLiberPyInputModeButton()
    {
        for (ULONG i = 0; i < m_cSinks; ++i)
        {
            if (m_sinks[i])
                m_sinks[i]->Release();
        }
        LiberPyDllRelease();
    }

    void Detach()
    {
        m_pTip = NULL;
        NotifyUpdate(TF_LBI_STATUS);
    }

    void NotifyUpdate(_In_ DWORD dwFlags)
    {
        ITfLangBarItemSink *copy[8];
        ULONG count = m_cSinks;

        if (count == 0)
            return;
        if (count > _countof(copy))
            count = _countof(copy);

        AddRef();
        for (ULONG i = 0; i < count; ++i)
        {
            copy[i] = m_sinks[i];
            copy[i]->AddRef();
        }
        for (ULONG i = 0; i < count; ++i)
        {
            copy[i]->OnUpdate(dwFlags);
            copy[i]->Release();
        }
        Release();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (IsEqualIID(riid, IID_IUnknown) ||
            IsEqualIID(riid, IID_ITfLangBarItem) ||
            IsEqualIID(riid, IID_ITfLangBarItemButton))
        {
            *ppvObj = static_cast<ITfLangBarItemButton *>(this);
        }
        else if (IsEqualIID(riid, IID_ITfSource))
        {
            *ppvObj = static_cast<ITfSource *>(this);
        }
        else
        {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_cRefs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
        if (cRefs == 0)
            delete this;
        return cRefs;
    }

    STDMETHODIMP GetInfo(TF_LANGBARITEMINFO *pInfo) override
    {
        if (!pInfo)
            return E_INVALIDARG;
        ZeroMemory(pInfo, sizeof(*pInfo));
        pInfo->clsidService = CLSID_LiberPyTextService;
        pInfo->guidItem = GUID_LBI_INPUTMODE;
        pInfo->dwStyle = TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY;
        pInfo->ulSort = 0;
        StringCchCopyW(pInfo->szDescription, _countof(pInfo->szDescription), L"LiberPy Input Mode");
        return S_OK;
    }

    STDMETHODIMP GetStatus(DWORD *pdwStatus) override
    {
        if (!pdwStatus)
            return E_INVALIDARG;
        *pdwStatus = m_pTip ? 0 : TF_LBI_STATUS_HIDDEN;
        return S_OK;
    }

    STDMETHODIMP Show(BOOL fShow) override
    {
        UNREFERENCED_PARAMETER(fShow);
        return E_NOTIMPL;
    }

    STDMETHODIMP GetTooltipString(BSTR *pbstrToolTip) override;
    STDMETHODIMP OnClick(TfLBIClick click, POINT pt, const RECT *prcArea) override;
    STDMETHODIMP InitMenu(ITfMenu *pMenu) override;
    STDMETHODIMP OnMenuSelect(UINT wID) override;
    STDMETHODIMP GetIcon(HICON *phIcon) override;
    STDMETHODIMP GetText(BSTR *pbstrText) override;

    STDMETHODIMP AdviseSink(REFIID riid, IUnknown *punk, DWORD *pdwCookie) override
    {
        ITfLangBarItemSink *pSink = NULL;
        DWORD dwCookie;
        HRESULT hr;

        if (!punk || !pdwCookie)
            return E_INVALIDARG;
        *pdwCookie = TF_INVALID_COOKIE;

        if (!IsEqualIID(riid, IID_ITfLangBarItemSink))
            return CONNECT_E_CANNOTCONNECT;
        if (m_cSinks >= _countof(m_sinks))
            return CONNECT_E_ADVISELIMIT;

        hr = punk->QueryInterface(IID_ITfLangBarItemSink, (void **)&pSink);
        if (FAILED(hr) || !pSink)
            return FAILED(hr) ? hr : E_NOINTERFACE;

        dwCookie = m_dwNextCookie++;
        if (dwCookie == 0 || dwCookie == TF_INVALID_COOKIE)
            dwCookie = m_dwNextCookie++;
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

private:
    LONG m_cRefs;
    CLiberPyTextService *m_pTip;
    ITfLangBarItemSink *m_sinks[8];
    DWORD m_cookies[8];
    ULONG m_cSinks;
    DWORD m_dwNextCookie;
};

static const ULONG LIBERPY_MAX_REPLACED_CHARS = 32768;

static BOOL
IsShiftVk(_In_ UINT uVKey)
{
    UINT vk = LOBYTE(uVKey);
    return (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT);
}

static BOOL
CaptureRangeText(
    _In_ TfEditCookie ec,
    _In_ ITfRange *pRange,
    _Outptr_result_maybenull_ PWSTR *ppwszText,
    _Out_ ULONG *pcchText)
{
    ITfRange *pWalk = NULL;
    PWSTR pBuf = NULL;
    ULONG cchTotal = 0;
    ULONG cchCap = 0;
    WCHAR szChunk[256];

    *ppwszText = NULL;
    *pcchText = 0;

    if (!pRange || FAILED(pRange->Clone(&pWalk)) || !pWalk)
        return FALSE;

    for (;;)
    {
        ULONG cchRead = 0;
        HRESULT hr = pWalk->GetText(ec, TF_TF_MOVESTART, szChunk, _countof(szChunk), &cchRead);
        if (FAILED(hr))
        {
            if (pBuf)
                HeapFree(GetProcessHeap(), 0, pBuf);
            pWalk->Release();
            return FALSE;
        }
        if (cchRead == 0)
            break;
        if (cchRead > _countof(szChunk) || cchRead > LIBERPY_MAX_REPLACED_CHARS ||
            cchTotal > LIBERPY_MAX_REPLACED_CHARS - cchRead)
        {
            if (pBuf)
                HeapFree(GetProcessHeap(), 0, pBuf);
            pWalk->Release();
            return FALSE;
        }
        if (cchTotal + cchRead + 1 > cchCap)
        {
            ULONG cchNewCap = cchCap ? (cchCap * 2) : 64;
            while (cchNewCap < cchTotal + cchRead + 1)
                cchNewCap *= 2;
            PWSTR pNew = pBuf
                             ? (PWSTR)HeapReAlloc(GetProcessHeap(), 0, pBuf, cchNewCap * sizeof(WCHAR))
                             : (PWSTR)HeapAlloc(GetProcessHeap(), 0, cchNewCap * sizeof(WCHAR));
            if (!pNew)
            {
                if (pBuf)
                    HeapFree(GetProcessHeap(), 0, pBuf);
                pWalk->Release();
                return FALSE;
            }
            pBuf = pNew;
            cchCap = cchNewCap;
        }
        CopyMemory(pBuf + cchTotal, szChunk, cchRead * sizeof(WCHAR));
        cchTotal += cchRead;
    }

    pWalk->Release();
    if (pBuf)
        pBuf[cchTotal] = UNICODE_NULL;
    *ppwszText = pBuf;
    *pcchText = cchTotal;
    return TRUE;
}

static IUnknown *
GetComIdentity(_In_opt_ IUnknown *pObj)
{
    IUnknown *pUnk = NULL;

    if (!pObj || FAILED(pObj->QueryInterface(IID_IUnknown, (void **)&pUnk)) || !pUnk)
        return NULL;
    pUnk->Release();
    return pUnk;
}

static ITfComposition *
FindActiveCompositionByIdentity(
    _In_ ITfContext *pContext,
    _In_ IUnknown *pCompIdentity)
{
    ITfContextComposition *pCtxComp = NULL;
    IEnumITfCompositionView *pEnum = NULL;
    ITfCompositionView *pView = NULL;
    ITfComposition *pFound = NULL;

    if (!pContext || !pCompIdentity)
        return NULL;

    if (FAILED(pContext->QueryInterface(IID_ITfContextComposition, (void **)&pCtxComp)) || !pCtxComp)
        return NULL;

    if (SUCCEEDED(pCtxComp->EnumCompositions(&pEnum)) && pEnum)
    {
        while (pEnum->Next(1, &pView, NULL) == S_OK && pView)
        {
            CLSID clsidOwner;
            ZeroMemory(&clsidOwner, sizeof(clsidOwner));
            if (GetComIdentity(pView) == pCompIdentity &&
                SUCCEEDED(pView->GetOwnerClsid(&clsidOwner)) &&
                IsEqualCLSID(clsidOwner, CLSID_LiberPyTextService))
            {
                if (FAILED(pView->QueryInterface(IID_ITfComposition, (void **)&pFound)))
                    pFound = NULL;
            }
            pView->Release();
            if (pFound)
                break;
        }
        pEnum->Release();
    }

    pCtxComp->Release();
    return pFound;
}

static HRESULT
RestoreRangeAndSelection(
    _In_ TfEditCookie ec,
    _In_ ITfContext *pContext,
    _In_ ITfRange *pRange,
    _In_opt_ LPCWSTR pwszRestore,
    _In_ ULONG cchRestore)
{
    HRESULT hr;
    TF_SELECTION sel;

    if (pwszRestore && cchRestore > 0)
    {
        hr = pRange->SetText(ec, 0, pwszRestore, (LONG)cchRestore);
        if (SUCCEEDED(hr))
        {
            sel.range = pRange;
            sel.style.ase = TF_AE_END;
            sel.style.fInterimChar = FALSE;
            pContext->SetSelection(ec, 1, &sel);
        }
        return hr;
    }

    hr = pRange->SetText(ec, 0, L"", 0);
    if (SUCCEEDED(hr))
    {
        pRange->Collapse(ec, TF_ANCHOR_START);
        sel.range = pRange;
        sel.style.ase = TF_AE_END;
        sel.style.fInterimChar = FALSE;
        pContext->SetSelection(ec, 1, &sel);
    }
    return hr;
}

class CLiberPyTextService final
    : public CLiberPyHeapObj
    , public ITfTextInputProcessor
    , public ITfKeyEventSink
    , public ITfThreadMgrEventSink
    , public ITfThreadFocusSink
    , public ITfTextLayoutSink
    , public ITfCompositionSink
    , public ITfDisplayAttributeProvider
    , public ITfCompartmentEventSink
{
public:
    CLiberPyTextService();
    ~CLiberPyTextService();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr *ptim, TfClientId tid) override;
    STDMETHODIMP Deactivate() override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext *pic, REFGUID rguid, BOOL *pfEaten) override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr *pdim) override;
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr *pdim) override;
    STDMETHODIMP OnSetFocus(ITfDocumentMgr *pdimFocus, ITfDocumentMgr *pdimPrevFocus) override;
    STDMETHODIMP OnPushContext(ITfContext *pic) override;
    STDMETHODIMP OnPopContext(ITfContext *pic) override;

    // ITfThreadFocusSink
    STDMETHODIMP OnSetThreadFocus() override;
    STDMETHODIMP OnKillThreadFocus() override;

    // ITfTextLayoutSink
    STDMETHODIMP OnLayoutChange(ITfContext *pic, TfLayoutCode lcode, ITfContextView *pView) override;

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition *pComposition) override;

    // ITfDisplayAttributeProvider
    STDMETHODIMP EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo **ppEnum) override;
    STDMETHODIMP GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo **ppInfo) override;

    // ITfCompartmentEventSink
    STDMETHODIMP OnChange(REFGUID rguid) override;

    BOOL IsEffectiveChineseMode() const { return m_Core.bOpen && m_Core.bChineseMode; }
    BOOL IsImeOpen() const { return m_Core.bOpen; }
    BOOL IsChineseMode() const { return m_Core.bChineseMode; }
    BOOL IsChinesePunct() const { return m_Core.bChinesePunct; }
    void HandleLangBarLeftClick();
    void HandleLangBarRightClick(_In_ POINT pt, _In_opt_ const RECT *prcArea);
    void HandleLangBarMenuSelect(_In_ UINT uMenuId);

    HRESULT ExecuteEditSession(
        _In_ TfEditCookie ec,
        _In_ ITfContext *pContext,
        _In_ LIBERPY_SESSION_OP Op,
        _In_ ULONG ulGeneration,
        _In_ ULONG ulShiftEpoch,
        _In_ BOOL bRequireFocused,
        _In_opt_ const LIBERPY_KEY_EVENT *pKey,
        _In_ UINT uCandIndex,
        _In_ BOOL bCommitRaw,
        _In_ BOOL bTargetState,
        _Out_ BOOL *pbEaten);

    void OnPendingSessionExecuting(_In_ ULONG ulGeneration, _In_ BOOL bTracked);
    void OnPendingSessionDropped(_In_ ULONG ulGeneration);

    HRESULT ExecuteLayoutSession(
        _In_ TfEditCookie ec,
        _In_ ITfContext *pContext,
        _In_opt_ ITfContextView *pViewOpt,
        _In_ ULONG ulGeneration);

private:
    static VOID OnCandidateSelected(_In_opt_ PVOID pUserData, _In_ UINT uCandIndex);

    BOOL IsActivationCurrent(_In_ ULONGLONG ullActivationSeq) const
    {
        return (m_ullActivationSeq == ullActivationSeq && m_pThreadMgr != NULL);
    }
    HRESULT DeactivateInternal();
    void AttachFocusDoc(_In_opt_ ITfDocumentMgr *pDocMgr);
    void DetachFocusContext();
    void ClearReplacedText();
    void ClearCompositionPointers();
    void ClearPendingQueue();
    void TrackPendingSession(_In_ ITfContext *pContext, _In_ const LIBERPY_CORE *pPredicted);
    const LIBERPY_CORE *GetEffectiveCore(_In_opt_ ITfContext *pic, _Out_ LIBERPY_CORE *pTemp) const;
    HRESULT CancelDetachedComposition(
        _In_opt_ ITfThreadMgr *pThreadMgr,
        _In_ TfClientId tid,
        _In_opt_ ITfContext *pOldCtx,
        _In_opt_ ITfComposition *pOldComp,
        _In_opt_ PWSTR pwszRestore,
        _In_ ULONG cchRestore);
    HRESULT DetachAndCancelActiveComposition(_In_opt_ ITfThreadMgr *pThreadMgr, _In_ TfClientId tid);
    HRESULT RequestLayoutRefresh(_In_ ITfContext *pContext, _In_opt_ ITfContextView *pViewOpt);
    HRESULT HandleKey(_In_ ITfContext *pic, _In_ WPARAM wParam, _In_ LPARAM lParam, _In_ BOOL bKeyUp, _Out_ BOOL *pfEaten);
    void ApplyDisplayAttribute(_In_ TfEditCookie ec, _In_ ITfContext *pContext, _In_ ITfRange *pRange);
    void UpdateUiForRange(_In_ TfEditCookie ec, _In_ ITfContext *pContext, _In_opt_ ITfContextView *pViewOpt, _In_ ITfRange *pRange);
    void UpdateUiForActiveComposition(_In_ TfEditCookie ec, _In_ ITfContext *pContext, _In_opt_ ITfContextView *pViewOpt);
    BOOL IsContextReadOnly(_In_ ITfContext *pContext);
    void InitCompartments(_In_ ITfThreadMgr *pThreadMgr, _In_ TfClientId tid, _In_ ULONGLONG ullActivationSeq);
    void InitLangBar(_In_ ITfThreadMgr *pThreadMgr, _In_ ULONGLONG ullActivationSeq);
    HRESULT WriteCompartmentDword(_In_opt_ ITfCompartment *pComp, _In_ LONG lValue);
    HRESULT ReadCompartmentDword(_In_opt_ ITfCompartment *pComp, _Out_ LONG *plValue);
    void NotifyInputModeChanged(_In_ DWORD dwFlags);
    void SyncCoreToCompartments(_In_ BOOL bPrevOpen, _In_ BOOL bPrevChinese, _In_ DWORD dwPrevConv);
    void ApplyExternalOpenState(_In_ BOOL bOpen);
    void ApplyExternalConversionMode(_In_ DWORD dwConversion);
    void ApplyUserOpenMode(_In_ BOOL bOpen);
    void ApplyUserChineseMode(_In_ BOOL bChineseMode, _In_ BOOL bCommitRaw);

    LONG m_cRefs;
    ITfThreadMgr *m_pThreadMgr;
    TfClientId m_tid;
    DWORD m_dwThreadMgrEventSinkCookie;
    DWORD m_dwThreadFocusSinkCookie;
    DWORD m_dwTextLayoutSinkCookie;
    ITfCompartment *m_pCompOpenClose;
    ITfCompartment *m_pCompConversion;
    DWORD m_dwOpenCloseSinkCookie;
    DWORD m_dwConversionSinkCookie;
    DWORD m_dwConversionMode;
    ITfLangBarItemMgr *m_pLangBarItemMgr;
    CLiberPyInputModeButton *m_pInputModeButton;
    BOOL m_bLangBarAdded;
    ULONG m_cInternalCompWrite;
    ULONG m_cNotifyDepth;
    BOOL m_bKeySinkAdvised;
    BOOL m_bPreservedKey;
    BOOL m_bDictAcquired;
    BOOL m_bThreadFocused;
    BOOL m_bKeyForeground;
    TfGuidAtom m_gaDisplayAttrInput;
    ULONGLONG m_ullActivationSeq;
    ULONGLONG m_ullFocusSeq;
    ULONG m_cDeactivating;
    ULONG m_ulGeneration;
    ULONG m_ulShiftEpoch;

    ITfContext *m_pFocusContext;
    ITfContext *m_pCompContext;
    ITfComposition *m_pComposition;
    PWSTR m_pwszReplacedText;
    ULONG m_cchReplacedText;

    ITfContext *m_pPendingContext;
    ULONG m_ulPendingGen;
    ULONG m_cPendingOps;
    LIBERPY_CORE m_PredictedCore;

    LIBERPY_CORE m_Core;
    LIBERPY_CAND_UI m_Ui;
};

class CLiberPyCancelSession final : public CLiberPyHeapObj, public ITfEditSession
{
public:
    CLiberPyCancelSession(
        _In_ ITfContext *pContext,
        _In_ IUnknown *pCompIdentity,
        _In_opt_ PWSTR pwszRestoreText,
        _In_ ULONG cchRestoreText)
        : m_cRefs(1)
        , m_pContext(pContext)
        , m_pCompIdentity(pCompIdentity)
        , m_pwszRestoreText(pwszRestoreText)
        , m_cchRestoreText(cchRestoreText)
    {
        LiberPyDllAddRef();
    }

    ~CLiberPyCancelSession()
    {
        Cleanup();
        LiberPyDllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession))
        {
            *ppvObj = static_cast<ITfEditSession *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_cRefs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
        if (cRefs == 0)
            delete this;
        return cRefs;
    }

    STDMETHODIMP DoEditSession(TfEditCookie ec) override
    {
        if (m_pContext && m_pCompIdentity)
        {
            ITfComposition *pComp = FindActiveCompositionByIdentity(m_pContext, m_pCompIdentity);
            if (pComp)
            {
                ITfRange *pRange = NULL;
                if (SUCCEEDED(pComp->GetRange(&pRange)) && pRange)
                {
                    RestoreRangeAndSelection(ec, m_pContext, pRange, m_pwszRestoreText, m_cchRestoreText);
                    pRange->Release();
                }
                pComp->EndComposition(ec);
                pComp->Release();
            }
        }
        Cleanup();
        return S_OK;
    }

private:
    void Cleanup()
    {
        if (m_pwszRestoreText)
        {
            HeapFree(GetProcessHeap(), 0, m_pwszRestoreText);
            m_pwszRestoreText = NULL;
        }
        m_cchRestoreText = 0;
        m_pCompIdentity = NULL;
        m_pContext = NULL;
    }

    LONG m_cRefs;
    /* Non-owning borrowed context pointer and opaque composition identity to avoid
     * a COM reference cycle with ITfContext's pending edit-session queue. */
    ITfContext *m_pContext;
    IUnknown *m_pCompIdentity;
    PWSTR m_pwszRestoreText;
    ULONG m_cchRestoreText;
};

class CLiberPyEditSession final : public CLiberPyHeapObj, public ITfEditSession
{
public:
    CLiberPyEditSession(
        _In_ CLiberPyTextService *pTip,
        _In_ ITfContext *pContext,
        _In_ LIBERPY_SESSION_OP Op,
        _In_ ULONG ulGeneration,
        _In_ ULONG ulShiftEpoch,
        _In_ BOOL bRequireFocused,
        _In_opt_ const LIBERPY_KEY_EVENT *pKey,
        _In_ UINT uCandIndex,
        _In_ BOOL bCommitRaw,
        _In_ BOOL bTargetState = FALSE)
        : m_bRan(FALSE)
        , m_bEaten(FALSE)
        , m_hrResult(S_OK)
        , m_bTrackedPending(FALSE)
        , m_bCompletedPending(FALSE)
        , m_cRefs(1)
        , m_pTip(pTip)
        , m_pContext(pContext)
        , m_Op(Op)
        , m_ulGeneration(ulGeneration)
        , m_ulShiftEpoch(ulShiftEpoch)
        , m_bRequireFocused(bRequireFocused)
        , m_uCandIndex(uCandIndex)
        , m_bCommitRaw(bCommitRaw)
        , m_bTargetState(bTargetState)
    {
        LiberPyDllAddRef();
        m_pTip->AddRef();
        if (pKey)
            m_Key = *pKey;
        else
            ZeroMemory(&m_Key, sizeof(m_Key));
    }

    ~CLiberPyEditSession()
    {
        if (m_bTrackedPending && !m_bCompletedPending)
            m_pTip->OnPendingSessionDropped(m_ulGeneration);
        m_pTip->Release();
        LiberPyDllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession))
        {
            *ppvObj = static_cast<ITfEditSession *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_cRefs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
        if (cRefs == 0)
            delete this;
        return cRefs;
    }

    STDMETHODIMP DoEditSession(TfEditCookie ec) override
    {
        m_bRan = TRUE;
        if (m_bTrackedPending && !m_bCompletedPending)
        {
            m_bCompletedPending = TRUE;
            m_pTip->OnPendingSessionExecuting(m_ulGeneration, TRUE);
        }
        m_hrResult = m_pTip->ExecuteEditSession(ec,
                                                m_pContext,
                                                m_Op,
                                                m_ulGeneration,
                                                m_ulShiftEpoch,
                                                m_bRequireFocused,
                                                &m_Key,
                                                m_uCandIndex,
                                                m_bCommitRaw,
                                                m_bTargetState,
                                                &m_bEaten);
        return m_hrResult;
    }

    BOOL m_bRan;
    BOOL m_bEaten;
    HRESULT m_hrResult;
    BOOL m_bTrackedPending;
    BOOL m_bCompletedPending;

private:
    LONG m_cRefs;
    CLiberPyTextService *m_pTip;
    ITfContext *m_pContext;
    LIBERPY_SESSION_OP m_Op;
    ULONG m_ulGeneration;
    ULONG m_ulShiftEpoch;
    BOOL m_bRequireFocused;
    LIBERPY_KEY_EVENT m_Key;
    UINT m_uCandIndex;
    BOOL m_bCommitRaw;
    BOOL m_bTargetState;
};

class CLiberPyLayoutSession final : public CLiberPyHeapObj, public ITfEditSession
{
public:
    CLiberPyLayoutSession(
        _In_ CLiberPyTextService *pTip,
        _In_ ITfContext *pContext,
        _In_ ULONG ulGeneration)
        : m_cRefs(1)
        , m_pTip(pTip)
        , m_pContext(pContext)
        , m_ulGeneration(ulGeneration)
    {
        LiberPyDllAddRef();
        m_pTip->AddRef();
    }

    ~CLiberPyLayoutSession()
    {
        m_pTip->Release();
        LiberPyDllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession))
        {
            *ppvObj = static_cast<ITfEditSession *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_cRefs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
        if (cRefs == 0)
            delete this;
        return cRefs;
    }

    STDMETHODIMP DoEditSession(TfEditCookie ec) override
    {
        return m_pTip->ExecuteLayoutSession(ec, m_pContext, NULL, m_ulGeneration);
    }

private:
    LONG m_cRefs;
    CLiberPyTextService *m_pTip;
    ITfContext *m_pContext;
    ULONG m_ulGeneration;
};

STDMETHODIMP CLiberPyInputModeButton::GetTooltipString(BSTR *pbstrToolTip)
{
    LPCWSTR pszTip = L"LiberPy";

    if (!pbstrToolTip)
        return E_INVALIDARG;
    *pbstrToolTip = NULL;

    if (m_pTip)
    {
        if (!m_pTip->IsImeOpen())
            pszTip = L"LiberPy (已关闭)";
        else if (m_pTip->IsChineseMode())
            pszTip = L"LiberPy (中文)";
        else
            pszTip = L"LiberPy (英文)";
    }

    *pbstrToolTip = SysAllocString(pszTip);
    return *pbstrToolTip ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CLiberPyInputModeButton::GetText(BSTR *pbstrText)
{
    BOOL bChinese = (m_pTip != NULL) && m_pTip->IsEffectiveChineseMode();

    if (!pbstrText)
        return E_INVALIDARG;
    *pbstrText = SysAllocString(bChinese ? L"中" : L"英");
    return *pbstrText ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CLiberPyInputModeButton::GetIcon(HICON *phIcon)
{
    BOOL bChinese = (m_pTip != NULL) && m_pTip->IsEffectiveChineseMode();

    if (!phIcon)
        return E_INVALIDARG;
    *phIcon = CreateInputModeIcon(bChinese);
    return *phIcon ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CLiberPyInputModeButton::InitMenu(ITfMenu *pMenu)
{
    static const WCHAR s_szCn[] = L"中文模式 (Chinese)";
    static const WCHAR s_szOpen[] = L"开启输入法 (IME Open)";
    static const WCHAR s_szPunct[] = L"中文标点 (Chinese Punctuation)";

    if (!pMenu)
        return E_INVALIDARG;
    if (!m_pTip)
        return S_OK;

    pMenu->AddMenuItem(LIBERPY_MENU_TOGGLE_CN_EN,
                       m_pTip->IsChineseMode() ? TF_LBMENUF_CHECKED : 0,
                       NULL, NULL, s_szCn, (ULONG)(_countof(s_szCn) - 1), NULL);
    pMenu->AddMenuItem(LIBERPY_MENU_TOGGLE_OPEN,
                       m_pTip->IsImeOpen() ? TF_LBMENUF_CHECKED : 0,
                       NULL, NULL, s_szOpen, (ULONG)(_countof(s_szOpen) - 1), NULL);
    pMenu->AddMenuItem(LIBERPY_MENU_TOGGLE_PUNCT,
                       m_pTip->IsChinesePunct() ? TF_LBMENUF_CHECKED : 0,
                       NULL, NULL, s_szPunct, (ULONG)(_countof(s_szPunct) - 1), NULL);
    return S_OK;
}

STDMETHODIMP CLiberPyInputModeButton::OnMenuSelect(UINT wID)
{
    CLiberPyTextService *pTip = m_pTip;
    if (!pTip)
        return S_OK;

    pTip->AddRef();
    pTip->HandleLangBarMenuSelect(wID);
    pTip->Release();
    return S_OK;
}

STDMETHODIMP CLiberPyInputModeButton::OnClick(TfLBIClick click, POINT pt, const RECT *prcArea)
{
    CLiberPyTextService *pTip = m_pTip;
    if (!pTip)
        return S_OK;

    pTip->AddRef();
    if (click == TF_LBI_CLK_LEFT)
        pTip->HandleLangBarLeftClick();
    else if (click == TF_LBI_CLK_RIGHT)
        pTip->HandleLangBarRightClick(pt, prcArea);
    pTip->Release();
    return S_OK;
}

CLiberPyTextService::CLiberPyTextService()
    : m_cRefs(1)
    , m_pThreadMgr(NULL)
    , m_tid(TF_CLIENTID_NULL)
    , m_dwThreadMgrEventSinkCookie(TF_INVALID_COOKIE)
    , m_dwThreadFocusSinkCookie(TF_INVALID_COOKIE)
    , m_dwTextLayoutSinkCookie(TF_INVALID_COOKIE)
    , m_pCompOpenClose(NULL)
    , m_pCompConversion(NULL)
    , m_dwOpenCloseSinkCookie(TF_INVALID_COOKIE)
    , m_dwConversionSinkCookie(TF_INVALID_COOKIE)
    , m_dwConversionMode(LIBERPY_DEFAULT_CONVERSION)
    , m_pLangBarItemMgr(NULL)
    , m_pInputModeButton(NULL)
    , m_bLangBarAdded(FALSE)
    , m_cInternalCompWrite(0)
    , m_cNotifyDepth(0)
    , m_bKeySinkAdvised(FALSE)
    , m_bPreservedKey(FALSE)
    , m_bDictAcquired(FALSE)
    , m_bThreadFocused(TRUE)
    , m_bKeyForeground(TRUE)
    , m_gaDisplayAttrInput(TF_INVALID_GUIDATOM)
    , m_ullActivationSeq(0)
    , m_ullFocusSeq(0)
    , m_cDeactivating(0)
    , m_ulGeneration(1)
    , m_ulShiftEpoch(1)
    , m_pFocusContext(NULL)
    , m_pCompContext(NULL)
    , m_pComposition(NULL)
    , m_pwszReplacedText(NULL)
    , m_cchReplacedText(0)
    , m_pPendingContext(NULL)
    , m_ulPendingGen(1)
    , m_cPendingOps(0)
{
    LiberPyDllAddRef();
    LiberPyCoreInit(&m_Core, NULL);
    m_PredictedCore = m_Core;
    LiberPyUiInit(&m_Ui, g_hInst, OnCandidateSelected, this);
}

CLiberPyTextService::~CLiberPyTextService()
{
    if (m_pThreadMgr)
        DeactivateInternal();
    LiberPyUiDestroy(&m_Ui);
    ClearPendingQueue();
    ClearCompositionPointers();
    DetachFocusContext();
    if (m_bDictAcquired)
    {
        LiberPyDictRelease();
        m_bDictAcquired = FALSE;
    }
    LiberPyDllRelease();
}

STDMETHODIMP CLiberPyTextService::QueryInterface(REFIID riid, void **ppvObj)
{
    if (!ppvObj)
        return E_POINTER;
    *ppvObj = NULL;

    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfTextInputProcessor))
        *ppvObj = static_cast<ITfTextInputProcessor *>(this);
    else if (IsEqualIID(riid, IID_ITfKeyEventSink))
        *ppvObj = static_cast<ITfKeyEventSink *>(this);
    else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink))
        *ppvObj = static_cast<ITfThreadMgrEventSink *>(this);
    else if (IsEqualIID(riid, IID_ITfThreadFocusSink))
        *ppvObj = static_cast<ITfThreadFocusSink *>(this);
    else if (IsEqualIID(riid, IID_ITfTextLayoutSink))
        *ppvObj = static_cast<ITfTextLayoutSink *>(this);
    else if (IsEqualIID(riid, IID_ITfCompositionSink))
        *ppvObj = static_cast<ITfCompositionSink *>(this);
    else if (IsEqualIID(riid, IID_ITfDisplayAttributeProvider))
        *ppvObj = static_cast<ITfDisplayAttributeProvider *>(this);
    else if (IsEqualIID(riid, IID_ITfCompartmentEventSink))
        *ppvObj = static_cast<ITfCompartmentEventSink *>(this);
    else
        return E_NOINTERFACE;

    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CLiberPyTextService::AddRef()
{
    return (ULONG)InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CLiberPyTextService::Release()
{
    ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
    if (cRefs == 0)
        delete this;
    return cRefs;
}

STDMETHODIMP CLiberPyTextService::Activate(ITfThreadMgr *ptim, TfClientId tid)
{
    ITfThreadMgr *pThreadMgr = NULL;
    ITfSource *pSource = NULL;
    ITfKeystrokeMgr *pKeyMgr = NULL;
    ITfCategoryMgr *pCatMgr = NULL;
    ITfDocumentMgr *pFocusDoc = NULL;
    DWORD dwMgrCookie = TF_INVALID_COOKIE;
    DWORD dwFocusCookie = TF_INVALID_COOKIE;
    TfGuidAtom gaDisplayAttr = TF_INVALID_GUIDATOM;
    ULONGLONG ullActivationSeq;
    HRESULT hr;
    HRESULT hrFocus;
    HRESULT hrPreserve;
    HRESULT hrFocusDoc;

    if (!ptim || tid == TF_CLIENTID_NULL)
        return E_INVALIDARG;

    if (m_pThreadMgr || m_cDeactivating > 0)
        return E_UNEXPECTED;

    if (!LiberPyDictAcquire())
        return E_FAIL;

    AddRef();
    pThreadMgr = ptim;
    pThreadMgr->AddRef();

    ullActivationSeq = ++m_ullActivationSeq;
    m_bDictAcquired = TRUE;
    m_pThreadMgr = pThreadMgr;
    m_pThreadMgr->AddRef();
    m_tid = tid;
    m_bThreadFocused = TRUE;
    m_bKeyForeground = TRUE;
    m_gaDisplayAttrInput = TF_INVALID_GUIDATOM;
    ++m_ulGeneration;
    ++m_ulShiftEpoch;
    m_dwConversionMode = LIBERPY_DEFAULT_CONVERSION;
    LiberPyCoreInit(&m_Core, NULL);
    ClearPendingQueue();
    LiberPyUiInit(&m_Ui, g_hInst, OnCandidateSelected, this);

    hr = pThreadMgr->QueryInterface(IID_ITfSource, (void **)&pSource);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hr) && pSource)
            pSource->Release();
        hr = FAILED(hr) ? hr : E_ABORT;
        goto Exit;
    }
    if (FAILED(hr) || !pSource)
    {
        hr = FAILED(hr) ? hr : E_NOINTERFACE;
        goto Fail;
    }

    hr = pSource->AdviseSink(IID_ITfThreadMgrEventSink,
                             static_cast<ITfThreadMgrEventSink *>(this),
                             &dwMgrCookie);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hr) && dwMgrCookie != TF_INVALID_COOKIE &&
            !(m_pThreadMgr && IsSameComObject(pThreadMgr, m_pThreadMgr) &&
              (m_dwThreadMgrEventSinkCookie == dwMgrCookie || m_dwThreadFocusSinkCookie == dwMgrCookie)))
        {
            pSource->UnadviseSink(dwMgrCookie);
        }
        pSource->Release();
        hr = FAILED(hr) ? hr : E_ABORT;
        goto Exit;
    }
    if (FAILED(hr))
    {
        pSource->Release();
        goto Fail;
    }
    m_dwThreadMgrEventSinkCookie = dwMgrCookie;

    hrFocus = pSource->AdviseSink(IID_ITfThreadFocusSink,
                                  static_cast<ITfThreadFocusSink *>(this),
                                  &dwFocusCookie);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hrFocus) && dwFocusCookie != TF_INVALID_COOKIE &&
            !(m_pThreadMgr && IsSameComObject(pThreadMgr, m_pThreadMgr) &&
              (m_dwThreadMgrEventSinkCookie == dwFocusCookie || m_dwThreadFocusSinkCookie == dwFocusCookie)))
        {
            pSource->UnadviseSink(dwFocusCookie);
        }
        pSource->Release();
        hr = E_ABORT;
        goto Exit;
    }
    m_dwThreadFocusSinkCookie = SUCCEEDED(hrFocus) ? dwFocusCookie : TF_INVALID_COOKIE;

    pSource->Release();
    pSource = NULL;
    if (!IsActivationCurrent(ullActivationSeq))
    {
        hr = E_ABORT;
        goto Exit;
    }

    hr = pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeyMgr);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hr) && pKeyMgr)
            pKeyMgr->Release();
        hr = FAILED(hr) ? hr : E_ABORT;
        goto Exit;
    }
    if (FAILED(hr) || !pKeyMgr)
    {
        hr = FAILED(hr) ? hr : E_NOINTERFACE;
        goto Fail;
    }

    hr = pKeyMgr->AdviseKeyEventSink(tid, static_cast<ITfKeyEventSink *>(this), TRUE);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hr) &&
            !(m_pThreadMgr && IsSameComObject(pThreadMgr, m_pThreadMgr) &&
              m_tid == tid && m_bKeySinkAdvised))
        {
            pKeyMgr->UnadviseKeyEventSink(tid);
        }
        pKeyMgr->Release();
        hr = FAILED(hr) ? hr : E_ABORT;
        goto Exit;
    }
    if (FAILED(hr))
    {
        pKeyMgr->Release();
        goto Fail;
    }
    m_bKeySinkAdvised = TRUE;

    hrPreserve = pKeyMgr->PreserveKey(tid,
                                      GUID_LiberPyToggleModeKey,
                                      &s_ToggleModeKey,
                                      s_szToggleModeDesc,
                                      (ULONG)(_countof(s_szToggleModeDesc) - 1));
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hrPreserve) &&
            !(m_pThreadMgr && IsSameComObject(pThreadMgr, m_pThreadMgr) && m_bPreservedKey))
        {
            pKeyMgr->UnpreserveKey(GUID_LiberPyToggleModeKey, &s_ToggleModeKey);
        }
        pKeyMgr->Release();
        hr = E_ABORT;
        goto Exit;
    }
    if (SUCCEEDED(hrPreserve))
        m_bPreservedKey = TRUE;

    pKeyMgr->Release();
    pKeyMgr = NULL;
    if (!IsActivationCurrent(ullActivationSeq))
    {
        hr = E_ABORT;
        goto Exit;
    }

    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER,
                                   IID_ITfCategoryMgr, (void **)&pCatMgr)) && pCatMgr)
    {
        if (!IsActivationCurrent(ullActivationSeq))
        {
            pCatMgr->Release();
            hr = E_ABORT;
            goto Exit;
        }
        if (SUCCEEDED(pCatMgr->RegisterGUID(GUID_LiberPyDisplayAttrInput, &gaDisplayAttr)) &&
            IsActivationCurrent(ullActivationSeq))
        {
            m_gaDisplayAttrInput = gaDisplayAttr;
        }
        pCatMgr->Release();
    }
    if (!IsActivationCurrent(ullActivationSeq))
    {
        hr = E_ABORT;
        goto Exit;
    }

    hrFocusDoc = pThreadMgr->GetFocus(&pFocusDoc);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hrFocusDoc) && pFocusDoc)
            pFocusDoc->Release();
        hr = E_ABORT;
        goto Exit;
    }
    if (SUCCEEDED(hrFocusDoc) && pFocusDoc)
    {
        AttachFocusDoc(pFocusDoc);
        pFocusDoc->Release();
        if (!IsActivationCurrent(ullActivationSeq))
        {
            hr = E_ABORT;
            goto Exit;
        }
    }

    InitCompartments(pThreadMgr, tid, ullActivationSeq);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        hr = E_ABORT;
        goto Exit;
    }

    InitLangBar(pThreadMgr, ullActivationSeq);
    if (!IsActivationCurrent(ullActivationSeq))
    {
        hr = E_ABORT;
        goto Exit;
    }

    hr = S_OK;
    goto Exit;

Fail:
    if (IsActivationCurrent(ullActivationSeq))
        DeactivateInternal();

Exit:
    if (pThreadMgr)
        pThreadMgr->Release();
    Release();
    return hr;
}

STDMETHODIMP CLiberPyTextService::Deactivate()
{
    AddRef();
    HRESULT hr = DeactivateInternal();
    Release();
    return hr;
}

HRESULT CLiberPyTextService::DeactivateInternal()
{
    ITfThreadMgr *pThreadMgr;
    TfClientId tid;
    DWORD dwThreadMgrEventSinkCookie;
    DWORD dwThreadFocusSinkCookie;
    BOOL bKeySinkAdvised;
    BOOL bPreservedKey;
    BOOL bDictAcquired;
    ITfContext *pPendingContext;
    ITfContext *pFocusContext;
    DWORD dwTextLayoutSinkCookie;
    ITfContext *pOldCtx;
    ITfComposition *pOldComp;
    PWSTR pwszRestore;
    ULONG cchRestore;
    ITfCompartment *pCompOpenClose;
    ITfCompartment *pCompConversion;
    DWORD dwOpenCloseSinkCookie;
    DWORD dwConversionSinkCookie;
    ITfLangBarItemMgr *pLangBar;
    CLiberPyInputModeButton *pInputModeButton;
    BOOL bLangBarAdded;
    ITfSource *pSource = NULL;
    ITfKeystrokeMgr *pKeyMgr = NULL;

    ++m_cDeactivating;
    ++m_ullActivationSeq;
    ++m_ullFocusSeq;
    ++m_ulGeneration;
    ++m_ulShiftEpoch;

    pThreadMgr = m_pThreadMgr;
    m_pThreadMgr = NULL;
    tid = m_tid;
    m_tid = TF_CLIENTID_NULL;
    dwThreadMgrEventSinkCookie = m_dwThreadMgrEventSinkCookie;
    m_dwThreadMgrEventSinkCookie = TF_INVALID_COOKIE;
    dwThreadFocusSinkCookie = m_dwThreadFocusSinkCookie;
    m_dwThreadFocusSinkCookie = TF_INVALID_COOKIE;
    pCompOpenClose = m_pCompOpenClose;
    m_pCompOpenClose = NULL;
    pCompConversion = m_pCompConversion;
    m_pCompConversion = NULL;
    dwOpenCloseSinkCookie = m_dwOpenCloseSinkCookie;
    m_dwOpenCloseSinkCookie = TF_INVALID_COOKIE;
    dwConversionSinkCookie = m_dwConversionSinkCookie;
    m_dwConversionSinkCookie = TF_INVALID_COOKIE;
    pLangBar = m_pLangBarItemMgr;
    m_pLangBarItemMgr = NULL;
    pInputModeButton = m_pInputModeButton;
    m_pInputModeButton = NULL;
    bLangBarAdded = m_bLangBarAdded;
    m_bLangBarAdded = FALSE;
    bKeySinkAdvised = m_bKeySinkAdvised;
    m_bKeySinkAdvised = FALSE;
    bPreservedKey = m_bPreservedKey;
    m_bPreservedKey = FALSE;
    bDictAcquired = m_bDictAcquired;
    m_bDictAcquired = FALSE;
    m_gaDisplayAttrInput = TF_INVALID_GUIDATOM;
    m_bThreadFocused = FALSE;
    m_bKeyForeground = FALSE;

    pPendingContext = m_pPendingContext;
    m_pPendingContext = NULL;
    m_cPendingOps = 0;
    m_ulPendingGen = m_ulGeneration;

    pFocusContext = m_pFocusContext;
    dwTextLayoutSinkCookie = m_dwTextLayoutSinkCookie;
    m_pFocusContext = NULL;
    m_dwTextLayoutSinkCookie = TF_INVALID_COOKIE;

    pOldCtx = m_pCompContext;
    pOldComp = m_pComposition;
    pwszRestore = m_pwszReplacedText;
    cchRestore = m_cchReplacedText;
    m_pCompContext = NULL;
    m_pComposition = NULL;
    m_pwszReplacedText = NULL;
    m_cchReplacedText = 0;

    LiberPyCoreResetComposition(&m_Core);
    LiberPyCoreCancelShiftTap(&m_Core);
    m_PredictedCore = m_Core;
    LiberPyUiDestroy(&m_Ui);

    if (pPendingContext)
        pPendingContext->Release();

    CancelDetachedComposition(pThreadMgr, tid, pOldCtx, pOldComp, pwszRestore, cchRestore);

    if (pFocusContext)
    {
        if (dwTextLayoutSinkCookie != TF_INVALID_COOKIE)
        {
            ITfSource *pFocusSource = NULL;
            if (SUCCEEDED(pFocusContext->QueryInterface(IID_ITfSource, (void **)&pFocusSource)) && pFocusSource)
            {
                pFocusSource->UnadviseSink(dwTextLayoutSinkCookie);
                pFocusSource->Release();
            }
        }
        pFocusContext->Release();
    }

    if (pInputModeButton)
    {
        pInputModeButton->Detach();
        if (bLangBarAdded && pLangBar)
            pLangBar->RemoveItem(static_cast<ITfLangBarItem *>(pInputModeButton));
        pInputModeButton->Release();
    }

    if (pLangBar)
        pLangBar->Release();

    if (pCompConversion)
    {
        if (dwConversionSinkCookie != TF_INVALID_COOKIE)
        {
            ITfSource *pCompSource = NULL;
            if (SUCCEEDED(pCompConversion->QueryInterface(IID_ITfSource, (void **)&pCompSource)) && pCompSource)
            {
                pCompSource->UnadviseSink(dwConversionSinkCookie);
                pCompSource->Release();
            }
        }
        pCompConversion->Release();
    }

    if (pCompOpenClose)
    {
        if (dwOpenCloseSinkCookie != TF_INVALID_COOKIE)
        {
            ITfSource *pCompSource = NULL;
            if (SUCCEEDED(pCompOpenClose->QueryInterface(IID_ITfSource, (void **)&pCompSource)) && pCompSource)
            {
                pCompSource->UnadviseSink(dwOpenCloseSinkCookie);
                pCompSource->Release();
            }
        }
        pCompOpenClose->Release();
    }

    if (pThreadMgr)
    {
        if (SUCCEEDED(pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeyMgr)) && pKeyMgr)
        {
            if (bPreservedKey)
                pKeyMgr->UnpreserveKey(GUID_LiberPyToggleModeKey, &s_ToggleModeKey);
            if (bKeySinkAdvised)
                pKeyMgr->UnadviseKeyEventSink(tid);
            pKeyMgr->Release();
        }

        if (SUCCEEDED(pThreadMgr->QueryInterface(IID_ITfSource, (void **)&pSource)) && pSource)
        {
            if (dwThreadFocusSinkCookie != TF_INVALID_COOKIE)
                pSource->UnadviseSink(dwThreadFocusSinkCookie);
            if (dwThreadMgrEventSinkCookie != TF_INVALID_COOKIE)
                pSource->UnadviseSink(dwThreadMgrEventSinkCookie);
            pSource->Release();
        }

        pThreadMgr->Release();
    }

    if (bDictAcquired)
        LiberPyDictRelease();

    --m_cDeactivating;
    return S_OK;
}

void CLiberPyTextService::ClearReplacedText()
{
    if (m_pwszReplacedText)
    {
        HeapFree(GetProcessHeap(), 0, m_pwszReplacedText);
        m_pwszReplacedText = NULL;
    }
    m_cchReplacedText = 0;
}

void CLiberPyTextService::ClearCompositionPointers()
{
    ClearReplacedText();
    if (m_pComposition)
    {
        m_pComposition->Release();
        m_pComposition = NULL;
    }
    if (m_pCompContext)
    {
        m_pCompContext->Release();
        m_pCompContext = NULL;
    }
}

void CLiberPyTextService::ClearPendingQueue()
{
    if (m_pPendingContext)
    {
        m_pPendingContext->Release();
        m_pPendingContext = NULL;
    }
    m_cPendingOps = 0;
    m_ulPendingGen = m_ulGeneration;
    m_PredictedCore = m_Core;
}

void CLiberPyTextService::TrackPendingSession(
    _In_ ITfContext *pContext,
    _In_ const LIBERPY_CORE *pPredicted)
{
    if (m_cPendingOps == 0)
    {
        if (m_pPendingContext)
            m_pPendingContext->Release();
        m_pPendingContext = pContext;
        m_pPendingContext->AddRef();
        m_ulPendingGen = m_ulGeneration;
    }
    ++m_cPendingOps;
    m_PredictedCore = *pPredicted;
}

void CLiberPyTextService::OnPendingSessionExecuting(_In_ ULONG ulGeneration, _In_ BOOL bTracked)
{
    if (!bTracked || ulGeneration != m_ulPendingGen || m_cPendingOps == 0)
        return;

    --m_cPendingOps;
    if (m_cPendingOps == 0 && m_pPendingContext)
    {
        m_pPendingContext->Release();
        m_pPendingContext = NULL;
    }
}

void CLiberPyTextService::OnPendingSessionDropped(_In_ ULONG ulGeneration)
{
    if (ulGeneration != m_ulPendingGen || m_cPendingOps == 0)
        return;

    --m_cPendingOps;
    if (m_cPendingOps == 0)
    {
        if (m_pPendingContext)
        {
            m_pPendingContext->Release();
            m_pPendingContext = NULL;
        }
        m_PredictedCore = m_Core;
    }
}

const LIBERPY_CORE *CLiberPyTextService::GetEffectiveCore(
    _In_opt_ ITfContext *pic,
    _Out_ LIBERPY_CORE *pTemp) const
{
    if (m_cPendingOps > 0 && pic && m_pPendingContext && IsSameComObject(pic, m_pPendingContext))
        return &m_PredictedCore;

    if (m_Core.bComposing && (!m_pComposition || !pic || !m_pCompContext || !IsSameComObject(pic, m_pCompContext)))
    {
        *pTemp = m_Core;
        LiberPyCoreResetComposition(pTemp);
        return pTemp;
    }

    return &m_Core;
}

void CLiberPyTextService::DetachFocusContext()
{
    ITfContext *pFocusContext = m_pFocusContext;
    DWORD dwCookie = m_dwTextLayoutSinkCookie;

    ++m_ullFocusSeq;
    m_pFocusContext = NULL;
    m_dwTextLayoutSinkCookie = TF_INVALID_COOKIE;

    if (pFocusContext)
    {
        if (dwCookie != TF_INVALID_COOKIE)
        {
            ITfSource *pSource = NULL;
            if (SUCCEEDED(pFocusContext->QueryInterface(IID_ITfSource, (void **)&pSource)) && pSource)
            {
                pSource->UnadviseSink(dwCookie);
                pSource->Release();
            }
        }
        pFocusContext->Release();
    }
}

void CLiberPyTextService::AttachFocusDoc(_In_opt_ ITfDocumentMgr *pDocMgr)
{
    ITfContext *pTop = NULL;
    ITfSource *pSource = NULL;
    DWORD dwLayoutCookie = TF_INVALID_COOKIE;
    ULONGLONG ullActivationSeq;
    ULONGLONG ullFocusSeq;

    AddRef();
    DetachFocusContext();
    if (!pDocMgr || !m_pThreadMgr)
    {
        Release();
        return;
    }

    ullActivationSeq = m_ullActivationSeq;
    ullFocusSeq = ++m_ullFocusSeq;

    if (FAILED(pDocMgr->GetTop(&pTop)) || !pTop)
    {
        Release();
        return;
    }

    if (!IsActivationCurrent(ullActivationSeq) || m_ullFocusSeq != ullFocusSeq)
    {
        pTop->Release();
        Release();
        return;
    }

    if (SUCCEEDED(pTop->QueryInterface(IID_ITfSource, (void **)&pSource)) && pSource)
    {
        if (!IsActivationCurrent(ullActivationSeq) || m_ullFocusSeq != ullFocusSeq)
        {
            pSource->Release();
            pTop->Release();
            Release();
            return;
        }

        if (FAILED(pSource->AdviseSink(IID_ITfTextLayoutSink,
                                       static_cast<ITfTextLayoutSink *>(this),
                                       &dwLayoutCookie)))
        {
            dwLayoutCookie = TF_INVALID_COOKIE;
        }

        if (!IsActivationCurrent(ullActivationSeq) || m_ullFocusSeq != ullFocusSeq)
        {
            if (dwLayoutCookie != TF_INVALID_COOKIE &&
                !(m_pFocusContext && IsSameComObject(pTop, m_pFocusContext) &&
                  m_dwTextLayoutSinkCookie == dwLayoutCookie))
            {
                pSource->UnadviseSink(dwLayoutCookie);
            }
            pSource->Release();
            pTop->Release();
            Release();
            return;
        }

        m_pFocusContext = pTop;
        m_dwTextLayoutSinkCookie = dwLayoutCookie;
        pSource->Release();
        Release();
        return;
    }

    if (!IsActivationCurrent(ullActivationSeq) || m_ullFocusSeq != ullFocusSeq)
    {
        pTop->Release();
        Release();
        return;
    }

    m_pFocusContext = pTop;
    m_dwTextLayoutSinkCookie = TF_INVALID_COOKIE;
    Release();
}

BOOL CLiberPyTextService::IsContextReadOnly(_In_ ITfContext *pContext)
{
    TF_STATUS status;

    if (!pContext)
        return TRUE;
    ZeroMemory(&status, sizeof(status));
    if (SUCCEEDED(pContext->GetStatus(&status)) && (status.dwDynamicFlags & TS_SD_READONLY))
        return TRUE;
    return FALSE;
}

HRESULT CLiberPyTextService::CancelDetachedComposition(
    _In_opt_ ITfThreadMgr *pThreadMgr,
    _In_ TfClientId tid,
    _In_opt_ ITfContext *pOldCtx,
    _In_opt_ ITfComposition *pOldComp,
    _In_opt_ PWSTR pwszRestore,
    _In_ ULONG cchRestore)
{
    HRESULT hr = S_OK;

    if (!pOldCtx || !pOldComp)
    {
        if (pwszRestore)
            HeapFree(GetProcessHeap(), 0, pwszRestore);
        if (pOldComp)
            pOldComp->Release();
        if (pOldCtx)
            pOldCtx->Release();
        return S_OK;
    }

    IUnknown *pCompId = GetComIdentity(pOldComp);
    if (pThreadMgr && tid != TF_CLIENTID_NULL && pCompId)
    {
        CLiberPyCancelSession *pSession = new CLiberPyCancelSession(pOldCtx, pCompId, pwszRestore, cchRestore);
        if (pSession)
        {
            HRESULT hrSession = S_OK;
            hr = pOldCtx->RequestEditSession(tid,
                                             pSession,
                                             TF_ES_ASYNCDONTCARE | TF_ES_READWRITE,
                                             &hrSession);
            if (SUCCEEDED(hr))
                hr = hrSession;
            pSession->Release();
        }
        else
        {
            if (pwszRestore)
                HeapFree(GetProcessHeap(), 0, pwszRestore);
            hr = E_OUTOFMEMORY;
        }
    }
    else if (pwszRestore)
    {
        HeapFree(GetProcessHeap(), 0, pwszRestore);
    }

    pOldComp->Release();
    pOldCtx->Release();
    return hr;
}

HRESULT CLiberPyTextService::DetachAndCancelActiveComposition(
    _In_opt_ ITfThreadMgr *pThreadMgr,
    _In_ TfClientId tid)
{
    ITfContext *pOldCtx = m_pCompContext;
    ITfComposition *pOldComp = m_pComposition;
    PWSTR pwszRestore = m_pwszReplacedText;
    ULONG cchRestore = m_cchReplacedText;

    m_pCompContext = NULL;
    m_pComposition = NULL;
    m_pwszReplacedText = NULL;
    m_cchReplacedText = 0;
    LiberPyCoreResetComposition(&m_Core);
    if (m_cPendingOps == 0)
        m_PredictedCore = m_Core;
    LiberPyUiHide(&m_Ui);

    return CancelDetachedComposition(pThreadMgr, tid, pOldCtx, pOldComp, pwszRestore, cchRestore);
}

HRESULT CLiberPyTextService::RequestLayoutRefresh(_In_ ITfContext *pContext, _In_opt_ ITfContextView *pViewOpt)
{
    HRESULT hrSession = S_OK;
    CLiberPyLayoutSession *pSession;
    HRESULT hr;

    UNREFERENCED_PARAMETER(pViewOpt);

    if (!m_pThreadMgr || !pContext)
        return E_UNEXPECTED;

    pSession = new CLiberPyLayoutSession(this, pContext, m_ulGeneration);
    if (!pSession)
        return E_OUTOFMEMORY;

    hr = pContext->RequestEditSession(m_tid, pSession, TF_ES_ASYNCDONTCARE | TF_ES_READ, &hrSession);
    pSession->Release();
    return SUCCEEDED(hr) ? hrSession : hr;
}

void CLiberPyTextService::ApplyDisplayAttribute(
    _In_ TfEditCookie ec,
    _In_ ITfContext *pContext,
    _In_ ITfRange *pRange)
{
    ITfProperty *pProp = NULL;
    VARIANT var;

    if (m_gaDisplayAttrInput == TF_INVALID_GUIDATOM || !pContext || !pRange)
        return;

    if (FAILED(pContext->GetProperty(GUID_PROP_ATTRIBUTE, &pProp)) || !pProp)
        return;

    VariantInit(&var);
    V_VT(&var) = VT_I4;
    V_I4(&var) = (LONG)m_gaDisplayAttrInput;
    pProp->SetValue(ec, pRange, &var);
    pProp->Release();
}

void CLiberPyTextService::UpdateUiForRange(
    _In_ TfEditCookie ec,
    _In_ ITfContext *pContext,
    _In_opt_ ITfContextView *pViewOpt,
    _In_ ITfRange *pRange)
{
    ITfContextView *pView = NULL;
    RECT rcAnchor;
    BOOL fClipped = FALSE;
    HWND hwndOwner = NULL;
    LIBERPY_CAND_SNAPSHOT Snapshot;
    HRESULT hr;

    if (!m_bThreadFocused || !m_bKeyForeground || !m_Core.bChineseMode || !m_Core.bComposing ||
        !m_pComposition || !IsSameComObject(pContext, m_pCompContext) ||
        !IsSameComObject(pContext, m_pFocusContext))
    {
        LiberPyUiHide(&m_Ui);
        return;
    }

    if (pViewOpt)
    {
        pView = pViewOpt;
        pView->AddRef();
    }
    else if (FAILED(pContext->GetActiveView(&pView)) || !pView)
    {
        LiberPyUiHide(&m_Ui);
        return;
    }

    SetRectEmpty(&rcAnchor);
    hr = pView->GetTextExt(ec, pRange, &rcAnchor, &fClipped);
    pView->GetWnd(&hwndOwner);
    pView->Release();

    if (FAILED(hr) || !LiberPyUiIsValidAnchorRect(&rcAnchor))
    {
        LiberPyUiHide(&m_Ui);
        return;
    }

    LiberPyCoreMakeSnapshot(&m_Core, &Snapshot);
    LiberPyUiUpdate(&m_Ui, &Snapshot, &rcAnchor, TRUE, hwndOwner);
}

void CLiberPyTextService::UpdateUiForActiveComposition(
    _In_ TfEditCookie ec,
    _In_ ITfContext *pContext,
    _In_opt_ ITfContextView *pViewOpt)
{
    ITfRange *pRange = NULL;

    if (!m_pComposition || !m_Core.bComposing)
    {
        LiberPyUiHide(&m_Ui);
        return;
    }

    if (FAILED(m_pComposition->GetRange(&pRange)) || !pRange)
    {
        LiberPyUiHide(&m_Ui);
        return;
    }

    UpdateUiForRange(ec, pContext, pViewOpt, pRange);
    pRange->Release();
}

HRESULT CLiberPyTextService::ExecuteLayoutSession(
    _In_ TfEditCookie ec,
    _In_ ITfContext *pContext,
    _In_opt_ ITfContextView *pViewOpt,
    _In_ ULONG ulGeneration)
{
    if (!m_pThreadMgr || ulGeneration != m_ulGeneration ||
        !IsSameComObject(pContext, m_pFocusContext) ||
        !IsSameComObject(pContext, m_pCompContext))
    {
        return S_OK;
    }

    UpdateUiForActiveComposition(ec, pContext, pViewOpt);
    return S_OK;
}

HRESULT CLiberPyTextService::ExecuteEditSession(
    _In_ TfEditCookie ec,
    _In_ ITfContext *pContext,
    _In_ LIBERPY_SESSION_OP Op,
    _In_ ULONG ulGeneration,
    _In_ ULONG ulShiftEpoch,
    _In_ BOOL bRequireFocused,
    _In_opt_ const LIBERPY_KEY_EVENT *pKey,
    _In_ UINT uCandIndex,
    _In_ BOOL bCommitRaw,
    _In_ BOOL bTargetState,
    _Out_ BOOL *pbEaten)
{
    LIBERPY_CORE NextCore;
    LIBERPY_KEY_RESULT Res;
    BOOL bCreatedHere = FALSE;
    BOOL bPrevOpen = m_Core.bOpen;
    BOOL bPrevChinese = m_Core.bChineseMode;
    DWORD dwPrevConv = m_dwConversionMode;
    BOOL bExternalOp = (Op == LIBERPY_OP_SET_CHINESE_MODE || Op == LIBERPY_OP_SET_OPEN);
    HRESULT hr = S_OK;

    *pbEaten = FALSE;
    ZeroMemory(&Res, sizeof(Res));

    if (!m_pThreadMgr || ulGeneration != m_ulGeneration)
        return S_OK;

    if (bRequireFocused && !IsSameComObject(pContext, m_pFocusContext))
        return S_OK;

    NextCore = m_Core;
    if (Op == LIBERPY_OP_KEY_EVENT)
    {
        if (!pKey)
            return E_INVALIDARG;
        if (IsShiftVk(pKey->uVKey) && !pKey->bKeyUp && ulShiftEpoch != m_ulShiftEpoch)
            return S_OK;
        if (NextCore.bComposing && (!m_pComposition || !IsSameComObject(pContext, m_pCompContext)))
            LiberPyCoreResetComposition(&NextCore);
        LiberPyCoreProcessKey(&NextCore, pKey, &Res);
    }
    else if (Op == LIBERPY_OP_SELECT_CANDIDATE)
    {
        if (!NextCore.bComposing || !m_pComposition || !IsSameComObject(pContext, m_pCompContext))
            return S_OK;
        LiberPyCoreSelectCandidate(&NextCore, uCandIndex, &Res);
    }
    else if (Op == LIBERPY_OP_TOGGLE_MODE)
    {
        if (NextCore.bComposing && (!m_pComposition || !IsSameComObject(pContext, m_pCompContext)))
        {
            m_Core.bChineseMode = !m_Core.bChineseMode;
            m_Core.bShiftTap = FALSE;
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            LiberPyUiHide(&m_Ui);
            SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
            *pbEaten = TRUE;
            return S_OK;
        }
        LiberPyCoreToggleChineseMode(&NextCore, bCommitRaw, &Res);
    }
    else if (Op == LIBERPY_OP_SET_CHINESE_MODE)
    {
        if (NextCore.bComposing && (!m_pComposition || !IsSameComObject(pContext, m_pCompContext)))
        {
            m_Core.bChineseMode = (bTargetState != FALSE);
            m_Core.bShiftTap = FALSE;
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            LiberPyUiHide(&m_Ui);
            NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
            return S_OK;
        }
        LiberPyCoreSetChineseMode(&NextCore, bTargetState, bCommitRaw, &Res);
    }
    else if (Op == LIBERPY_OP_SET_OPEN || Op == LIBERPY_OP_USER_SET_OPEN)
    {
        if (NextCore.bComposing && (!m_pComposition || !IsSameComObject(pContext, m_pCompContext)))
        {
            m_Core.bOpen = (bTargetState != FALSE);
            m_Core.bShiftTap = FALSE;
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            LiberPyUiHide(&m_Ui);
            if (bExternalOp)
                NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
            else
                SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
            return S_OK;
        }
        LiberPyCoreSetOpen(&NextCore, bTargetState, &Res);
    }

    *pbEaten = Res.bEaten;

    if (!IsDocEditAction(Res.uActions))
    {
        if (m_Core.bComposing && m_pComposition && !IsSameComObject(pContext, m_pCompContext))
        {
            m_Core.bShiftTap = NextCore.bShiftTap;
            m_Core.bChineseMode = NextCore.bChineseMode;
            m_Core.bOpen = NextCore.bOpen;
        }
        else
        {
            m_Core = NextCore;
        }
        if (m_cPendingOps == 0)
            m_PredictedCore = m_Core;
        if (Res.uActions & LIBERPY_ACTION_UPDATE_CANDIDATES)
            UpdateUiForActiveComposition(ec, pContext, NULL);
        else if (Res.uActions & LIBERPY_ACTION_CLOSE_CANDIDATES)
            LiberPyUiHide(&m_Ui);
        if (Res.uActions & LIBERPY_ACTION_MODE_CHANGED)
        {
            if (bExternalOp)
                NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
            else
                SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
        }
        return S_OK;
    }

    if (IsContextReadOnly(pContext))
    {
        *pbEaten = FALSE;
        if (m_cPendingOps > 0)
        {
            ++m_ulGeneration;
            ClearPendingQueue();
        }
        else
        {
            m_PredictedCore = m_Core;
        }
        LiberPyUiHide(&m_Ui);
        return TS_E_READONLY;
    }

    if (!m_pComposition &&
        (Res.uActions & (LIBERPY_ACTION_START_COMP | LIBERPY_ACTION_COMMIT_TEXT)))
    {
        ITfRange *pInsertRange = NULL;
        ITfInsertAtSelection *pInsert = NULL;
        ITfContextComposition *pContextComp = NULL;
        ITfComposition *pNewComp = NULL;
        PWSTR pwszCaptured = NULL;
        ULONG cchCaptured = 0;

        hr = pContext->QueryInterface(IID_ITfInsertAtSelection, (void **)&pInsert);
        if (SUCCEEDED(hr) && pInsert)
        {
            hr = pInsert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, NULL, 0, &pInsertRange);
            pInsert->Release();
            if (FAILED(hr) && pInsertRange)
            {
                pInsertRange->Release();
                pInsertRange = NULL;
            }
        }

        if (FAILED(hr) || !pInsertRange)
        {
            TF_SELECTION sel;
            ULONG cFetched = 0;
            ZeroMemory(&sel, sizeof(sel));
            hr = pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &cFetched);
            if (SUCCEEDED(hr) && cFetched > 0 && sel.range)
            {
                pInsertRange = sel.range;
            }
            else
            {
                if (sel.range)
                    sel.range->Release();
                if (SUCCEEDED(hr))
                    hr = TF_E_NOSELECTION;
            }
        }

        if (SUCCEEDED(hr) && pInsertRange)
        {
            hr = pContext->QueryInterface(IID_ITfContextComposition, (void **)&pContextComp);
            if (SUCCEEDED(hr) && pContextComp)
            {
                hr = pContextComp->StartComposition(ec,
                                                    pInsertRange,
                                                    static_cast<ITfCompositionSink *>(this),
                                                    &pNewComp);
                pContextComp->Release();
            }
            if (SUCCEEDED(hr) && pNewComp && (Res.uActions & LIBERPY_ACTION_START_COMP))
                CaptureRangeText(ec, pInsertRange, &pwszCaptured, &cchCaptured);
        }
        if (pInsertRange)
            pInsertRange->Release();

        if (FAILED(hr) || !pNewComp)
        {
            if (pwszCaptured)
                HeapFree(GetProcessHeap(), 0, pwszCaptured);
            *pbEaten = FALSE;
            if (m_cPendingOps > 0)
            {
                ++m_ulGeneration;
                ClearPendingQueue();
            }
            else
            {
                m_PredictedCore = m_Core;
            }
            LiberPyUiHide(&m_Ui);
            return FAILED(hr) ? hr : TF_E_COMPOSITION_REJECTED;
        }

        ClearCompositionPointers();
        m_pComposition = pNewComp;
        m_pCompContext = pContext;
        m_pCompContext->AddRef();
        m_pwszReplacedText = pwszCaptured;
        m_cchReplacedText = cchCaptured;
        bCreatedHere = TRUE;
    }

    if (!m_pComposition || !IsSameComObject(pContext, m_pCompContext))
    {
        LiberPyCoreResetComposition(&m_Core);
        if (m_cPendingOps == 0)
            m_PredictedCore = m_Core;
        LiberPyUiHide(&m_Ui);
        return S_OK;
    }

    if (Res.uActions & LIBERPY_ACTION_CANCEL_COMP)
    {
        ITfRange *pRange = NULL;
        if (SUCCEEDED(m_pComposition->GetRange(&pRange)) && pRange)
        {
            hr = RestoreRangeAndSelection(ec, pContext, pRange, m_pwszReplacedText, m_cchReplacedText);
            pRange->Release();
        }
        m_pComposition->EndComposition(ec);
        ClearCompositionPointers();
        m_Core = NextCore;
        if (m_cPendingOps == 0)
            m_PredictedCore = m_Core;
        LiberPyUiHide(&m_Ui);
        if (Res.uActions & LIBERPY_ACTION_MODE_CHANGED)
        {
            if (bExternalOp)
                NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
            else
                SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
        }
        return hr;
    }

    if ((Res.uActions & LIBERPY_ACTION_COMMIT_TEXT) && (Res.uActions & LIBERPY_ACTION_UPDATE_COMP))
    {
        WCHAR szCombined[LIBERPY_MAX_PINYIN + LIBERPY_MAX_DISPLAY + 2];
        SIZE_T cchCommit = wcslen(Res.szCommit);
        SIZE_T cchComp = wcslen(Res.szComp);
        ITfRange *pRange = NULL;

        if (cchCommit + cchComp >= _countof(szCombined))
            return E_UNEXPECTED;

        CopyMemory(szCombined, Res.szCommit, cchCommit * sizeof(WCHAR));
        CopyMemory(szCombined + cchCommit, Res.szComp, (cchComp + 1) * sizeof(WCHAR));

        hr = m_pComposition->GetRange(&pRange);
        if (SUCCEEDED(hr) && pRange)
        {
            hr = pRange->SetText(ec, 0, szCombined, (LONG)(cchCommit + cchComp));
            if (SUCCEEDED(hr))
            {
                ITfRange *pNewStart = NULL;
                hr = pRange->Clone(&pNewStart);
                if (SUCCEEDED(hr) && pNewStart)
                {
                    LONG cchShifted = 0;
                    hr = pNewStart->ShiftStart(ec, (LONG)cchCommit, &cchShifted, NULL);
                    if (SUCCEEDED(hr) && cchShifted == (LONG)cchCommit)
                        hr = m_pComposition->ShiftStart(ec, pNewStart);
                    else if (SUCCEEDED(hr))
                        hr = E_FAIL;
                    pNewStart->Release();
                }
            }
            pRange->Release();
        }

        if (SUCCEEDED(hr))
        {
            ITfRange *pCompRange = NULL;
            ClearReplacedText();
            m_Core = NextCore;
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            if (SUCCEEDED(m_pComposition->GetRange(&pCompRange)) && pCompRange)
            {
                TF_SELECTION sel;
                ApplyDisplayAttribute(ec, pContext, pCompRange);
                UpdateUiForRange(ec, pContext, NULL, pCompRange);
                pCompRange->Collapse(ec, TF_ANCHOR_END);
                sel.range = pCompRange;
                sel.style.ase = TF_AE_END;
                sel.style.fInterimChar = FALSE;
                pContext->SetSelection(ec, 1, &sel);
                pCompRange->Release();
            }
        }
        else if (m_cPendingOps > 0)
        {
            ++m_ulGeneration;
            ClearPendingQueue();
        }
        else
        {
            m_PredictedCore = m_Core;
        }
        return hr;
    }

    if (Res.uActions & LIBERPY_ACTION_COMMIT_TEXT)
    {
        ITfRange *pRange = NULL;
        hr = m_pComposition->GetRange(&pRange);
        if (SUCCEEDED(hr) && pRange)
        {
            hr = pRange->SetText(ec, 0, Res.szCommit, (LONG)wcslen(Res.szCommit));
            if (SUCCEEDED(hr))
            {
                TF_SELECTION sel;
                pRange->Collapse(ec, TF_ANCHOR_END);
                sel.range = pRange;
                sel.style.ase = TF_AE_END;
                sel.style.fInterimChar = FALSE;
                pContext->SetSelection(ec, 1, &sel);
            }
            pRange->Release();
        }
        if (SUCCEEDED(hr))
        {
            m_pComposition->EndComposition(ec);
            ClearCompositionPointers();
            m_Core = NextCore;
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            LiberPyUiHide(&m_Ui);
            if (Res.uActions & LIBERPY_ACTION_MODE_CHANGED)
            {
                if (bExternalOp)
                    NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
                else
                    SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
            }
        }
        else
        {
            if (bCreatedHere)
            {
                m_pComposition->EndComposition(ec);
                ClearCompositionPointers();
                LiberPyUiHide(&m_Ui);
            }
            if (m_cPendingOps > 0)
            {
                ++m_ulGeneration;
                ClearPendingQueue();
            }
            else
            {
                m_PredictedCore = m_Core;
            }
            *pbEaten = FALSE;
        }
        return hr;
    }

    if (Res.uActions & LIBERPY_ACTION_UPDATE_COMP)
    {
        ITfRange *pRange = NULL;
        hr = m_pComposition->GetRange(&pRange);
        if (SUCCEEDED(hr) && pRange)
        {
            hr = pRange->SetText(ec, 0, Res.szComp, (LONG)wcslen(Res.szComp));
            if (SUCCEEDED(hr))
            {
                TF_SELECTION sel;
                m_Core = NextCore;
                if (m_cPendingOps == 0)
                    m_PredictedCore = m_Core;
                ApplyDisplayAttribute(ec, pContext, pRange);
                UpdateUiForRange(ec, pContext, NULL, pRange);
                pRange->Collapse(ec, TF_ANCHOR_END);
                sel.range = pRange;
                sel.style.ase = TF_AE_END;
                sel.style.fInterimChar = FALSE;
                pContext->SetSelection(ec, 1, &sel);
            }
            pRange->Release();
        }

        if (FAILED(hr))
        {
            if (bCreatedHere)
            {
                m_pComposition->EndComposition(ec);
                ClearCompositionPointers();
            }
            if (m_cPendingOps > 0)
            {
                ++m_ulGeneration;
                ClearPendingQueue();
            }
            else
            {
                m_PredictedCore = m_Core;
            }
            *pbEaten = FALSE;
            LiberPyUiHide(&m_Ui);
        }
        return hr;
    }

    return S_OK;
}

VOID CLiberPyTextService::OnCandidateSelected(_In_opt_ PVOID pUserData, _In_ UINT uCandIndex)
{
    CLiberPyTextService *pThis = static_cast<CLiberPyTextService *>(pUserData);
    HRESULT hrSession = S_OK;
    HRESULT hr;
    CLiberPyEditSession *pSession;
    LIBERPY_CORE Preview;
    LIBERPY_KEY_RESULT PreviewRes;

    if (!pThis || !pThis->m_pThreadMgr || !pThis->m_Core.bComposing ||
        !pThis->m_pCompContext || !pThis->m_pComposition)
    {
        return;
    }

    Preview = (pThis->m_cPendingOps > 0 && pThis->m_pPendingContext &&
               IsSameComObject(pThis->m_pCompContext, pThis->m_pPendingContext))
                  ? pThis->m_PredictedCore
                  : pThis->m_Core;
    if (!LiberPyCoreSelectCandidate(&Preview, uCandIndex, &PreviewRes))
        return;

    pSession = new CLiberPyEditSession(pThis,
                                       pThis->m_pCompContext,
                                       LIBERPY_OP_SELECT_CANDIDATE,
                                       pThis->m_ulGeneration,
                                       pThis->m_ulShiftEpoch,
                                       TRUE,
                                       NULL,
                                       uCandIndex,
                                       FALSE);
    if (!pSession)
        return;

    hr = pThis->m_pCompContext->RequestEditSession(pThis->m_tid,
                                                   pSession,
                                                   TF_ES_ASYNCDONTCARE | TF_ES_READWRITE,
                                                   &hrSession);
    if (SUCCEEDED(hr) && !pSession->m_bRan && (hrSession == TF_S_ASYNC || hrSession == TS_S_ASYNC))
    {
        pSession->m_bTrackedPending = TRUE;
        pThis->TrackPendingSession(pThis->m_pCompContext, &Preview);
    }
    pSession->Release();
}

STDMETHODIMP CLiberPyTextService::OnSetFocus(BOOL fForeground)
{
    m_bKeyForeground = (fForeground != FALSE);
    if (!m_bKeyForeground)
    {
        LiberPyCoreCancelShiftTap(&m_Core);
        LiberPyUiHide(&m_Ui);
    }
    else if (m_bThreadFocused && m_Core.bChineseMode && m_Core.bComposing && m_pComposition &&
             m_pFocusContext && IsSameComObject(m_pFocusContext, m_pCompContext))
    {
        RequestLayoutRefresh(m_pFocusContext, NULL);
    }
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten)
{
    LIBERPY_KEY_EVENT ev;
    LIBERPY_CORE ViewCore;
    const LIBERPY_CORE *pEff;

    if (!pfEaten)
        return E_INVALIDARG;
    *pfEaten = FALSE;

    if (!m_pThreadMgr || !pic)
        return S_OK;

    BuildKeyEvent(wParam, lParam, FALSE, &ev);

    /* Clear a pending single-tap Shift when another key is pressed before Shift-up in IMM/msctfime. */
    if (!IsShiftVk(ev.uVKey) &&
        (m_Core.bShiftTap ||
         (m_cPendingOps > 0 && m_pPendingContext && IsSameComObject(pic, m_pPendingContext) && m_PredictedCore.bShiftTap)))
    {
        ++m_ulShiftEpoch;
        LiberPyCoreCancelShiftTap(&m_Core);
        LiberPyCoreCancelShiftTap(&m_PredictedCore);
    }

    pEff = GetEffectiveCore(pic, &ViewCore);
    if (!pEff->bComposing && IsContextReadOnly(pic) && !IsShiftVk(ev.uVKey))
        return S_OK;

    *pfEaten = LiberPyCoreTestKey(pEff, &ev);
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten)
{
    LIBERPY_KEY_EVENT ev;
    LIBERPY_CORE ViewCore;
    const LIBERPY_CORE *pEff;

    if (!pfEaten)
        return E_INVALIDARG;
    *pfEaten = FALSE;

    if (!m_pThreadMgr || !pic)
        return S_OK;

    BuildKeyEvent(wParam, lParam, TRUE, &ev);
    pEff = GetEffectiveCore(pic, &ViewCore);
    *pfEaten = LiberPyCoreTestKey(pEff, &ev);
    return S_OK;
}

HRESULT CLiberPyTextService::HandleKey(
    _In_ ITfContext *pic,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _In_ BOOL bKeyUp,
    _Out_ BOOL *pfEaten)
{
    LIBERPY_KEY_EVENT ev;
    LIBERPY_CORE Preview;
    LIBERPY_KEY_RESULT PreviewRes;

    *pfEaten = FALSE;
    if (!m_pThreadMgr || !pic)
        return S_OK;

    m_bThreadFocused = TRUE;
    if (!m_pFocusContext || !IsSameComObject(pic, m_pFocusContext))
    {
        ITfDocumentMgr *pDoc = NULL;
        if (SUCCEEDED(pic->GetDocumentMgr(&pDoc)) && pDoc)
        {
            AttachFocusDoc(pDoc);
            pDoc->Release();
        }
    }

    if (m_cPendingOps > 0 && m_pPendingContext && !IsSameComObject(pic, m_pPendingContext))
    {
        ++m_ulGeneration;
        ClearPendingQueue();
    }

    BuildKeyEvent(wParam, lParam, bKeyUp, &ev);

    BOOL bHasPendingOnPic = (m_cPendingOps > 0 && m_pPendingContext && IsSameComObject(pic, m_pPendingContext));
    BOOL bDifferentCompContext = (!bHasPendingOnPic && m_Core.bComposing && m_pCompContext &&
                                  !IsSameComObject(pic, m_pCompContext));

    Preview = bHasPendingOnPic ? m_PredictedCore : m_Core;
    if (bDifferentCompContext)
        LiberPyCoreResetComposition(&Preview);
    LiberPyCoreProcessKey(&Preview, &ev, &PreviewRes);
    if (!PreviewRes.bEaten)
    {
        if (!bKeyUp && !IsShiftVk(ev.uVKey))
        {
            ++m_ulShiftEpoch;
            LiberPyCoreCancelShiftTap(&m_Core);
            if (bHasPendingOnPic)
                LiberPyCoreCancelShiftTap(&m_PredictedCore);
        }
        return S_OK;
    }

    if (!bHasPendingOnPic && !IsDocEditAction(PreviewRes.uActions))
    {
        BOOL bPrevOpen = m_Core.bOpen;
        BOOL bPrevChinese = m_Core.bChineseMode;
        DWORD dwPrevConv = m_dwConversionMode;

        if (bDifferentCompContext)
        {
            m_Core.bShiftTap = Preview.bShiftTap;
            m_Core.bChineseMode = Preview.bChineseMode;
            m_Core.bOpen = Preview.bOpen;
        }
        else
        {
            m_Core = Preview;
        }
        m_PredictedCore = m_Core;
        *pfEaten = TRUE;
        if (!bDifferentCompContext && (PreviewRes.uActions & LIBERPY_ACTION_UPDATE_CANDIDATES))
            RequestLayoutRefresh(pic, NULL);
        else if (PreviewRes.uActions & LIBERPY_ACTION_CLOSE_CANDIDATES)
            LiberPyUiHide(&m_Ui);
        if (PreviewRes.uActions & LIBERPY_ACTION_MODE_CHANGED)
            SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
        return S_OK;
    }

    if (bDifferentCompContext)
        DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);

    if (!bHasPendingOnPic && !m_Core.bComposing && IsContextReadOnly(pic) && IsDocEditAction(PreviewRes.uActions))
        return S_OK;

    CLiberPyEditSession *pSession = new CLiberPyEditSession(this,
                                                            pic,
                                                            LIBERPY_OP_KEY_EVENT,
                                                            m_ulGeneration,
                                                            m_ulShiftEpoch,
                                                            TRUE,
                                                            &ev,
                                                            0,
                                                            FALSE);
    if (!pSession)
        return E_OUTOFMEMORY;

    HRESULT hrSession = E_FAIL;
    HRESULT hr = pic->RequestEditSession(m_tid, pSession, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
    if (SUCCEEDED(hr))
    {
        if (pSession->m_bRan)
        {
            *pfEaten = pSession->m_bEaten && SUCCEEDED(pSession->m_hrResult);
        }
        else if (hrSession == TF_S_ASYNC || hrSession == TS_S_ASYNC)
        {
            pSession->m_bTrackedPending = TRUE;
            TrackPendingSession(pic, &Preview);
            *pfEaten = TRUE;
        }
    }
    pSession->Release();
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten)
{
    if (!pfEaten)
        return E_INVALIDARG;
    return HandleKey(pic, wParam, lParam, FALSE, pfEaten);
}

STDMETHODIMP CLiberPyTextService::OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten)
{
    if (!pfEaten)
        return E_INVALIDARG;
    return HandleKey(pic, wParam, lParam, TRUE, pfEaten);
}

STDMETHODIMP CLiberPyTextService::OnPreservedKey(ITfContext *pic, REFGUID rguid, BOOL *pfEaten)
{
    if (!pfEaten)
        return E_INVALIDARG;
    *pfEaten = FALSE;

    if (!m_pThreadMgr || !IsEqualGUID(rguid, GUID_LiberPyToggleModeKey))
        return S_OK;

    if (!m_Core.bOpen)
    {
        ApplyUserOpenMode(TRUE);
        *pfEaten = TRUE;
        return S_OK;
    }

    BOOL bPendingSame = (pic && m_cPendingOps > 0 && m_pPendingContext && IsSameComObject(pic, m_pPendingContext));
    BOOL bCompSame = (pic && m_Core.bComposing && m_pCompContext && m_pComposition &&
                      IsSameComObject(pic, m_pCompContext));

    if (bPendingSame || bCompSame)
    {
        LIBERPY_CORE Preview = bPendingSame ? m_PredictedCore : m_Core;
        LIBERPY_KEY_RESULT PreviewRes;
        LiberPyCoreToggleChineseMode(&Preview, TRUE, &PreviewRes);

        CLiberPyEditSession *pSession = new CLiberPyEditSession(this,
                                                                pic,
                                                                LIBERPY_OP_TOGGLE_MODE,
                                                                m_ulGeneration,
                                                                m_ulShiftEpoch,
                                                                FALSE,
                                                                NULL,
                                                                0,
                                                                TRUE);
        if (!pSession)
            return E_OUTOFMEMORY;

        HRESULT hrSession = S_OK;
        HRESULT hr = pic->RequestEditSession(m_tid, pSession, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
        if (SUCCEEDED(hr) && !pSession->m_bRan && (hrSession == TF_S_ASYNC || hrSession == TS_S_ASYNC))
        {
            pSession->m_bTrackedPending = TRUE;
            TrackPendingSession(pic, &Preview);
        }
        pSession->Release();
    }
    else
    {
        BOOL bPrevOpen = m_Core.bOpen;
        BOOL bPrevChinese = m_Core.bChineseMode;
        DWORD dwPrevConv = m_dwConversionMode;

        ++m_ulShiftEpoch;
        m_Core.bShiftTap = FALSE;
        m_Core.bChineseMode = !m_Core.bChineseMode;
        if (m_cPendingOps == 0)
            m_PredictedCore = m_Core;
        LiberPyUiHide(&m_Ui);
        SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
    }

    *pfEaten = TRUE;
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnInitDocumentMgr(ITfDocumentMgr *pdim)
{
    UNREFERENCED_PARAMETER(pdim);
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnUninitDocumentMgr(ITfDocumentMgr *pdim)
{
    ITfContext *pTop = NULL;

    if (!pdim)
        return S_OK;

    if (SUCCEEDED(pdim->GetTop(&pTop)) && pTop)
    {
        if (m_pFocusContext && IsSameComObject(pTop, m_pFocusContext))
        {
            ++m_ulGeneration;
            ClearPendingQueue();
            DetachFocusContext();
            LiberPyUiHide(&m_Ui);
        }
        if (m_pCompContext && IsSameComObject(pTop, m_pCompContext))
        {
            ++m_ulGeneration;
            ClearCompositionPointers();
            LiberPyCoreResetComposition(&m_Core);
            ClearPendingQueue();
            LiberPyUiHide(&m_Ui);
        }
        pTop->Release();
    }
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnSetFocus(ITfDocumentMgr *pdimFocus, ITfDocumentMgr *pdimPrevFocus)
{
    UNREFERENCED_PARAMETER(pdimPrevFocus);

    ++m_ulGeneration;
    ++m_ulShiftEpoch;
    LiberPyCoreCancelShiftTap(&m_Core);
    ClearPendingQueue();
    LiberPyUiHide(&m_Ui);
    AttachFocusDoc(pdimFocus);

    if (pdimFocus && m_bThreadFocused && m_bKeyForeground &&
        m_Core.bChineseMode && m_Core.bComposing && m_pComposition && m_pFocusContext && m_pCompContext &&
        IsSameComObject(m_pFocusContext, m_pCompContext))
    {
        RequestLayoutRefresh(m_pFocusContext, NULL);
    }

    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnPushContext(ITfContext *pic)
{
    ITfDocumentMgr *pFocusDoc = NULL;
    ITfDocumentMgr *pPicDoc = NULL;

    if (!m_pThreadMgr || !pic)
        return S_OK;

    if (SUCCEEDED(m_pThreadMgr->GetFocus(&pFocusDoc)) && pFocusDoc)
    {
        if (SUCCEEDED(pic->GetDocumentMgr(&pPicDoc)) && pPicDoc)
        {
            if (IsSameComObject(pFocusDoc, pPicDoc))
                AttachFocusDoc(pFocusDoc);
            pPicDoc->Release();
        }
        pFocusDoc->Release();
    }
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnPopContext(ITfContext *pic)
{
    if (!pic)
        return S_OK;

    if (m_pFocusContext && IsSameComObject(pic, m_pFocusContext))
    {
        ++m_ulGeneration;
        ClearPendingQueue();
        DetachFocusContext();
        LiberPyUiHide(&m_Ui);
    }

    if (m_pCompContext && IsSameComObject(pic, m_pCompContext))
    {
        ++m_ulGeneration;
        ClearCompositionPointers();
        LiberPyCoreResetComposition(&m_Core);
        ClearPendingQueue();
        LiberPyUiHide(&m_Ui);
    }

    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnSetThreadFocus()
{
    m_bThreadFocused = TRUE;
    if (m_bKeyForeground && m_Core.bChineseMode && m_Core.bComposing && m_pComposition &&
        m_pFocusContext && m_pCompContext && IsSameComObject(m_pFocusContext, m_pCompContext))
    {
        RequestLayoutRefresh(m_pFocusContext, NULL);
    }
    NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnKillThreadFocus()
{
    m_bThreadFocused = FALSE;
    LiberPyCoreCancelShiftTap(&m_Core);
    LiberPyUiHide(&m_Ui);
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnLayoutChange(ITfContext *pic, TfLayoutCode lcode, ITfContextView *pView)
{
    if (!m_pThreadMgr || !pic)
        return S_OK;

    if (!m_Core.bComposing || !m_pComposition || !IsSameComObject(pic, m_pCompContext))
        return S_OK;

    if (lcode == TF_LC_DESTROY || !m_bThreadFocused || !m_bKeyForeground ||
        !IsSameComObject(pic, m_pFocusContext))
    {
        LiberPyUiHide(&m_Ui);
        return S_OK;
    }

    RequestLayoutRefresh(pic, pView);
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition *pComposition)
{
    UNREFERENCED_PARAMETER(ecWrite);

    if (m_pComposition && (!pComposition || IsSameComObject(pComposition, m_pComposition)))
    {
        ++m_ulGeneration;
        ClearCompositionPointers();
        LiberPyCoreResetComposition(&m_Core);
        ClearPendingQueue();
        LiberPyUiHide(&m_Ui);
    }
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo **ppEnum)
{
    if (!ppEnum)
        return E_INVALIDARG;
    *ppEnum = NULL;

    CEnumLiberPyDisplayAttributeInfo *pEnum = new CEnumLiberPyDisplayAttributeInfo();
    if (!pEnum)
        return E_OUTOFMEMORY;

    *ppEnum = pEnum;
    return S_OK;
}

STDMETHODIMP CLiberPyTextService::GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo **ppInfo)
{
    if (!ppInfo)
        return E_INVALIDARG;
    *ppInfo = NULL;

    if (!IsEqualGUID(guid, GUID_LiberPyDisplayAttrInput))
        return E_INVALIDARG;

    CLiberPyDisplayAttributeInfo *pInfo = new CLiberPyDisplayAttributeInfo();
    if (!pInfo)
        return E_OUTOFMEMORY;

    *ppInfo = pInfo;
    return S_OK;
}

HRESULT CLiberPyTextService::ReadCompartmentDword(_In_opt_ ITfCompartment *pComp, _Out_ LONG *plValue)
{
    VARIANT var;
    HRESULT hr;

    if (!plValue)
        return E_POINTER;
    *plValue = 0;
    if (!pComp)
        return E_POINTER;

    VariantInit(&var);
    hr = pComp->GetValue(&var);
    if (hr == S_OK)
    {
        if (var.vt == VT_I4)
        {
            *plValue = var.lVal;
            VariantClear(&var);
            return S_OK;
        }
        VariantClear(&var);
        return DISP_E_TYPEMISMATCH;
    }
    if (hr == S_FALSE && var.vt == VT_EMPTY)
    {
        VariantClear(&var);
        return S_FALSE;
    }
    VariantClear(&var);
    return FAILED(hr) ? hr : E_UNEXPECTED;
}

HRESULT CLiberPyTextService::WriteCompartmentDword(_In_opt_ ITfCompartment *pComp, _In_ LONG lValue)
{
    VARIANT var;
    HRESULT hr;

    if (!pComp || !m_pThreadMgr || m_tid == TF_CLIENTID_NULL)
        return S_OK;

    VariantInit(&var);
    var.vt = VT_I4;
    var.lVal = lValue;

    ++m_cInternalCompWrite;
    hr = pComp->SetValue(m_tid, &var);
    --m_cInternalCompWrite;
    return hr;
}

void CLiberPyTextService::InitCompartments(
    _In_ ITfThreadMgr *pThreadMgr,
    _In_ TfClientId tid,
    _In_ ULONGLONG ullActivationSeq)
{
    ITfCompartmentMgr *pCompMgr = NULL;
    ITfCompartment *pOpen = NULL;
    ITfCompartment *pConv = NULL;
    ITfSource *pSource = NULL;
    DWORD dwOpenCookie = TF_INVALID_COOKIE;
    DWORD dwConvCookie = TF_INVALID_COOKIE;
    LONG lVal = 0;
    HRESULT hr;

    UNREFERENCED_PARAMETER(tid);

    if (FAILED(pThreadMgr->QueryInterface(IID_ITfCompartmentMgr, (void **)&pCompMgr)) || !pCompMgr)
        return;

    if (!IsActivationCurrent(ullActivationSeq))
    {
        pCompMgr->Release();
        return;
    }

    if (SUCCEEDED(pCompMgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &pOpen)) && pOpen)
    {
        if (!IsActivationCurrent(ullActivationSeq))
        {
            pOpen->Release();
            pCompMgr->Release();
            return;
        }

        m_pCompOpenClose = pOpen;
        hr = ReadCompartmentDword(pOpen, &lVal);
        if (!IsActivationCurrent(ullActivationSeq))
        {
            pCompMgr->Release();
            return;
        }
        if (hr == S_OK)
        {
            m_Core.bOpen = (lVal != 0);
        }
        else if (hr == S_FALSE)
        {
            m_Core.bOpen = TRUE;
            WriteCompartmentDword(pOpen, 1);
            if (!IsActivationCurrent(ullActivationSeq))
            {
                pCompMgr->Release();
                return;
            }
        }

        if (SUCCEEDED(pOpen->QueryInterface(IID_ITfSource, (void **)&pSource)) && pSource)
        {
            hr = pSource->AdviseSink(IID_ITfCompartmentEventSink,
                                     static_cast<ITfCompartmentEventSink *>(this),
                                     &dwOpenCookie);
            if (!IsActivationCurrent(ullActivationSeq))
            {
                if (SUCCEEDED(hr) && dwOpenCookie != TF_INVALID_COOKIE)
                    pSource->UnadviseSink(dwOpenCookie);
                pSource->Release();
                pCompMgr->Release();
                return;
            }
            if (SUCCEEDED(hr))
                m_dwOpenCloseSinkCookie = dwOpenCookie;
            pSource->Release();
            pSource = NULL;
        }
    }

    if (SUCCEEDED(pCompMgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &pConv)) && pConv)
    {
        if (!IsActivationCurrent(ullActivationSeq))
        {
            pConv->Release();
            pCompMgr->Release();
            return;
        }

        m_pCompConversion = pConv;
        hr = ReadCompartmentDword(pConv, &lVal);
        if (!IsActivationCurrent(ullActivationSeq))
        {
            pCompMgr->Release();
            return;
        }
        if (hr == S_OK)
        {
            m_dwConversionMode = (DWORD)lVal;
            m_Core.bChineseMode = ((m_dwConversionMode & TF_CONVERSIONMODE_NATIVE) != 0);
        }
        else if (hr == S_FALSE)
        {
            m_dwConversionMode = LIBERPY_DEFAULT_CONVERSION;
            m_Core.bChineseMode = TRUE;
            WriteCompartmentDword(pConv, (LONG)m_dwConversionMode);
            if (!IsActivationCurrent(ullActivationSeq))
            {
                pCompMgr->Release();
                return;
            }
        }

        if (SUCCEEDED(pConv->QueryInterface(IID_ITfSource, (void **)&pSource)) && pSource)
        {
            hr = pSource->AdviseSink(IID_ITfCompartmentEventSink,
                                     static_cast<ITfCompartmentEventSink *>(this),
                                     &dwConvCookie);
            if (!IsActivationCurrent(ullActivationSeq))
            {
                if (SUCCEEDED(hr) && dwConvCookie != TF_INVALID_COOKIE)
                    pSource->UnadviseSink(dwConvCookie);
                pSource->Release();
                pCompMgr->Release();
                return;
            }
            if (SUCCEEDED(hr))
                m_dwConversionSinkCookie = dwConvCookie;
            pSource->Release();
        }
    }

    m_PredictedCore = m_Core;
    pCompMgr->Release();
}

void CLiberPyTextService::InitLangBar(
    _In_ ITfThreadMgr *pThreadMgr,
    _In_ ULONGLONG ullActivationSeq)
{
    ITfLangBarItemMgr *pLangBar = NULL;
    CLiberPyInputModeButton *pBtn = NULL;
    HRESULT hr;

    if (FAILED(pThreadMgr->QueryInterface(IID_ITfLangBarItemMgr, (void **)&pLangBar)) || !pLangBar)
        return;

    if (!IsActivationCurrent(ullActivationSeq))
    {
        pLangBar->Release();
        return;
    }

    pBtn = new CLiberPyInputModeButton(this);
    if (!pBtn)
    {
        pLangBar->Release();
        return;
    }

    m_pLangBarItemMgr = pLangBar;
    m_pInputModeButton = pBtn;
    pLangBar->AddRef();
    pBtn->AddRef();
    hr = pLangBar->AddItem(static_cast<ITfLangBarItem *>(pBtn));
    if (!IsActivationCurrent(ullActivationSeq))
    {
        if (SUCCEEDED(hr) && m_pInputModeButton != pBtn)
            pLangBar->RemoveItem(static_cast<ITfLangBarItem *>(pBtn));
        pBtn->Release();
        pLangBar->Release();
        return;
    }

    if (SUCCEEDED(hr))
    {
        m_bLangBarAdded = TRUE;
    }
    else
    {
        m_pInputModeButton = NULL;
        m_pLangBarItemMgr = NULL;
        pBtn->Detach();
        pBtn->Release();
        pLangBar->Release();
    }

    pBtn->Release();
    pLangBar->Release();
}

void CLiberPyTextService::NotifyInputModeChanged(_In_ DWORD dwFlags)
{
    CLiberPyInputModeButton *pBtn = m_pInputModeButton;
    if (!pBtn || m_cNotifyDepth >= 4)
        return;

    ++m_cNotifyDepth;
    AddRef();
    pBtn->AddRef();
    pBtn->NotifyUpdate(dwFlags);
    pBtn->Release();
    --m_cNotifyDepth;
    Release();
}

void CLiberPyTextService::SyncCoreToCompartments(
    _In_ BOOL bPrevOpen,
    _In_ BOOL bPrevChinese,
    _In_ DWORD dwPrevConv)
{
    if (!m_pThreadMgr || m_cDeactivating > 0)
        return;

    AddRef();
    ULONGLONG ullSeq = m_ullActivationSeq;

    if (m_Core.bOpen != bPrevOpen)
    {
        HRESULT hr = WriteCompartmentDword(m_pCompOpenClose, m_Core.bOpen ? 1 : 0);
        if (!IsActivationCurrent(ullSeq))
        {
            Release();
            return;
        }
        if (FAILED(hr))
            m_Core.bOpen = bPrevOpen;
    }

    if (m_Core.bChineseMode != bPrevChinese)
    {
        DWORD dwTargetConv = m_Core.bChineseMode
                                 ? (dwPrevConv | TF_CONVERSIONMODE_NATIVE)
                                 : (dwPrevConv & ~TF_CONVERSIONMODE_NATIVE);
        HRESULT hr = WriteCompartmentDword(m_pCompConversion, (LONG)dwTargetConv);
        if (!IsActivationCurrent(ullSeq))
        {
            Release();
            return;
        }
        if (FAILED(hr))
        {
            m_Core.bChineseMode = bPrevChinese;
            m_dwConversionMode = dwPrevConv;
        }
        else
        {
            m_dwConversionMode = dwTargetConv;
        }
    }

    if (m_cPendingOps == 0)
        m_PredictedCore = m_Core;

    NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
    Release();
}

void CLiberPyTextService::ApplyExternalOpenState(_In_ BOOL bOpen)
{
    BOOL bNewOpen = (bOpen != FALSE);
    if (m_Core.bOpen == bNewOpen && (!m_Core.bComposing || bNewOpen))
        return;

    ++m_ulShiftEpoch;
    m_Core.bShiftTap = FALSE;

    if (!bNewOpen && m_Core.bComposing && m_pCompContext && m_pComposition)
    {
        ULONGLONG ullSeq = m_ullActivationSeq;
        ITfContext *pCtx = m_pCompContext;
        pCtx->AddRef();
        CLiberPyEditSession *pSession = new CLiberPyEditSession(this,
                                                                pCtx,
                                                                LIBERPY_OP_SET_OPEN,
                                                                m_ulGeneration,
                                                                m_ulShiftEpoch,
                                                                FALSE,
                                                                NULL,
                                                                0,
                                                                FALSE,
                                                                FALSE);
        if (pSession)
        {
            HRESULT hrSession = S_OK;
            HRESULT hr = pCtx->RequestEditSession(m_tid, pSession, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
            if ((FAILED(hr) || FAILED(hrSession)) && IsActivationCurrent(ullSeq))
            {
                m_Core.bOpen = FALSE;
                DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
                if (m_cPendingOps == 0)
                    m_PredictedCore = m_Core;
                NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
            }
            pSession->Release();
        }
        else
        {
            m_Core.bOpen = FALSE;
            DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
        }
        pCtx->Release();
        return;
    }

    m_Core.bOpen = bNewOpen;
    if (!bNewOpen)
        LiberPyUiHide(&m_Ui);

    if (m_cPendingOps == 0)
        m_PredictedCore = m_Core;

    NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
}

void CLiberPyTextService::ApplyExternalConversionMode(_In_ DWORD dwConversion)
{
    BOOL bNewChinese = ((dwConversion & TF_CONVERSIONMODE_NATIVE) != 0);
    BOOL bModeChanged = (m_Core.bChineseMode != bNewChinese);

    m_dwConversionMode = dwConversion;
    if (!bModeChanged)
        return;

    ++m_ulShiftEpoch;
    m_Core.bShiftTap = FALSE;

    if (!bNewChinese && m_Core.bComposing && m_pCompContext && m_pComposition)
    {
        ULONGLONG ullSeq = m_ullActivationSeq;
        ITfContext *pCtx = m_pCompContext;
        pCtx->AddRef();
        CLiberPyEditSession *pSession = new CLiberPyEditSession(this,
                                                                pCtx,
                                                                LIBERPY_OP_SET_CHINESE_MODE,
                                                                m_ulGeneration,
                                                                m_ulShiftEpoch,
                                                                FALSE,
                                                                NULL,
                                                                0,
                                                                TRUE,
                                                                FALSE);
        if (pSession)
        {
            HRESULT hrSession = S_OK;
            HRESULT hr = pCtx->RequestEditSession(m_tid, pSession, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
            if ((FAILED(hr) || FAILED(hrSession)) && IsActivationCurrent(ullSeq))
            {
                m_Core.bChineseMode = FALSE;
                DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
                if (m_cPendingOps == 0)
                    m_PredictedCore = m_Core;
                NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
            }
            pSession->Release();
        }
        else
        {
            m_Core.bChineseMode = FALSE;
            DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
        }
        pCtx->Release();
        return;
    }

    m_Core.bChineseMode = bNewChinese;
    if (!bNewChinese)
        LiberPyUiHide(&m_Ui);
    if (m_cPendingOps == 0)
        m_PredictedCore = m_Core;

    NotifyInputModeChanged(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
}

void CLiberPyTextService::ApplyUserOpenMode(_In_ BOOL bOpen)
{
    BOOL bNewOpen = (bOpen != FALSE);
    BOOL bPrevOpen = m_Core.bOpen;
    BOOL bPrevChinese = m_Core.bChineseMode;
    DWORD dwPrevConv = m_dwConversionMode;

    if (!m_pThreadMgr || m_cDeactivating > 0 || bPrevOpen == bNewOpen)
        return;

    ++m_ulShiftEpoch;
    m_Core.bShiftTap = FALSE;

    if (!bNewOpen && m_Core.bComposing && m_pCompContext && m_pComposition)
    {
        ULONGLONG ullSeq = m_ullActivationSeq;
        ITfContext *pCtx = m_pCompContext;
        pCtx->AddRef();
        CLiberPyEditSession *pSession = new CLiberPyEditSession(this,
                                                                pCtx,
                                                                LIBERPY_OP_USER_SET_OPEN,
                                                                m_ulGeneration,
                                                                m_ulShiftEpoch,
                                                                FALSE,
                                                                NULL,
                                                                0,
                                                                FALSE,
                                                                FALSE);
        if (pSession)
        {
            HRESULT hrSession = S_OK;
            HRESULT hr = pCtx->RequestEditSession(m_tid, pSession, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
            if ((FAILED(hr) || FAILED(hrSession)) && IsActivationCurrent(ullSeq))
            {
                m_Core.bOpen = FALSE;
                DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
                if (m_cPendingOps == 0)
                    m_PredictedCore = m_Core;
                SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
            }
            pSession->Release();
        }
        else
        {
            m_Core.bOpen = FALSE;
            DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
        }
        pCtx->Release();
        return;
    }

    m_Core.bOpen = bNewOpen;
    if (!bNewOpen)
        LiberPyUiHide(&m_Ui);

    if (m_cPendingOps == 0)
        m_PredictedCore = m_Core;

    SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
}

void CLiberPyTextService::ApplyUserChineseMode(_In_ BOOL bChineseMode, _In_ BOOL bCommitRaw)
{
    BOOL bNewMode = (bChineseMode != FALSE);
    BOOL bPrevOpen = m_Core.bOpen;
    BOOL bPrevChinese = m_Core.bChineseMode;
    DWORD dwPrevConv = m_dwConversionMode;

    if (!m_pThreadMgr || m_cDeactivating > 0 || bPrevChinese == bNewMode)
        return;

    if (!bNewMode && m_Core.bComposing && m_pCompContext && m_pComposition)
    {
        ULONGLONG ullSeq = m_ullActivationSeq;
        ITfContext *pCtx = m_pCompContext;
        pCtx->AddRef();
        CLiberPyEditSession *pSession = new CLiberPyEditSession(this,
                                                                pCtx,
                                                                LIBERPY_OP_TOGGLE_MODE,
                                                                m_ulGeneration,
                                                                m_ulShiftEpoch,
                                                                FALSE,
                                                                NULL,
                                                                0,
                                                                bCommitRaw);
        if (pSession)
        {
            HRESULT hrSession = S_OK;
            HRESULT hr = pCtx->RequestEditSession(m_tid, pSession, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
            if ((FAILED(hr) || FAILED(hrSession)) && IsActivationCurrent(ullSeq))
            {
                m_Core.bChineseMode = bNewMode;
                DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
                if (m_cPendingOps == 0)
                    m_PredictedCore = m_Core;
                SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
            }
            pSession->Release();
        }
        else
        {
            m_Core.bChineseMode = bNewMode;
            DetachAndCancelActiveComposition(m_pThreadMgr, m_tid);
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
        }
        pCtx->Release();
        return;
    }

    ++m_ulShiftEpoch;
    m_Core.bShiftTap = FALSE;
    m_Core.bChineseMode = bNewMode;
    if (!bNewMode)
        LiberPyUiHide(&m_Ui);
    if (m_cPendingOps == 0)
        m_PredictedCore = m_Core;

    SyncCoreToCompartments(bPrevOpen, bPrevChinese, dwPrevConv);
}

void CLiberPyTextService::HandleLangBarLeftClick()
{
    if (!m_pThreadMgr || m_cDeactivating > 0)
        return;

    AddRef();
    ULONGLONG ullSeq = m_ullActivationSeq;
    if (!m_Core.bOpen)
    {
        ApplyUserOpenMode(TRUE);
        if (IsActivationCurrent(ullSeq) && m_Core.bOpen && !m_Core.bChineseMode)
            ApplyUserChineseMode(TRUE, TRUE);
    }
    else
    {
        ApplyUserChineseMode(!m_Core.bChineseMode, TRUE);
    }
    Release();
}

void CLiberPyTextService::HandleLangBarMenuSelect(_In_ UINT uMenuId)
{
    if (!m_pThreadMgr || m_cDeactivating > 0)
        return;

    switch (uMenuId)
    {
        case LIBERPY_MENU_TOGGLE_CN_EN:
            ApplyUserChineseMode(!m_Core.bChineseMode, TRUE);
            break;

        case LIBERPY_MENU_TOGGLE_OPEN:
            ApplyUserOpenMode(!m_Core.bOpen);
            break;

        case LIBERPY_MENU_TOGGLE_PUNCT:
            m_Core.bChinesePunct = !m_Core.bChinesePunct;
            if (m_cPendingOps == 0)
                m_PredictedCore = m_Core;
            NotifyInputModeChanged(TF_LBI_TOOLTIP);
            break;

        default:
            break;
    }
}

void CLiberPyTextService::HandleLangBarRightClick(_In_ POINT pt, _In_opt_ const RECT *prcArea)
{
    HMENU hMenu;
    HWND hwndOwner;
    INT yPopup;
    UINT uCmd;

    if (!m_pThreadMgr || m_cDeactivating > 0)
        return;

    hMenu = CreatePopupMenu();
    if (!hMenu)
        return;

    AppendMenuW(hMenu,
                MF_STRING | (m_Core.bChineseMode ? MF_CHECKED : MF_UNCHECKED),
                LIBERPY_MENU_TOGGLE_CN_EN,
                L"中文模式 (Chinese)");
    AppendMenuW(hMenu,
                MF_STRING | (m_Core.bOpen ? MF_CHECKED : MF_UNCHECKED),
                LIBERPY_MENU_TOGGLE_OPEN,
                L"开启输入法 (IME Open)");
    AppendMenuW(hMenu,
                MF_STRING | (m_Core.bChinesePunct ? MF_CHECKED : MF_UNCHECKED),
                LIBERPY_MENU_TOGGLE_PUNCT,
                L"中文标点 (Chinese Punctuation)");

    hwndOwner = GetFocus();
    if (!hwndOwner)
        hwndOwner = GetActiveWindow();
    if (!hwndOwner)
    {
        HWND hwndFg = GetForegroundWindow();
        if (hwndFg && GetWindowThreadProcessId(hwndFg, NULL) == GetCurrentThreadId())
            hwndOwner = hwndFg;
    }
    if (hwndOwner)
        hwndOwner = GetAncestor(hwndOwner, GA_ROOT);
    if (!hwndOwner)
        hwndOwner = GetDesktopWindow();

    yPopup = (prcArea && prcArea->top > 0) ? prcArea->top : pt.y;
    {
        ULONGLONG ullSeq = m_ullActivationSeq;
        SetForegroundWindow(hwndOwner);
        uCmd = (UINT)TrackPopupMenuEx(hMenu,
                                      TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                                      pt.x, yPopup,
                                      hwndOwner,
                                      NULL);
        PostMessageW(hwndOwner, WM_NULL, 0, 0);
        DestroyMenu(hMenu);

        if (uCmd != 0 && IsActivationCurrent(ullSeq))
            HandleLangBarMenuSelect(uCmd);
    }
}

STDMETHODIMP CLiberPyTextService::OnChange(REFGUID rguid)
{
    LONG lVal = 0;

    if (!m_pThreadMgr || m_cDeactivating > 0 || m_cInternalCompWrite > 0)
        return S_OK;

    AddRef();
    ULONGLONG ullSeq = m_ullActivationSeq;

    if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE))
    {
        if (ReadCompartmentDword(m_pCompOpenClose, &lVal) == S_OK && IsActivationCurrent(ullSeq))
            ApplyExternalOpenState(lVal != 0);
    }
    else if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION))
    {
        if (ReadCompartmentDword(m_pCompConversion, &lVal) == S_OK && IsActivationCurrent(ullSeq))
            ApplyExternalConversionMode((DWORD)lVal);
    }

    Release();
    return S_OK;
}

class CLiberPyClassFactory final : public CLiberPyHeapObj, public IClassFactory
{
public:
    CLiberPyClassFactory()
        : m_cRefs(1)
    {
        LiberPyDllAddRef();
    }

    ~CLiberPyClassFactory()
    {
        LiberPyDllRelease();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory))
        {
            *ppvObj = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_cRefs);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG cRefs = (ULONG)InterlockedDecrement(&m_cRefs);
        if (cRefs == 0)
            delete this;
        return cRefs;
    }

    STDMETHODIMP CreateInstance(IUnknown *pUnkOuter, REFIID riid, void **ppvObj) override
    {
        if (!ppvObj)
            return E_POINTER;
        *ppvObj = NULL;
        if (pUnkOuter)
            return CLASS_E_NOAGGREGATION;

        CLiberPyTextService *pTip = new CLiberPyTextService();
        if (!pTip)
            return E_OUTOFMEMORY;

        HRESULT hr = pTip->QueryInterface(riid, ppvObj);
        pTip->Release();
        return hr;
    }

    STDMETHODIMP LockServer(BOOL fLock) override
    {
        if (fLock)
            LiberPyDllAddRef();
        else
            LiberPyDllRelease();
        return S_OK;
    }

private:
    LONG m_cRefs;
};

EXTERN_C BOOL WINAPI
DllMain(
    _In_ HINSTANCE hinstDLL,
    _In_ DWORD fdwReason,
    _In_opt_ LPVOID lpvReserved)
{
    switch (fdwReason)
    {
        case DLL_PROCESS_ATTACH:
            g_hInst = hinstDLL;
            DisableThreadLibraryCalls(hinstDLL);
            LiberPyDictInit();
            if (!LiberPyUiRegisterClass(hinstDLL))
            {
                LiberPyDictShutdown();
                return FALSE;
            }
            break;

        case DLL_PROCESS_DETACH:
            if (!lpvReserved)
            {
                LiberPyUiUnregisterClass(hinstDLL);
                LiberPyDictShutdown();
            }
            break;

        default:
            break;
    }
    return TRUE;
}

EXTERN_C HRESULT WINAPI
DllCanUnloadNow(void)
{
    return (InterlockedCompareExchange(&g_cDllRefs, 0, 0) == 0) ? S_OK : S_FALSE;
}

EXTERN_C HRESULT WINAPI
DllGetClassObject(
    _In_ REFCLSID rclsid,
    _In_ REFIID riid,
    _Outptr_ LPVOID *ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;

    if (!IsEqualCLSID(rclsid, CLSID_LiberPyTextService))
        return CLASS_E_CLASSNOTAVAILABLE;

    CLiberPyClassFactory *pFactory = new CLiberPyClassFactory();
    if (!pFactory)
        return E_OUTOFMEMORY;

    HRESULT hr = pFactory->QueryInterface(riid, ppv);
    pFactory->Release();
    return hr;
}

EXTERN_C HRESULT WINAPI
DllRegisterServer(void)
{
    return LiberPyRegisterDefault(g_hInst);
}

EXTERN_C HRESULT WINAPI
DllUnregisterServer(void)
{
    return LiberPyUnregisterDefault();
}
