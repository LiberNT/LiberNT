/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End-to-end TSF integration tests for the real LiberPy TIP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <cguid.h>
#define LIBERPY_TEST_BUILD 1
#include "../../../../base/ctf/liberpy/tip.h"

extern "C" const CLSID CLSID_LiberPyTextService = LIBERPY_CLSID_INIT;
extern "C" const GUID GUID_LiberPyProfile = LIBERPY_PROFILE_INIT;

static const CLSID s_ClsidLiberPy = LIBERPY_CLSID_INIT;
static const GUID s_GuidLiberPyProfile = LIBERPY_PROFILE_INIT;
static const GUID s_GuidLiberPyDisplayAttr = LIBERPY_DISPLAYATTR_INPUT_INIT;
static const GUID s_GuidLiberPyToggleMode = LIBERPY_TOGGLEMODE_KEY_INIT;

static const CLSID s_ClsidRollbackTest = {
    0x7c8e12a4, 0x3b65, 0x4d91, { 0x9e, 0x4f, 0x2a, 0x81, 0x5c, 0x0d, 0x7b, 0x32 }
};
static const WCHAR s_szRollbackClsidKey[] =
    L"Software\\Classes\\CLSID\\{7C8E12A4-3B65-4D91-9E4F-2A815C0D7B32}";
static const WCHAR s_szRollbackInprocKey[] =
    L"Software\\Classes\\CLSID\\{7C8E12A4-3B65-4D91-9E4F-2A815C0D7B32}\\InprocServer32";
static const WCHAR s_szRollbackTipKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\{7C8E12A4-3B65-4D91-9E4F-2A815C0D7B32}";
static const WCHAR s_szRollbackProfileKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\{7C8E12A4-3B65-4D91-9E4F-2A815C0D7B32}\\LanguageProfile\\0x00000804\\" LIBERPY_PROFILE_STR;
static const WCHAR s_szRollbackCatKbdKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\{7C8E12A4-3B65-4D91-9E4F-2A815C0D7B32}\\Category\\Category\\{34745C63-B2F0-4784-8B67-5E12C8701A31}\\{7C8E12A4-3B65-4D91-9E4F-2A815C0D7B32}";

static const WCHAR s_szLiberPyClsidKey[] =
    L"Software\\Classes\\CLSID\\" LIBERPY_CLSID_STR;
static const WCHAR s_szLiberPyTipKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\" LIBERPY_CLSID_STR;
static const WCHAR s_szProdClsidKey[] =
    L"Software\\Classes\\CLSID\\" LIBERPY_PROD_CLSID_STR;
static const WCHAR s_szProdInprocKey[] =
    L"Software\\Classes\\CLSID\\" LIBERPY_PROD_CLSID_STR L"\\InprocServer32";
static const WCHAR s_szProdTipKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\" LIBERPY_PROD_CLSID_STR;
static const WCHAR s_szProdProfileKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\" LIBERPY_PROD_CLSID_STR L"\\LanguageProfile\\0x00000804\\" LIBERPY_PROD_PROFILE_STR;
static const WCHAR s_szSiblingTipKey[] =
    L"SOFTWARE\\Microsoft\\CTF\\TIP\\{6B3A3F99-51D2-4C1E-9A37-1F528C0E4D71}";
static const WCHAR s_szLiberPyCandClass[] = L"LiberPyTipCand";

typedef HRESULT (WINAPI *FN_DLLGETCLASSOBJECT)(REFCLSID, REFIID, LPVOID *);
typedef HRESULT (WINAPI *FN_DLLCANUNLOADNOW)(void);
typedef HRESULT (WINAPI *FN_DLLREGISTERSERVER)(void);
typedef HRESULT (WINAPI *FN_DLLUNREGISTERSERVER)(void);

class CLiberPyTestStore final : public CTestStore
{
public:
    explicit CLiberPyTestStore(LPCWSTR pszText)
        : CTestStore(pszText)
        , m_hrTextExt(S_OK)
        , m_hrInsertTextAtSelection(S_OK)
        , m_fEmptySelection(FALSE)
        , m_bUseCustomRect(TRUE)
        , m_cStartComp(0)
        , m_cUpdateComp(0)
        , m_cEndComp(0)
        , m_cSetText(0)
    {
        SetRect(&m_rcTextExt, 120, 200, 180, 220);
    }

    STDMETHODIMP GetSelection(ULONG ulIndex, ULONG ulCount, TS_SELECTION_ACP *pSelection, ULONG *pcFetched) override
    {
        if (m_fEmptySelection)
        {
            if (pcFetched)
                *pcFetched = 0;
            return S_OK;
        }
        return CTestStore::GetSelection(ulIndex, ulCount, pSelection, pcFetched);
    }

    STDMETHODIMP InsertTextAtSelection(DWORD dwFlags, const WCHAR *pchText, ULONG cch,
                                       LONG *pacpStart, LONG *pacpEnd, TS_TEXTCHANGE *pChange) override
    {
        if (FAILED(m_hrInsertTextAtSelection))
            return m_hrInsertTextAtSelection;
        return CTestStore::InsertTextAtSelection(dwFlags, pchText, cch, pacpStart, pacpEnd, pChange);
    }

    STDMETHODIMP GetTextExt(TsViewCookie vcView, LONG acpStart, LONG acpEnd, RECT *prc, BOOL *pfClipped) override
    {
        if (!prc || !pfClipped)
            return E_INVALIDARG;
        *pfClipped = FALSE;
        if (FAILED(m_hrTextExt))
        {
            SetRectEmpty(prc);
            return m_hrTextExt;
        }
        if (m_bUseCustomRect)
        {
            *prc = m_rcTextExt;
            return S_OK;
        }
        return CTestStore::GetTextExt(vcView, acpStart, acpEnd, prc, pfClipped);
    }

    STDMETHODIMP SetText(DWORD dwFlags, LONG acpStart, LONG acpEnd, const WCHAR *pchText, ULONG cch,
                         TS_TEXTCHANGE *pChange) override
    {
        ++m_cSetText;
        return CTestStore::SetText(dwFlags, acpStart, acpEnd, pchText, cch, pChange);
    }

    STDMETHODIMP OnStartComposition(ITfCompositionView *pComposition, BOOL *pfOk) override
    {
        ++m_cStartComp;
        return CTestStore::OnStartComposition(pComposition, pfOk);
    }

    STDMETHODIMP OnUpdateComposition(ITfCompositionView *pComposition, ITfRange *pRangeNew) override
    {
        ++m_cUpdateComp;
        return CTestStore::OnUpdateComposition(pComposition, pRangeNew);
    }

    STDMETHODIMP OnEndComposition(ITfCompositionView *pComposition) override
    {
        ++m_cEndComp;
        return CTestStore::OnEndComposition(pComposition);
    }

    void ResetCounts()
    {
        m_cStartComp = 0;
        m_cUpdateComp = 0;
        m_cEndComp = 0;
        m_cSetText = 0;
    }

    HRESULT m_hrTextExt;
    HRESULT m_hrInsertTextAtSelection;
    BOOL m_fEmptySelection;
    BOOL m_bUseCustomRect;
    RECT m_rcTextExt;
    ULONG m_cStartComp;
    ULONG m_cUpdateComp;
    ULONG m_cEndComp;
    ULONG m_cSetText;
};

struct LIBERPY_DOC
{
    ITfDocumentMgr *pDocMgr;
    ITfContext *pContext;
    TfEditCookie ecTextStore;
    CLiberPyTestStore *pStore;
};

static BOOL
Doc_Init(_In_ ITfThreadMgr *pThreadMgr, _In_ TfClientId tid, _In_ LPCWSTR pszText, _Out_ LIBERPY_DOC *pDoc)
{
    HRESULT hr;

    ZeroMemory(pDoc, sizeof(*pDoc));
    hr = pThreadMgr->CreateDocumentMgr(&pDoc->pDocMgr);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;

    pDoc->pStore = new CLiberPyTestStore(pszText);
    if (!pDoc->pStore)
        return FALSE;
    hr = pDoc->pDocMgr->CreateContext(tid, 0, static_cast<ITextStoreACP *>(pDoc->pStore),
                                      &pDoc->pContext, &pDoc->ecTextStore);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;

    hr = pDoc->pDocMgr->Push(pDoc->pContext);
    ok_hr(hr, S_OK);
    return SUCCEEDED(hr);
}

static void
Doc_Done(_Inout_ LIBERPY_DOC *pDoc)
{
    if (pDoc->pDocMgr)
    {
        pDoc->pDocMgr->Pop(TF_POPF_ALL);
        pDoc->pDocMgr->Release();
    }
    if (pDoc->pContext)
        pDoc->pContext->Release();
    if (pDoc->pStore)
        pDoc->pStore->Release();
    ZeroMemory(pDoc, sizeof(*pDoc));
}

static ULONG
CountCompositions(_In_ ITfContext *pContext)
{
    ITfContextComposition *pContextComp = NULL;
    IEnumITfCompositionView *pEnum = NULL;
    ITfCompositionView *pView = NULL;
    ULONG cFetched = 0, cViews = 0;

    if (FAILED(pContext->QueryInterface(IID_ITfContextComposition, (void **)&pContextComp)) || !pContextComp)
        return (ULONG)-1;
    if (SUCCEEDED(pContextComp->EnumCompositions(&pEnum)) && pEnum)
    {
        while (pEnum->Next(1, &pView, &cFetched) == S_OK && cFetched)
        {
            ++cViews;
            pView->Release();
        }
        pEnum->Release();
    }
    pContextComp->Release();
    return cViews;
}

static BOOL
GetFirstCompositionExtent(_In_ ITfContext *pContext, _In_ TfClientId tid, _Out_ LONG *pStart, _Out_ LONG *pEnd)
{
    struct EXTENT_CTX
    {
        ITfContext *pContext;
        LONG start;
        LONG end;
        BOOL found;
    } ctx = { pContext, -1, -1, FALSE };

    class CExtentSession final : public ITfEditSession
    {
    public:
        explicit CExtentSession(EXTENT_CTX *p) : m_cRefs(1), m_p(p) { }
        STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
        {
            if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession))
            {
                *ppv = static_cast<ITfEditSession *>(this);
                AddRef();
                return S_OK;
            }
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_cRefs); }
        STDMETHODIMP_(ULONG) Release() override
        {
            ULONG c = InterlockedDecrement(&m_cRefs);
            if (!c)
                delete this;
            return c;
        }
        STDMETHODIMP DoEditSession(TfEditCookie ec) override
        {
            ITfContextComposition *pCC = NULL;
            if (SUCCEEDED(m_p->pContext->QueryInterface(IID_ITfContextComposition, (void **)&pCC)) && pCC)
            {
                IEnumITfCompositionView *pEnum = NULL;
                if (SUCCEEDED(pCC->EnumCompositions(&pEnum)) && pEnum)
                {
                    ITfCompositionView *pView = NULL;
                    ULONG cFetched = 0;
                    if (pEnum->Next(1, &pView, &cFetched) == S_OK && cFetched)
                    {
                        ITfRange *pRange = NULL;
                        if (SUCCEEDED(pView->GetRange(&pRange)) && pRange)
                        {
                            m_p->found = Range_GetExtent(ec, pRange, &m_p->start, &m_p->end);
                            pRange->Release();
                        }
                        pView->Release();
                    }
                    pEnum->Release();
                }
                pCC->Release();
            }
            return S_OK;
        }
    private:
        LONG m_cRefs;
        EXTENT_CTX *m_p;
    };

    *pStart = -1;
    *pEnd = -1;
    CExtentSession *pSession = new CExtentSession(&ctx);
    if (!pSession)
        return FALSE;
    HRESULT hrSession = E_FAIL;
    pContext->RequestEditSession(tid, pSession, TF_ES_SYNC | TF_ES_READ, &hrSession);
    pSession->Release();
    if (ctx.found)
    {
        *pStart = ctx.start;
        *pEnd = ctx.end;
    }
    return ctx.found;
}

static HWND
FindThreadCandidateWindow(void)
{
    HWND hwnd = NULL;
    DWORD dwTid = GetCurrentThreadId();
    while ((hwnd = FindWindowExW(NULL, hwnd, s_szLiberPyCandClass, NULL)) != NULL)
    {
        if (GetWindowThreadProcessId(hwnd, NULL) == dwTid)
            return hwnd;
    }
    return NULL;
}

static void
PumpPendingMessages(void)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static BOOL
SendTsfKey(_In_ ITfKeystrokeMgr *pKeyMgr, _In_ WPARAM vk, _In_ LPARAM lParam, _In_ BOOL bKeyUp, _In_ BOOL bTestFirst)
{
    BOOL fTestEaten = FALSE;
    BOOL fEaten = FALSE;
    HRESULT hr;

    if (bTestFirst)
    {
        hr = bKeyUp ? pKeyMgr->TestKeyUp(vk, lParam, &fTestEaten)
                    : pKeyMgr->TestKeyDown(vk, lParam, &fTestEaten);
        ok_hr(hr, S_OK);
    }

    hr = bKeyUp ? pKeyMgr->KeyUp(vk, lParam, &fEaten)
                : pKeyMgr->KeyDown(vk, lParam, &fEaten);
    ok_hr(hr, S_OK);

    if (bTestFirst)
        ok(fTestEaten == fEaten, "TestKey(%#Ix, up=%d)=%d != Key=%d\n", vk, bKeyUp, fTestEaten, fEaten);
    return fEaten;
}

static void
TypeLetters(_In_ ITfKeystrokeMgr *pKeyMgr, _In_ LPCSTR psz)
{
    for (UINT i = 0; psz[i]; ++i)
    {
        WPARAM vk = (psz[i] == '\'') ? VK_OEM_7 : (WPARAM)(BYTE)psz[i];
        ok(SendTsfKey(pKeyMgr, vk, 1, FALSE, TRUE), "Key '%c' was not eaten\n", psz[i]);
    }
}

static BOOL
KeyExists(_In_ HKEY hRoot, _In_ LPCWSTR pszSubKey)
{
    HKEY hKey = NULL;
    if (RegOpenKeyExW(hRoot, pszSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);
    return TRUE;
}

static BOOL
ReadRegString(_In_ HKEY hRoot, _In_ LPCWSTR pszSubKey, _In_opt_ LPCWSTR pszName,
              _Out_writes_(cchBuf) PWSTR pszBuf, _In_ SIZE_T cchBuf)
{
    HKEY hKey = NULL;
    DWORD dwType = 0;
    DWORD cb;

    if (cchBuf > 0)
        pszBuf[0] = UNICODE_NULL;
    if (cchBuf < 2 || RegOpenKeyExW(hRoot, pszSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    cb = (DWORD)((cchBuf - 1) * sizeof(WCHAR));
    LSTATUS err = RegQueryValueExW(hKey, pszName, NULL, &dwType, (LPBYTE)pszBuf, &cb);
    RegCloseKey(hKey);
    if (err != ERROR_SUCCESS || (dwType != REG_SZ && dwType != REG_EXPAND_SZ))
    {
        pszBuf[0] = UNICODE_NULL;
        return FALSE;
    }

    SIZE_T cch = cb / sizeof(WCHAR);
    if (cch >= cchBuf)
        cch = cchBuf - 1;
    pszBuf[cch] = UNICODE_NULL;
    return TRUE;
}

static BOOL
ReadRegDword(_In_ HKEY hRoot, _In_ LPCWSTR pszSubKey, _In_ LPCWSTR pszName, _Out_ DWORD *pdwValue)
{
    HKEY hKey = NULL;
    DWORD dwType = 0;
    DWORD dwVal = 0;
    DWORD cb = sizeof(dwVal);

    *pdwValue = 0;
    if (RegOpenKeyExW(hRoot, pszSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    LSTATUS err = RegQueryValueExW(hKey, pszName, NULL, &dwType, (LPBYTE)&dwVal, &cb);
    RegCloseKey(hKey);
    if (err != ERROR_SUCCESS || dwType != REG_DWORD || cb != sizeof(dwVal))
        return FALSE;

    *pdwValue = dwVal;
    return TRUE;
}

static BOOL
WriteRegString(_In_ HKEY hRoot, _In_ LPCWSTR pszSubKey, _In_opt_ LPCWSTR pszName, _In_ LPCWSTR pszVal)
{
    HKEY hKey = NULL;
    LSTATUS err = RegCreateKeyExW(hRoot, pszSubKey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &hKey, NULL);
    if (err != ERROR_SUCCESS)
        return FALSE;
    err = RegSetValueExW(hKey, pszName, 0, REG_SZ,
                         (const BYTE *)pszVal, (DWORD)((wcslen(pszVal) + 1) * sizeof(WCHAR)));
    RegCloseKey(hKey);
    return err == ERROR_SUCCESS;
}

static BOOL
WriteRegDword(_In_ HKEY hRoot, _In_ LPCWSTR pszSubKey, _In_ LPCWSTR pszName, _In_ DWORD dwVal)
{
    HKEY hKey = NULL;
    LSTATUS err = RegCreateKeyExW(hRoot, pszSubKey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &hKey, NULL);
    if (err != ERROR_SUCCESS)
        return FALSE;
    err = RegSetValueExW(hKey, pszName, 0, REG_DWORD, (const BYTE *)&dwVal, sizeof(dwVal));
    RegCloseKey(hKey);
    return err == ERROR_SUCCESS;
}

struct PROD_REG_SNAPSHOT
{
    BOOL bClsidExists;
    BOOL bTipExists;
    BOOL bHkcuTipExists;
    BOOL bHasClsidDesc;
    BOOL bHasInprocPath;
    BOOL bHasProfileDesc;
    BOOL bHasProfileEnable;
    WCHAR szClsidDesc[MAX_PATH];
    WCHAR szInprocPath[MAX_PATH];
    WCHAR szProfileDesc[MAX_PATH];
    DWORD dwProfileEnable;
};

static void
CaptureProdSnapshot(_Out_ PROD_REG_SNAPSHOT *pSnap)
{
    ZeroMemory(pSnap, sizeof(*pSnap));
    pSnap->bClsidExists = KeyExists(HKEY_LOCAL_MACHINE, s_szProdClsidKey);
    pSnap->bTipExists = KeyExists(HKEY_LOCAL_MACHINE, s_szProdTipKey);
    pSnap->bHkcuTipExists = KeyExists(HKEY_CURRENT_USER, s_szProdTipKey);
    pSnap->bHasClsidDesc = ReadRegString(HKEY_LOCAL_MACHINE, s_szProdClsidKey, NULL,
                                         pSnap->szClsidDesc, _countof(pSnap->szClsidDesc));
    pSnap->bHasInprocPath = ReadRegString(HKEY_LOCAL_MACHINE, s_szProdInprocKey, NULL,
                                          pSnap->szInprocPath, _countof(pSnap->szInprocPath));
    pSnap->bHasProfileDesc = ReadRegString(HKEY_LOCAL_MACHINE, s_szProdProfileKey, L"Description",
                                           pSnap->szProfileDesc, _countof(pSnap->szProfileDesc));
    pSnap->bHasProfileEnable = ReadRegDword(HKEY_LOCAL_MACHINE, s_szProdProfileKey, L"Enable",
                                            &pSnap->dwProfileEnable);
}

static void
VerifyProdSnapshotUnchanged(_In_ const PROD_REG_SNAPSHOT *pBefore, _In_ LPCSTR pszStage)
{
    PROD_REG_SNAPSHOT after;

    CaptureProdSnapshot(&after);
    ok(after.bClsidExists == pBefore->bClsidExists,
       "[%s] Production CLSID existence changed (%d -> %d)\n", pszStage, pBefore->bClsidExists, after.bClsidExists);
    ok(after.bTipExists == pBefore->bTipExists,
       "[%s] Production TIP existence changed (%d -> %d)\n", pszStage, pBefore->bTipExists, after.bTipExists);
    ok(after.bHkcuTipExists == pBefore->bHkcuTipExists,
       "[%s] Production HKCU TIP existence changed (%d -> %d)\n", pszStage, pBefore->bHkcuTipExists, after.bHkcuTipExists);
    ok(after.bHasClsidDesc == pBefore->bHasClsidDesc && wcscmp(after.szClsidDesc, pBefore->szClsidDesc) == 0,
       "[%s] Production CLSID desc changed\n", pszStage);
    ok(after.bHasInprocPath == pBefore->bHasInprocPath && wcscmp(after.szInprocPath, pBefore->szInprocPath) == 0,
       "[%s] Production InprocServer32 path changed\n", pszStage);
    ok(after.bHasProfileDesc == pBefore->bHasProfileDesc && wcscmp(after.szProfileDesc, pBefore->szProfileDesc) == 0,
       "[%s] Production TIP profile desc changed\n", pszStage);
    ok(after.bHasProfileEnable == pBefore->bHasProfileEnable && after.dwProfileEnable == pBefore->dwProfileEnable,
       "[%s] Production TIP profile Enable changed\n", pszStage);
}

static void
TestComLifecycle(_In_ HMODULE hMod)
{
    FN_DLLGETCLASSOBJECT pfnGetClassObj =
        (FN_DLLGETCLASSOBJECT)GetProcAddress(hMod, "DllGetClassObject");
    FN_DLLCANUNLOADNOW pfnCanUnload =
        (FN_DLLCANUNLOADNOW)GetProcAddress(hMod, "DllCanUnloadNow");
    IClassFactory *pFactory = NULL;
    ITfTextInputProcessor *pTip = NULL;
    ITfDisplayAttributeProvider *pAttrProv = NULL;
    IEnumTfDisplayAttributeInfo *pEnum = NULL;
    ITfDisplayAttributeInfo *pInfo = NULL;
    IUnknown *pUnk = NULL;
    GUID guid = GUID_NULL;
    TF_DISPLAYATTRIBUTE da;
    BSTR bstr = NULL;
    ULONG cFetched = 0;
    HRESULT hr;

    ok(pfnGetClassObj != NULL, "Missing DllGetClassObject\n");
    ok(pfnCanUnload != NULL, "Missing DllCanUnloadNow\n");
    if (!pfnGetClassObj || !pfnCanUnload)
        return;

    ok_hr(pfnCanUnload(), S_OK);
    ok_hr(pfnGetClassObj(s_ClsidLiberPy, IID_IClassFactory, NULL), E_POINTER);
    ok_hr(pfnGetClassObj(CLSID_NULL, IID_IClassFactory, (void **)&pFactory), CLASS_E_CLASSNOTAVAILABLE);
    ok_hr(pfnGetClassObj(s_ClsidLiberPy, IID_ITfTextInputProcessor, (void **)&pUnk), E_NOINTERFACE);

    hr = pfnGetClassObj(s_ClsidLiberPy, IID_IClassFactory, (void **)&pFactory);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !pFactory)
        return;

    ok_hr(pfnCanUnload(), S_FALSE);
    ok_hr(pFactory->CreateInstance((IUnknown *)pFactory, IID_ITfTextInputProcessor, (void **)&pTip),
          CLASS_E_NOAGGREGATION);

    hr = pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && pTip)
    {
        /* Deactivate before Activate is idempotent */
        ok_hr(pTip->Deactivate(), S_OK);
        ok_hr(pTip->Activate(NULL, 1), E_INVALIDARG);

        hr = pTip->QueryInterface(IID_ITfDisplayAttributeProvider, (void **)&pAttrProv);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr) && pAttrProv)
        {
            ok_hr(pAttrProv->GetDisplayAttributeInfo(GUID_NULL, &pInfo), E_INVALIDARG);
            hr = pAttrProv->GetDisplayAttributeInfo(s_GuidLiberPyDisplayAttr, &pInfo);
            ok_hr(hr, S_OK);
            if (SUCCEEDED(hr) && pInfo)
            {
                ok_hr(pInfo->GetGUID(&guid), S_OK);
                ok(IsEqualGUID(guid, s_GuidLiberPyDisplayAttr), "Wrong display attribute GUID\n");
                ZeroMemory(&da, sizeof(da));
                ok_hr(pInfo->GetAttributeInfo(&da), S_OK);
                ok_long(da.lsStyle, TF_LS_DOT);
                ok_long(da.bAttr, TF_ATTR_INPUT);
                ok_hr(pInfo->GetDescription(&bstr), S_OK);
                ok(bstr != NULL && bstr[0] != UNICODE_NULL, "Empty display attribute description\n");
                if (bstr)
                    SysFreeString(bstr);
                pInfo->Release();
                pInfo = NULL;
            }

            hr = pAttrProv->EnumDisplayAttributeInfo(&pEnum);
            ok_hr(hr, S_OK);
            if (SUCCEEDED(hr) && pEnum)
            {
                ok_hr(pEnum->Next(1, &pInfo, &cFetched), S_OK);
                ok_long(cFetched, 1);
                if (pInfo)
                {
                    pInfo->Release();
                    pInfo = NULL;
                }
                ok_hr(pEnum->Next(1, &pInfo, &cFetched), S_FALSE);
                ok_long(cFetched, 0);
                pEnum->Release();
            }
            pAttrProv->Release();
        }
        pTip->Release();
    }

    ok_hr(pFactory->LockServer(TRUE), S_OK);
    pFactory->Release();
    ok_hr(pfnCanUnload(), S_FALSE);

    hr = pfnGetClassObj(s_ClsidLiberPy, IID_IClassFactory, (void **)&pFactory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && pFactory)
    {
        ok_hr(pFactory->LockServer(FALSE), S_OK);
        pFactory->Release();
    }
    ok_hr(pfnCanUnload(), S_OK);
}

enum REENTER_POINT
{
    REENTER_NONE = 0,
    REENTER_ON_UNADVISE_MGR,
    REENTER_ON_UNADVISE_FOCUS,
    REENTER_ON_UNADVISE_KEY,
    REENTER_ON_ADVISE_MGR,
    REENTER_ON_ADVISE_FOCUS,
    REENTER_ON_ADVISE_KEY,
    REENTER_ON_PRESERVE_KEY,
    REENTER_ON_GET_FOCUS,
    REENTER_ON_ADVISE_LAYOUT
};

class CReentrantFocusContext final : public ITfContext, public ITfSource
{
public:
    CReentrantFocusContext()
        : m_cRefs(1)
        , m_bReenterOnAdvise(FALSE)
        , m_bReactivateOnUnadvise(FALSE)
        , m_bReentered(FALSE)
        , m_pTipToReenter(NULL)
        , m_pReactivateTm(NULL)
        , m_tidReactivate(0)
        , m_hrReactivate(S_OK)
        , m_pLayoutSink(NULL)
        , m_cAdvise(0)
        , m_cUnadvise(0)
    {
    }

    ~CReentrantFocusContext()
    {
        if (m_pLayoutSink)
            m_pLayoutSink->Release();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfContext))
            *ppv = static_cast<ITfContext *>(this);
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
        if (!c) delete this;
        return c;
    }

    STDMETHODIMP RequestEditSession(TfClientId, ITfEditSession *, DWORD, HRESULT *phrSession) override
    {
        if (phrSession) *phrSession = E_NOTIMPL;
        return E_NOTIMPL;
    }
    STDMETHODIMP InWriteSession(TfClientId, BOOL *pfWriteSession) override
    {
        if (pfWriteSession) *pfWriteSession = FALSE;
        return S_OK;
    }
    STDMETHODIMP GetSelection(TfEditCookie, ULONG, ULONG, TF_SELECTION *, ULONG *pcFetched) override
    {
        if (pcFetched) *pcFetched = 0;
        return E_NOTIMPL;
    }
    STDMETHODIMP SetSelection(TfEditCookie, ULONG, const TF_SELECTION *) override { return E_NOTIMPL; }
    STDMETHODIMP GetStart(TfEditCookie, ITfRange **) override { return E_NOTIMPL; }
    STDMETHODIMP GetEnd(TfEditCookie, ITfRange **) override { return E_NOTIMPL; }
    STDMETHODIMP GetActiveView(ITfContextView **ppView) override { if (ppView) *ppView = NULL; return E_NOTIMPL; }
    STDMETHODIMP EnumViews(IEnumTfContextViews **ppEnum) override { if (ppEnum) *ppEnum = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetStatus(TF_STATUS *pdcs) override
    {
        if (pdcs) ZeroMemory(pdcs, sizeof(*pdcs));
        return S_OK;
    }
    STDMETHODIMP GetProperty(REFGUID, ITfProperty **ppProp) override { if (ppProp) *ppProp = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetAppProperty(REFGUID, ITfReadOnlyProperty **ppProp) override
    {
        if (ppProp) *ppProp = NULL;
        return E_NOTIMPL;
    }
    STDMETHODIMP TrackProperties(const GUID **, ULONG, const GUID **, ULONG, ITfReadOnlyProperty **ppProp) override
    {
        if (ppProp) *ppProp = NULL;
        return E_NOTIMPL;
    }
    STDMETHODIMP EnumProperties(IEnumTfProperties **ppEnum) override { if (ppEnum) *ppEnum = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetDocumentMgr(ITfDocumentMgr **ppDm) override { if (ppDm) *ppDm = NULL; return E_NOTIMPL; }
    STDMETHODIMP CreateRangeBackup(TfEditCookie, ITfRange *, ITfRangeBackup **ppBackup) override
    {
        if (ppBackup) *ppBackup = NULL;
        return E_NOTIMPL;
    }

    STDMETHODIMP AdviseSink(REFIID riid, IUnknown *punk, DWORD *pdwCookie) override
    {
        if (!punk || !pdwCookie) return E_INVALIDARG;
        if (!IsEqualIID(riid, IID_ITfTextLayoutSink)) return E_NOINTERFACE;
        if (m_pLayoutSink) return E_UNEXPECTED;
        ++m_cAdvise;
        m_pLayoutSink = punk;
        m_pLayoutSink->AddRef();
        if (m_bReenterOnAdvise && !m_bReentered && m_pTipToReenter)
        {
            m_bReentered = TRUE;
            m_pTipToReenter->Deactivate();
            if (m_pReactivateTm)
                m_hrReactivate = m_pTipToReenter->Activate(m_pReactivateTm, m_tidReactivate);
        }
        *pdwCookie = 10;
        return S_OK;
    }
    STDMETHODIMP UnadviseSink(DWORD dwCookie) override
    {
        ++m_cUnadvise;
        if (dwCookie == 10 && m_pLayoutSink)
        {
            IUnknown *p = m_pLayoutSink;
            m_pLayoutSink = NULL;
            if (m_bReactivateOnUnadvise && !m_bReentered && m_pTipToReenter && m_pReactivateTm)
            {
                m_bReentered = TRUE;
                m_hrReactivate = m_pTipToReenter->Activate(m_pReactivateTm, m_tidReactivate);
            }
            p->Release();
            return S_OK;
        }
        return E_INVALIDARG;
    }

    LONG m_cRefs;
    BOOL m_bReenterOnAdvise;
    BOOL m_bReactivateOnUnadvise;
    BOOL m_bReentered;
    ITfTextInputProcessor *m_pTipToReenter;
    ITfThreadMgr *m_pReactivateTm;
    TfClientId m_tidReactivate;
    HRESULT m_hrReactivate;
    IUnknown *m_pLayoutSink;
    ULONG m_cAdvise;
    ULONG m_cUnadvise;
};

class CReentrantDocMgr final : public ITfDocumentMgr
{
public:
    explicit CReentrantDocMgr(ITfContext *pTop)
        : m_cRefs(1)
        , m_pTop(pTop)
    {
        if (m_pTop) m_pTop->AddRef();
    }

    ~CReentrantDocMgr()
    {
        if (m_pTop) m_pTop->Release();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfDocumentMgr))
            *ppv = static_cast<ITfDocumentMgr *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG c = (ULONG)InterlockedDecrement(&m_cRefs);
        if (!c) delete this;
        return c;
    }

    STDMETHODIMP CreateContext(TfClientId, DWORD, IUnknown *, ITfContext **, TfEditCookie *) override
    {
        return E_NOTIMPL;
    }
    STDMETHODIMP Push(ITfContext *) override { return E_NOTIMPL; }
    STDMETHODIMP Pop(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetTop(ITfContext **ppic) override
    {
        if (!ppic) return E_INVALIDARG;
        *ppic = m_pTop;
        if (m_pTop) m_pTop->AddRef();
        return S_OK;
    }
    STDMETHODIMP GetBase(ITfContext **ppic) override { return GetTop(ppic); }
    STDMETHODIMP EnumContexts(IEnumTfContexts **ppEnum) override { if (ppEnum) *ppEnum = NULL; return E_NOTIMPL; }

    LONG m_cRefs;
    ITfContext *m_pTop;
};

class CReentrantThreadMgr final : public ITfThreadMgr, public ITfSource, public ITfKeystrokeMgr
{
public:
    explicit CReentrantThreadMgr(BOOL bReenterOnUnadvise, BOOL bFailKeySink)
        : m_cRefs(1)
        , m_reenterPoint(bReenterOnUnadvise ? REENTER_ON_UNADVISE_MGR : REENTER_NONE)
        , m_bFailKeySink(bFailKeySink)
        , m_hrAdviseMgr(S_OK)
        , m_hrAdviseFocus(S_OK)
        , m_hrAdviseKey(S_OK)
        , m_hrPreserveKey(S_OK)
        , m_bReleaseTipOnReenter(FALSE)
        , m_bActivateOnlyOnReenter(FALSE)
        , m_bReentered(FALSE)
        , m_pTipToReenter(NULL)
        , m_pReactivateTm(NULL)
        , m_tidReactivate(0)
        , m_hrReactivate(S_OK)
        , m_pFocusDoc(NULL)
        , m_pMgrSink(NULL)
        , m_pFocusSink(NULL)
        , m_pKeySink(NULL)
        , m_bPreserved(FALSE)
        , m_cAdviseKey(0)
        , m_cPreserve(0)
        , m_cUnpreserve(0)
        , m_cGetFocus(0)
        , m_cUnadvise(0)
        , m_cUnadviseKey(0)
    {
    }

    ~CReentrantThreadMgr()
    {
        if (m_pFocusDoc) m_pFocusDoc->Release();
        if (m_pKeySink) m_pKeySink->Release();
        if (m_pFocusSink) m_pFocusSink->Release();
        if (m_pMgrSink) m_pMgrSink->Release();
    }

    void TriggerReenter()
    {
        if (m_bReentered || !m_pTipToReenter)
            return;
        m_bReentered = TRUE;
        if (!m_bActivateOnlyOnReenter)
            m_pTipToReenter->Deactivate();
        if (m_pReactivateTm)
            m_hrReactivate = m_pTipToReenter->Activate(m_pReactivateTm, m_tidReactivate);
        if (m_bReleaseTipOnReenter)
        {
            ITfTextInputProcessor *pDrop = m_pTipToReenter;
            m_pTipToReenter = NULL;
            pDrop->Release();
        }
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = NULL;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfThreadMgr))
            *ppv = static_cast<ITfThreadMgr *>(this);
        else if (IsEqualIID(riid, IID_ITfSource))
            *ppv = static_cast<ITfSource *>(this);
        else if (IsEqualIID(riid, IID_ITfKeystrokeMgr))
            *ppv = static_cast<ITfKeystrokeMgr *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG c = (ULONG)InterlockedDecrement(&m_cRefs);
        if (!c) delete this;
        return c;
    }

    /* ITfThreadMgr */
    STDMETHODIMP Activate(TfClientId *) override { return E_NOTIMPL; }
    STDMETHODIMP Deactivate() override { return S_OK; }
    STDMETHODIMP CreateDocumentMgr(ITfDocumentMgr **) override { return E_NOTIMPL; }
    STDMETHODIMP EnumDocumentMgrs(IEnumTfDocumentMgrs **) override { return E_NOTIMPL; }
    STDMETHODIMP GetFocus(ITfDocumentMgr **ppdim) override
    {
        ++m_cGetFocus;
        if (m_reenterPoint == REENTER_ON_GET_FOCUS)
            TriggerReenter();
        if (ppdim)
        {
            *ppdim = m_pFocusDoc;
            if (m_pFocusDoc) m_pFocusDoc->AddRef();
        }
        return S_OK;
    }
    STDMETHODIMP SetFocus(ITfDocumentMgr *) override { return S_OK; }
    STDMETHODIMP AssociateFocus(HWND, ITfDocumentMgr *, ITfDocumentMgr **) override { return E_NOTIMPL; }
    STDMETHODIMP IsThreadFocus(BOOL *pf) override { if (pf) *pf = TRUE; return S_OK; }
    STDMETHODIMP GetFunctionProvider(REFCLSID, ITfFunctionProvider **) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFunctionProviders(IEnumTfFunctionProviders **) override { return E_NOTIMPL; }
    STDMETHODIMP GetGlobalCompartment(ITfCompartmentMgr **) override { return E_NOTIMPL; }

    /* ITfSource */
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown *punk, DWORD *pdwCookie) override
    {
        if (!punk || !pdwCookie) return E_INVALIDARG;
        if (IsEqualIID(riid, IID_ITfThreadMgrEventSink))
        {
            if (m_pMgrSink) return E_UNEXPECTED;
            if (SUCCEEDED(m_hrAdviseMgr))
            {
                m_pMgrSink = punk;
                m_pMgrSink->AddRef();
            }
            if (m_reenterPoint == REENTER_ON_ADVISE_MGR)
                TriggerReenter();
            if (SUCCEEDED(m_hrAdviseMgr))
                *pdwCookie = 1;
            return m_hrAdviseMgr;
        }
        if (IsEqualIID(riid, IID_ITfThreadFocusSink))
        {
            if (m_pFocusSink) return E_UNEXPECTED;
            if (SUCCEEDED(m_hrAdviseFocus))
            {
                m_pFocusSink = punk;
                m_pFocusSink->AddRef();
            }
            if (m_reenterPoint == REENTER_ON_ADVISE_FOCUS)
                TriggerReenter();
            if (SUCCEEDED(m_hrAdviseFocus))
                *pdwCookie = 2;
            return m_hrAdviseFocus;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP UnadviseSink(DWORD dwCookie) override
    {
        ++m_cUnadvise;
        if (dwCookie == 1 && m_pMgrSink)
        {
            IUnknown *p = m_pMgrSink;
            m_pMgrSink = NULL;
            if (m_reenterPoint == REENTER_ON_UNADVISE_MGR)
                TriggerReenter();
            p->Release();
            return S_OK;
        }
        if (dwCookie == 2 && m_pFocusSink)
        {
            IUnknown *p = m_pFocusSink;
            m_pFocusSink = NULL;
            if (m_reenterPoint == REENTER_ON_UNADVISE_FOCUS)
                TriggerReenter();
            p->Release();
            return S_OK;
        }
        return E_INVALIDARG;
    }

    /* ITfKeystrokeMgr */
    STDMETHODIMP AdviseKeyEventSink(TfClientId, ITfKeyEventSink *pSink, BOOL) override
    {
        ++m_cAdviseKey;
        if (m_bFailKeySink) return E_FAIL;
        if (!pSink) return E_INVALIDARG;
        if (SUCCEEDED(m_hrAdviseKey))
        {
            if (m_pKeySink) m_pKeySink->Release();
            m_pKeySink = pSink;
            m_pKeySink->AddRef();
        }
        if (m_reenterPoint == REENTER_ON_ADVISE_KEY)
            TriggerReenter();
        return m_hrAdviseKey;
    }
    STDMETHODIMP UnadviseKeyEventSink(TfClientId) override
    {
        ++m_cUnadviseKey;
        if (m_pKeySink)
        {
            ITfKeyEventSink *p = m_pKeySink;
            m_pKeySink = NULL;
            if (m_reenterPoint == REENTER_ON_UNADVISE_KEY)
                TriggerReenter();
            p->Release();
        }
        return S_OK;
    }
    STDMETHODIMP GetForeground(CLSID *pclsid) override { if (pclsid) *pclsid = CLSID_NULL; return S_OK; }
    STDMETHODIMP TestKeyDown(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP TestKeyUp(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP KeyDown(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP KeyUp(WPARAM, LPARAM, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP GetPreservedKey(ITfContext *, const TF_PRESERVEDKEY *, GUID *) override { return E_NOTIMPL; }
    STDMETHODIMP IsPreservedKey(REFGUID, const TF_PRESERVEDKEY *, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP PreserveKey(TfClientId, REFGUID, const TF_PRESERVEDKEY *, const WCHAR *, ULONG) override
    {
        ++m_cPreserve;
        if (SUCCEEDED(m_hrPreserveKey))
            m_bPreserved = TRUE;
        if (m_reenterPoint == REENTER_ON_PRESERVE_KEY)
            TriggerReenter();
        return m_hrPreserveKey;
    }
    STDMETHODIMP UnpreserveKey(REFGUID, const TF_PRESERVEDKEY *) override
    {
        ++m_cUnpreserve;
        m_bPreserved = FALSE;
        return S_OK;
    }
    STDMETHODIMP SetPreservedKeyDescription(REFGUID, const WCHAR *, ULONG) override { return S_OK; }
    STDMETHODIMP GetPreservedKeyDescription(REFGUID, BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP SimulatePreservedKey(ITfContext *, REFGUID, BOOL *pf) override { if (pf) *pf = FALSE; return S_OK; }

    LONG m_cRefs;
    REENTER_POINT m_reenterPoint;
    BOOL m_bFailKeySink;
    HRESULT m_hrAdviseMgr;
    HRESULT m_hrAdviseFocus;
    HRESULT m_hrAdviseKey;
    HRESULT m_hrPreserveKey;
    BOOL m_bReleaseTipOnReenter;
    BOOL m_bActivateOnlyOnReenter;
    BOOL m_bReentered;
    ITfTextInputProcessor *m_pTipToReenter;
    ITfThreadMgr *m_pReactivateTm;
    TfClientId m_tidReactivate;
    HRESULT m_hrReactivate;
    ITfDocumentMgr *m_pFocusDoc;
    IUnknown *m_pMgrSink;
    IUnknown *m_pFocusSink;
    ITfKeyEventSink *m_pKeySink;
    BOOL m_bPreserved;
    ULONG m_cAdviseKey;
    ULONG m_cPreserve;
    ULONG m_cUnpreserve;
    ULONG m_cGetFocus;
    ULONG m_cUnadvise;
    ULONG m_cUnadviseKey;
};

static void
TestReentrantDeactivate(_In_ HMODULE hMod)
{
    FN_DLLGETCLASSOBJECT pfnGetClassObj =
        (FN_DLLGETCLASSOBJECT)GetProcAddress(hMod, "DllGetClassObject");
    FN_DLLCANUNLOADNOW pfnCanUnload =
        (FN_DLLCANUNLOADNOW)GetProcAddress(hMod, "DllCanUnloadNow");
    IClassFactory *pFactory = NULL;
    ITfTextInputProcessor *pTip = NULL;

    if (!pfnGetClassObj || !pfnCanUnload)
        return;

    ok_hr(pfnGetClassObj(s_ClsidLiberPy, IID_IClassFactory, (void **)&pFactory), S_OK);
    if (!pFactory)
        return;

    /* Case A: Reentrant Deactivate() inside ITfSource::UnadviseSink must not crash or double-release */
    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(TRUE, FALSE);
        pTm->m_pTipToReenter = pTip;
        ok_hr(pTip->Activate(pTm, 1), S_OK);
        ok_hr(pTip->Deactivate(), S_OK);
        ok(pTm->m_bReentered, "Expected reentrant Deactivate callback\n");
        ok_long(pTm->m_cUnadvise, 2);
        ok_long(pTm->m_cUnadviseKey, 1);
        ok_long(pTm->m_cUnpreserve, 1);
        ok(!pTm->m_bPreserved, "Preserved key remained after Case A\n");
        ok_long(pTm->m_cRefs, 1);
        pTip->Release();
        pTip = NULL;
        pTm->Release();
    }

    /* Case B: Activate() rollback path with reentrant Deactivate() during UnadviseSink */
    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(TRUE, TRUE);
        pTm->m_pTipToReenter = pTip;
        ok_hr(pTip->Activate(pTm, 1), E_FAIL);
        ok(pTm->m_bReentered, "Expected reentrant Deactivate callback on Activate rollback\n");
        ok_long(pTm->m_cUnadvise, 2);
        ok_long(pTm->m_cUnadviseKey, 0);
        ok_long(pTm->m_cRefs, 1);
        pTip->Release();
        pTip = NULL;
        pTm->Release();
    }

    /* Case C: UnadviseSink releasing the last reference to the TIP while Deactivate() is unwinding */
    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
        ok_hr(pTip->Activate(pTm, 1), S_OK);
        pTip->Release();
        ok_hr(pTip->Deactivate(), S_OK);
        ok_long(pTm->m_cUnadvise, 2);
        ok_long(pTm->m_cUnadviseKey, 1);
        ok_long(pTm->m_cUnpreserve, 1);
        ok_long(pTm->m_cRefs, 1);
        pTip = NULL;
        pTm->Release();
    }

    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
        pTm->m_reenterPoint = REENTER_ON_ADVISE_MGR;
        pTm->m_pTipToReenter = pTip;
        ok_hr(pTip->Activate(pTm, 1), E_ABORT);
        ok(pTm->m_bReentered, "Case D: expected reentrant Deactivate\n");
        ok(pTm->m_pMgrSink == NULL, "Case D: orphan ThreadMgrEventSink remained\n");
        ok(pTm->m_pFocusSink == NULL, "Case D: unexpected ThreadFocusSink\n");
        ok(pTm->m_pKeySink == NULL, "Case D: unexpected KeyEventSink\n");
        ok_long(pTm->m_cUnadvise, 1);
        ok_long(pTm->m_cAdviseKey, 0);
        ok_long(pTm->m_cPreserve, 0);
        ok_long(pTm->m_cGetFocus, 0);
        ok_long(pTm->m_cRefs, 1);
        pTip->Release();
        pTip = NULL;
        pTm->Release();
    }

    for (int sub = 0; sub < 2; ++sub)
    {
        if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
        {
            CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
            pTm->m_reenterPoint = REENTER_ON_ADVISE_FOCUS;
            pTm->m_hrAdviseFocus = (sub == 0) ? S_OK : E_FAIL;
            pTm->m_pTipToReenter = pTip;
            ok_hr(pTip->Activate(pTm, 1), E_ABORT);
            ok(pTm->m_bReentered, "Case E%d: expected reentrant Deactivate\n", sub + 1);
            ok(pTm->m_pMgrSink == NULL, "Case E%d: orphan ThreadMgrEventSink remained\n", sub + 1);
            ok(pTm->m_pFocusSink == NULL, "Case E%d: orphan ThreadFocusSink remained\n", sub + 1);
            ok_long(pTm->m_cUnadvise, (sub == 0) ? 2 : 1);
            ok_long(pTm->m_cAdviseKey, 0);
            ok_long(pTm->m_cGetFocus, 0);
            ok_long(pTm->m_cRefs, 1);
            pTip->Release();
            pTip = NULL;
            pTm->Release();
        }
    }

    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
        pTm->m_reenterPoint = REENTER_ON_ADVISE_KEY;
        pTm->m_pTipToReenter = pTip;
        ok_hr(pTip->Activate(pTm, 1), E_ABORT);
        ok(pTm->m_bReentered, "Case F: expected reentrant Deactivate\n");
        ok(pTm->m_pMgrSink == NULL && pTm->m_pFocusSink == NULL && pTm->m_pKeySink == NULL,
           "Case F: orphan sink remained after AdviseKeyEventSink reentrancy\n");
        ok_long(pTm->m_cUnadvise, 2);
        ok_long(pTm->m_cUnadviseKey, 1);
        ok_long(pTm->m_cPreserve, 0);
        ok_long(pTm->m_cGetFocus, 0);
        ok_long(pTm->m_cRefs, 1);
        pTip->Release();
        pTip = NULL;
        pTm->Release();
    }

    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
        pTm->m_reenterPoint = REENTER_ON_PRESERVE_KEY;
        pTm->m_pTipToReenter = pTip;
        ok_hr(pTip->Activate(pTm, 1), E_ABORT);
        ok(pTm->m_bReentered, "Case G: expected reentrant Deactivate\n");
        ok(pTm->m_pMgrSink == NULL && pTm->m_pFocusSink == NULL && pTm->m_pKeySink == NULL,
           "Case G: orphan sink remained after PreserveKey reentrancy\n");
        ok(!pTm->m_bPreserved, "Case G: orphan preserved key remained\n");
        ok_long(pTm->m_cUnadvise, 2);
        ok_long(pTm->m_cUnadviseKey, 1);
        ok_long(pTm->m_cUnpreserve, 1);
        ok_long(pTm->m_cGetFocus, 0);
        ok_long(pTm->m_cRefs, 1);
        pTip->Release();
        pTip = NULL;
        pTm->Release();
    }

    {
        struct
        {
            REENTER_POINT point;
            HRESULT hrOuter;
            HRESULT hrExpected;
            ULONG cTm1Unadvise;
            ULONG cTm1UnadviseKey;
            ULONG cTm1Unpreserve;
        } const cases[] = {
            { REENTER_ON_ADVISE_MGR,   S_OK,   E_ABORT, 1, 0, 0 },
            { REENTER_ON_ADVISE_MGR,   E_FAIL, E_FAIL,  0, 0, 0 },
            { REENTER_ON_ADVISE_FOCUS, S_OK,   E_ABORT, 2, 0, 0 },
            { REENTER_ON_ADVISE_FOCUS, E_FAIL, E_ABORT, 1, 0, 0 },
            { REENTER_ON_ADVISE_KEY,   S_OK,   E_ABORT, 2, 1, 0 },
            { REENTER_ON_PRESERVE_KEY, S_OK,   E_ABORT, 2, 1, 1 },
            { REENTER_ON_GET_FOCUS,    S_OK,   E_ABORT, 2, 1, 1 },
        };

        for (SIZE_T i = 0; i < _countof(cases); ++i)
        {
            if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
            {
                CReentrantThreadMgr *pTm1 = new CReentrantThreadMgr(FALSE, FALSE);
                CReentrantThreadMgr *pTm2 = new CReentrantThreadMgr(FALSE, FALSE);
                pTm1->m_reenterPoint = cases[i].point;
                if (cases[i].point == REENTER_ON_ADVISE_MGR)
                    pTm1->m_hrAdviseMgr = cases[i].hrOuter;
                else if (cases[i].point == REENTER_ON_ADVISE_FOCUS)
                    pTm1->m_hrAdviseFocus = cases[i].hrOuter;
                pTm1->m_pTipToReenter = pTip;
                pTm1->m_pReactivateTm = pTm2;
                pTm1->m_tidReactivate = 2;

                ok_hr(pTip->Activate(pTm1, 1), cases[i].hrExpected);
                ok(pTm1->m_bReentered, "Case H%lu: expected reentrant Deactivate+Activate\n", (unsigned long)(i + 1));
                ok_hr(pTm1->m_hrReactivate, S_OK);
                ok(pTm1->m_pMgrSink == NULL && pTm1->m_pFocusSink == NULL && pTm1->m_pKeySink == NULL,
                   "Case H%lu: orphan sink remained on pTm1\n", (unsigned long)(i + 1));
                ok(!pTm1->m_bPreserved, "Case H%lu: orphan preserved key remained on pTm1\n", (unsigned long)(i + 1));
                ok_long(pTm1->m_cUnadvise, cases[i].cTm1Unadvise);
                ok_long(pTm1->m_cUnadviseKey, cases[i].cTm1UnadviseKey);
                ok_long(pTm1->m_cUnpreserve, cases[i].cTm1Unpreserve);
                ok_long(pTm1->m_cRefs, 1);

                ok(pTm2->m_pMgrSink != NULL && pTm2->m_pFocusSink != NULL && pTm2->m_pKeySink != NULL,
                   "Case H%lu: outer Activate clobbered pTm2 sinks\n", (unsigned long)(i + 1));
                ok(pTm2->m_bPreserved, "Case H%lu: outer Activate clobbered pTm2 preserved key\n", (unsigned long)(i + 1));
                ok_long(pTm2->m_cUnadvise, 0);
                ok_long(pTm2->m_cUnadviseKey, 0);
                ok_long(pTm2->m_cUnpreserve, 0);
                ok_hr(pTip->Activate(pTm1, 3), E_UNEXPECTED);

                ok_hr(pTip->Deactivate(), S_OK);
                ok(pTm2->m_pMgrSink == NULL && pTm2->m_pFocusSink == NULL && pTm2->m_pKeySink == NULL,
                   "Case H%lu: pTm2 sinks remained after Deactivate\n", (unsigned long)(i + 1));
                ok(!pTm2->m_bPreserved, "Case H%lu: pTm2 preserved key remained after Deactivate\n", (unsigned long)(i + 1));
                ok_long(pTm2->m_cUnadvise, 2);
                ok_long(pTm2->m_cUnadviseKey, 1);
                ok_long(pTm2->m_cUnpreserve, 1);
                ok_long(pTm2->m_cRefs, 1);

                pTip->Release();
                pTip = NULL;
                pTm2->Release();
                pTm1->Release();
            }
        }
    }

    for (int sub = 0; sub < 2; ++sub)
    {
        if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
        {
            CReentrantFocusContext *pCtx1 = new CReentrantFocusContext();
            CReentrantDocMgr *pDoc1 = new CReentrantDocMgr(pCtx1);
            CReentrantThreadMgr *pTm1 = new CReentrantThreadMgr(FALSE, FALSE);
            CReentrantFocusContext *pCtx2 = (sub == 1) ? new CReentrantFocusContext() : NULL;
            CReentrantDocMgr *pDoc2 = pCtx2 ? new CReentrantDocMgr(pCtx2) : NULL;
            CReentrantThreadMgr *pTm2 = (sub == 1) ? new CReentrantThreadMgr(FALSE, FALSE) : NULL;

            pTm1->m_pFocusDoc = pDoc1;
            pDoc1->AddRef();
            pCtx1->m_bReenterOnAdvise = TRUE;
            pCtx1->m_pTipToReenter = pTip;
            if (pTm2)
            {
                pTm2->m_pFocusDoc = pDoc2;
                pDoc2->AddRef();
                pCtx1->m_pReactivateTm = pTm2;
                pCtx1->m_tidReactivate = 2;
            }

            ok_hr(pTip->Activate(pTm1, 1), E_ABORT);
            ok(pCtx1->m_bReentered, "Case I%d: expected layout AdviseSink reentrancy\n", sub + 1);
            ok(pCtx1->m_pLayoutSink == NULL, "Case I%d: orphan TextLayoutSink remained on pCtx1\n", sub + 1);
            ok_long(pCtx1->m_cUnadvise, 1);
            ok_long(pTm1->m_cUnadvise, 2);
            ok_long(pTm1->m_cUnadviseKey, 1);
            ok_long(pTm1->m_cUnpreserve, 1);
            ok_long(pTm1->m_cRefs, 1);
            ok_long(pDoc1->m_cRefs, 2);
            ok_long(pCtx1->m_cRefs, 2);

            if (pTm2)
            {
                ok_hr(pCtx1->m_hrReactivate, S_OK);
                ok(pCtx2->m_pLayoutSink != NULL, "Case I2: outer AttachFocusDoc clobbered pCtx2 layout sink\n");
                ok_long(pCtx2->m_cUnadvise, 0);
                ok_hr(pTip->Deactivate(), S_OK);
                ok(pCtx2->m_pLayoutSink == NULL, "Case I2: pCtx2 layout sink remained after Deactivate\n");
                ok_long(pCtx2->m_cUnadvise, 1);
                ok_long(pTm2->m_cRefs, 1);
                pTm2->Release();
                pDoc2->Release();
                pCtx2->Release();
            }

            pTip->Release();
            pTip = NULL;
            pTm1->Release();
            pDoc1->Release();
            pCtx1->Release();
        }
    }

    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
        pTm->m_reenterPoint = REENTER_ON_ADVISE_MGR;
        pTm->m_bReleaseTipOnReenter = TRUE;
        pTm->m_pTipToReenter = pTip;
        ok_hr(pTip->Activate(pTm, 1), E_ABORT);
        ok(pTm->m_bReentered, "Case J: expected reentrant Deactivate + Release\n");
        ok(pTm->m_pMgrSink == NULL, "Case J: orphan ThreadMgrEventSink remained\n");
        ok_long(pTm->m_cUnadvise, 1);
        ok_long(pTm->m_cRefs, 1);
        pTip = NULL;
        pTm->Release();
    }

    if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
    {
        CReentrantFocusContext *pCtx = new CReentrantFocusContext();
        CReentrantDocMgr *pDoc = new CReentrantDocMgr(pCtx);
        CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
        pTm->m_pFocusDoc = pDoc;
        pDoc->AddRef();

        ok_hr(pTip->Activate(pTm, 1), S_OK);
        pCtx->m_bReactivateOnUnadvise = TRUE;
        pCtx->m_pTipToReenter = pTip;
        pCtx->m_pReactivateTm = pTm;
        pCtx->m_tidReactivate = 1;

        ok_hr(pTip->Deactivate(), S_OK);
        ok(pCtx->m_bReentered, "Case K1: expected Activate reentrancy during focus context UnadviseSink\n");
        ok_hr(pCtx->m_hrReactivate, E_UNEXPECTED);
        ok(pCtx->m_pLayoutSink == NULL, "Case K1: layout sink remained after Deactivate\n");
        ok(pTm->m_pMgrSink == NULL && pTm->m_pFocusSink == NULL && pTm->m_pKeySink == NULL,
           "Case K1: sink remained after Deactivate\n");
        ok(!pTm->m_bPreserved, "Case K1: preserved key remained after Deactivate\n");
        ok_long(pTm->m_cUnadvise, 2);
        ok_long(pTm->m_cUnadviseKey, 1);
        ok_long(pTm->m_cUnpreserve, 1);
        ok_long(pTm->m_cRefs, 1);

        pCtx->m_bReactivateOnUnadvise = FALSE;
        ok_hr(pTip->Activate(pTm, 1), S_OK);
        ok_hr(pTip->Deactivate(), S_OK);
        ok_long(pTm->m_cRefs, 1);

        pTip->Release();
        pTip = NULL;
        pTm->Release();
        pDoc->Release();
        pCtx->Release();
    }

    {
        const REENTER_POINT kPoints[] = {
            REENTER_ON_UNADVISE_KEY,
            REENTER_ON_UNADVISE_FOCUS,
            REENTER_ON_UNADVISE_MGR,
        };

        for (SIZE_T i = 0; i < _countof(kPoints); ++i)
        {
            if (SUCCEEDED(pFactory->CreateInstance(NULL, IID_ITfTextInputProcessor, (void **)&pTip)) && pTip)
            {
                CReentrantThreadMgr *pTm = new CReentrantThreadMgr(FALSE, FALSE);
                ok_hr(pTip->Activate(pTm, 1), S_OK);
                pTm->m_reenterPoint = kPoints[i];
                pTm->m_bActivateOnlyOnReenter = TRUE;
                pTm->m_pTipToReenter = pTip;
                pTm->m_pReactivateTm = pTm;
                pTm->m_tidReactivate = 1;

                ok_hr(pTip->Deactivate(), S_OK);
                ok(pTm->m_bReentered, "Case K%lu: expected Activate reentrancy during Unadvise\n",
                   (unsigned long)(i + 2));
                ok_hr(pTm->m_hrReactivate, E_UNEXPECTED);
                ok(pTm->m_pMgrSink == NULL && pTm->m_pFocusSink == NULL && pTm->m_pKeySink == NULL,
                   "Case K%lu: sink remained after Deactivate\n", (unsigned long)(i + 2));
                ok(!pTm->m_bPreserved, "Case K%lu: preserved key remained after Deactivate\n",
                   (unsigned long)(i + 2));
                ok_long(pTm->m_cUnadvise, 2);
                ok_long(pTm->m_cUnadviseKey, 1);
                ok_long(pTm->m_cUnpreserve, 1);
                ok_long(pTm->m_cRefs, 1);

                pTm->m_reenterPoint = REENTER_NONE;
                ok_hr(pTip->Activate(pTm, 1), S_OK);
                ok_hr(pTip->Deactivate(), S_OK);
                ok_long(pTm->m_cRefs, 1);

                pTip->Release();
                pTip = NULL;
                pTm->Release();
            }
        }
    }

    pFactory->Release();
    ok_hr(pfnCanUnload(), S_OK);
}

static BOOL
TestRegistrationIsolation(_In_ FN_DLLREGISTERSERVER pfnReg, _In_ FN_DLLUNREGISTERSERVER pfnUnreg)
{
    HKEY hSibling = NULL;
    BOOL bCreatedSibling = FALSE;
    HRESULT hr;

    pfnUnreg();

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, s_szSiblingTipKey, 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &hSibling, NULL) == ERROR_SUCCESS)
    {
        RegCloseKey(hSibling);
        bCreatedSibling = TRUE;
    }

    hr = pfnReg();
    if (FAILED(hr))
    {
        if (bCreatedSibling)
            RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szSiblingTipKey);
        skip("DllRegisterServer failed with 0x%08lx (administrator rights or full msctf required)\n", hr);
        return FALSE;
    }

    ok(KeyExists(HKEY_LOCAL_MACHINE, s_szLiberPyClsidKey), "CLSID key not registered\n");
    ok(KeyExists(HKEY_LOCAL_MACHINE, s_szLiberPyTipKey), "TIP key not registered\n");

    ok_hr(pfnUnreg(), S_OK);
    ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szLiberPyClsidKey), "CLSID key left behind after unregister\n");
    ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szLiberPyTipKey), "TIP key left behind after unregister\n");
    if (bCreatedSibling)
    {
        ok(KeyExists(HKEY_LOCAL_MACHINE, s_szSiblingTipKey), "Unregister removed unrelated sibling TIP\n");
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szSiblingTipKey);
    }

    hr = pfnReg();
    ok_hr(hr, S_OK);
    return SUCCEEDED(hr);
}

class CFakeProfiles final : public ITfInputProcessorProfiles
{
public:
    CFakeProfiles()
        : m_hrRegister(S_OK)
        , m_hrUnregister(S_OK)
        , m_hrAddProfile(S_OK)
        , m_hrEnableDefault(S_OK)
        , m_bMutateRegistry(FALSE)
        , m_cRegister(0)
        , m_cUnregister(0)
        , m_cAddProfile(0)
        , m_cEnableDefault(0)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = (riid == IID_IUnknown || riid == IID_ITfInputProcessorProfiles) ? this : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }

    STDMETHODIMP Register(REFCLSID) override
    {
        ++m_cRegister;
        return m_hrRegister;
    }
    STDMETHODIMP Unregister(REFCLSID) override
    {
        ++m_cUnregister;
        return m_hrUnregister;
    }
    STDMETHODIMP AddLanguageProfile(REFCLSID, LANGID, REFGUID, const WCHAR *pchDesc, ULONG,
                                    const WCHAR *pchIconFile, ULONG, ULONG uIconIndex) override
    {
        ++m_cAddProfile;
        if (m_bMutateRegistry && SUCCEEDED(m_hrAddProfile))
        {
            if (pchDesc)
                WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"Description", pchDesc);
            if (pchIconFile)
                WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"IconFile", pchIconFile);
            WriteRegDword(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"IconIndex", uIconIndex);
        }
        return m_hrAddProfile;
    }
    STDMETHODIMP RemoveLanguageProfile(REFCLSID, LANGID, REFGUID) override { return E_NOTIMPL; }
    STDMETHODIMP EnumInputProcessorInfo(IEnumGUID **) override { return E_NOTIMPL; }
    STDMETHODIMP GetDefaultLanguageProfile(LANGID, REFGUID, CLSID *, GUID *) override { return E_NOTIMPL; }
    STDMETHODIMP SetDefaultLanguageProfile(LANGID, REFCLSID, REFGUID) override { return E_NOTIMPL; }
    STDMETHODIMP ActivateLanguageProfile(REFCLSID, LANGID, REFGUID) override { return E_NOTIMPL; }
    STDMETHODIMP GetActiveLanguageProfile(REFCLSID, LANGID *, GUID *) override { return E_NOTIMPL; }
    STDMETHODIMP GetLanguageProfileDescription(REFCLSID, LANGID, REFGUID, BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP GetCurrentLanguage(LANGID *) override { return E_NOTIMPL; }
    STDMETHODIMP ChangeCurrentLanguage(LANGID) override { return E_NOTIMPL; }
    STDMETHODIMP GetLanguageList(LANGID **, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumLanguageProfiles(LANGID, IEnumTfLanguageProfiles **) override { return E_NOTIMPL; }
    STDMETHODIMP EnableLanguageProfile(REFCLSID, LANGID, REFGUID, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP IsEnabledLanguageProfile(REFCLSID, LANGID, REFGUID, BOOL *) override { return E_NOTIMPL; }
    STDMETHODIMP EnableLanguageProfileByDefault(REFCLSID, LANGID, REFGUID, BOOL fEnable) override
    {
        ++m_cEnableDefault;
        if (m_bMutateRegistry && SUCCEEDED(m_hrEnableDefault))
            WriteRegDword(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"Enable", fEnable ? 1 : 0);
        return m_hrEnableDefault;
    }
    STDMETHODIMP SubstituteKeyboardLayout(REFCLSID, LANGID, REFGUID, HKL) override { return E_NOTIMPL; }

    HRESULT m_hrRegister;
    HRESULT m_hrUnregister;
    HRESULT m_hrAddProfile;
    HRESULT m_hrEnableDefault;
    BOOL m_bMutateRegistry;
    ULONG m_cRegister;
    ULONG m_cUnregister;
    ULONG m_cAddProfile;
    ULONG m_cEnableDefault;
};

class CFakeCategoryMgr final : public ITfCategoryMgr
{
public:
    CFakeCategoryMgr()
        : m_hrKeyboard(S_OK)
        , m_hrDisplayAttr(S_OK)
        , m_hrUnregKeyboard(S_OK)
        , m_hrUnregDisplayAttr(S_OK)
        , m_cRegKeyboard(0)
        , m_cUnregKeyboard(0)
        , m_cRegDisplayAttr(0)
        , m_cUnregDisplayAttr(0)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = (riid == IID_IUnknown || riid == IID_ITfCategoryMgr) ? this : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }

    STDMETHODIMP RegisterCategory(REFCLSID, REFGUID rcatid, REFGUID) override
    {
        if (rcatid == GUID_TFCAT_TIP_KEYBOARD)
        {
            ++m_cRegKeyboard;
            return m_hrKeyboard;
        }
        if (rcatid == GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER)
        {
            ++m_cRegDisplayAttr;
            return m_hrDisplayAttr;
        }
        return E_INVALIDARG;
    }
    STDMETHODIMP UnregisterCategory(REFCLSID, REFGUID rcatid, REFGUID) override
    {
        if (rcatid == GUID_TFCAT_TIP_KEYBOARD)
        {
            ++m_cUnregKeyboard;
            return m_hrUnregKeyboard;
        }
        if (rcatid == GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER)
        {
            ++m_cUnregDisplayAttr;
            return m_hrUnregDisplayAttr;
        }
        return S_OK;
    }
    STDMETHODIMP EnumCategoriesInItem(REFGUID, IEnumGUID **) override { return E_NOTIMPL; }
    STDMETHODIMP EnumItemsInCategory(REFGUID, IEnumGUID **) override { return E_NOTIMPL; }
    STDMETHODIMP FindClosestCategory(REFGUID, GUID *, const GUID **, ULONG) override { return E_NOTIMPL; }
    STDMETHODIMP RegisterGUIDDescription(REFCLSID, REFGUID, const WCHAR *, ULONG) override { return E_NOTIMPL; }
    STDMETHODIMP UnregisterGUIDDescription(REFCLSID, REFGUID) override { return E_NOTIMPL; }
    STDMETHODIMP GetGUIDDescription(REFGUID, BSTR *) override { return E_NOTIMPL; }
    STDMETHODIMP RegisterGUIDDWORD(REFCLSID, REFGUID, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnregisterGUIDDWORD(REFCLSID, REFGUID) override { return E_NOTIMPL; }
    STDMETHODIMP GetGUIDDWORD(REFGUID, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP RegisterGUID(REFGUID, TfGuidAtom *) override { return E_NOTIMPL; }
    STDMETHODIMP GetGUID(TfGuidAtom, GUID *) override { return E_NOTIMPL; }
    STDMETHODIMP IsEqualTfGuidAtom(TfGuidAtom, REFGUID, BOOL *) override { return E_NOTIMPL; }

    HRESULT m_hrKeyboard;
    HRESULT m_hrDisplayAttr;
    HRESULT m_hrUnregKeyboard;
    HRESULT m_hrUnregDisplayAttr;
    ULONG m_cRegKeyboard;
    ULONG m_cUnregKeyboard;
    ULONG m_cRegDisplayAttr;
    ULONG m_cUnregDisplayAttr;
};

static void
TestRegistrationRollback(void)
{
    LIBERPY_REG_CONFIG cfg;
    HRESULT hr;

    ZeroMemory(&cfg, sizeof(cfg));
    cfg.clsid = s_ClsidRollbackTest;
    cfg.guidProfile = s_GuidLiberPyProfile;
    cfg.langid = LIBERPY_LANGID;
    cfg.pszClsidDesc = L"LiberPy Rollback Test";
    cfg.pszProfileDesc = L"LiberPy Rollback Profile";
    cfg.pszModulePath = L"C:\\Windows\\System32\\liberpy_rollback_test.dll";
    cfg.bRegisterDisplayAttr = TRUE;

    ok_hr(LiberPyRegisterTipWithServices(NULL, NULL, NULL), E_INVALIDARG);
    {
        LIBERPY_REG_CONFIG badCfg = cfg;
        badCfg.pszModulePath = L"";
        ok_hr(LiberPyRegisterTipWithServices(&badCfg, NULL, NULL), E_INVALIDARG);
    }

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szRollbackClsidKey);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szRollbackTipKey);

    for (int step = 0; step < 5; ++step)
    {
        CFakeProfiles prof;
        CFakeCategoryMgr cat;

        if (step == 0)
            prof.m_hrRegister = E_ACCESSDENIED;
        else if (step == 1)
            prof.m_hrAddProfile = E_FAIL;
        else if (step == 2)
            prof.m_hrEnableDefault = E_UNEXPECTED;
        else if (step == 3)
            cat.m_hrKeyboard = E_FAIL;
        else
            cat.m_hrDisplayAttr = E_OUTOFMEMORY;

        hr = LiberPyRegisterTipWithServices(&cfg, &prof, &cat);
        if (step == 0 && hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) && prof.m_cRegister == 0)
        {
            skip("Cannot write HKLM CLSID test key for rollback test\n");
            return;
        }

        if (step == 0)
        {
            ok_hr(hr, E_ACCESSDENIED);
            ok_long(prof.m_cUnregister, 0);
            ok_long(cat.m_cUnregKeyboard, 0);
        }
        else if (step == 1)
        {
            ok_hr(hr, E_FAIL);
            ok_long(prof.m_cUnregister, 1);
            ok_long(cat.m_cUnregKeyboard, 0);
        }
        else if (step == 2)
        {
            ok_hr(hr, E_UNEXPECTED);
            ok_long(prof.m_cUnregister, 1);
            ok_long(cat.m_cUnregKeyboard, 0);
        }
        else if (step == 3)
        {
            ok_hr(hr, E_FAIL);
            ok_long(prof.m_cUnregister, 1);
            ok_long(cat.m_cUnregKeyboard, 0);
        }
        else
        {
            ok_hr(hr, E_OUTOFMEMORY);
            ok_long(prof.m_cUnregister, 1);
            ok_long(cat.m_cUnregKeyboard, 1);
            ok_long(cat.m_cUnregDisplayAttr, 0);
        }

        ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szRollbackClsidKey),
           "Rollback step %d left orphan CLSID key\n", step);
        ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szRollbackTipKey),
           "Rollback step %d left orphan TIP key\n", step);
    }

    /* Upgrade-safe rollback: failing upgrade must restore pre-existing COM & TIP state */
    for (int step = 0; step < 5; ++step)
    {
        CFakeProfiles prof;
        CFakeCategoryMgr cat;
        WCHAR szBuf[MAX_PATH];
        DWORD dwVal = 0;

        RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szRollbackClsidKey);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szRollbackTipKey);

        ok(WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackClsidKey, NULL, L"Old LiberPy COM"),
           "Failed to seed old CLSID desc\n");
        ok(WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackInprocKey, NULL, L"C:\\Old\\liberpy.dll"),
           "Failed to seed old InprocServer32 path\n");
        ok(WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackInprocKey, L"ThreadingModel", L"Apartment"),
           "Failed to seed old ThreadingModel\n");
        ok(WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"Description", L"Old LiberPy Profile"),
           "Failed to seed old profile desc\n");
        ok(WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"IconFile", L"C:\\Old\\liberpy.dll"),
           "Failed to seed old profile icon\n");
        ok(WriteRegDword(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"IconIndex", 7),
           "Failed to seed old IconIndex\n");
        ok(WriteRegDword(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"Enable", 0),
           "Failed to seed old Enable\n");
        ok(WriteRegString(HKEY_LOCAL_MACHINE, s_szRollbackCatKbdKey, NULL, L""),
           "Failed to seed old keyboard category\n");

        prof.m_bMutateRegistry = TRUE;
        if (step == 0)
            prof.m_hrRegister = E_ACCESSDENIED;
        else if (step == 1)
            prof.m_hrAddProfile = E_FAIL;
        else if (step == 2)
            prof.m_hrEnableDefault = E_UNEXPECTED;
        else if (step == 3)
            cat.m_hrKeyboard = E_FAIL;
        else
            cat.m_hrDisplayAttr = E_OUTOFMEMORY;

        hr = LiberPyRegisterTipWithServices(&cfg, &prof, &cat);
        ok(FAILED(hr), "Upgrade failure step %d unexpectedly succeeded\n", step);
        ok_long(prof.m_cUnregister, 0);
        ok_long(cat.m_cUnregKeyboard, 0);

        ok(ReadRegString(HKEY_LOCAL_MACHINE, s_szRollbackClsidKey, NULL, szBuf, _countof(szBuf)),
           "Upgrade step %d lost old CLSID key\n", step);
        ok_wstr(szBuf, L"Old LiberPy COM");
        ok(ReadRegString(HKEY_LOCAL_MACHINE, s_szRollbackInprocKey, NULL, szBuf, _countof(szBuf)),
           "Upgrade step %d lost old InprocServer32 path\n", step);
        ok_wstr(szBuf, L"C:\\Old\\liberpy.dll");
        ok(ReadRegString(HKEY_LOCAL_MACHINE, s_szRollbackInprocKey, L"ThreadingModel", szBuf, _countof(szBuf)),
           "Upgrade step %d lost ThreadingModel\n", step);
        ok_wstr(szBuf, L"Apartment");

        ok(KeyExists(HKEY_LOCAL_MACHINE, s_szRollbackTipKey),
           "Upgrade step %d wiped pre-existing TIP key\n", step);
        ok(ReadRegString(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"Description", szBuf, _countof(szBuf)),
           "Upgrade step %d lost old profile desc\n", step);
        ok_wstr(szBuf, L"Old LiberPy Profile");
        ok(ReadRegString(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"IconFile", szBuf, _countof(szBuf)),
           "Upgrade step %d lost old profile icon\n", step);
        ok_wstr(szBuf, L"C:\\Old\\liberpy.dll");
        ok(ReadRegDword(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"IconIndex", &dwVal) && dwVal == 7,
           "Upgrade step %d lost old IconIndex (%lu)\n", step, dwVal);
        ok(ReadRegDword(HKEY_LOCAL_MACHINE, s_szRollbackProfileKey, L"Enable", &dwVal) && dwVal == 0,
           "Upgrade step %d lost old Enable (%lu)\n", step, dwVal);
    }

    /* Unregister error reporting & idempotency */
    ok_hr(LiberPyUnregisterTipWithServices(NULL, NULL, NULL), E_INVALIDARG);
    {
        CFakeProfiles prof;
        CFakeCategoryMgr cat;

        prof.m_hrUnregister = E_ACCESSDENIED;
        ok_hr(LiberPyUnregisterTipWithServices(&cfg, &prof, &cat), E_ACCESSDENIED);
        ok_long(prof.m_cUnregister, 1);
        ok_long(cat.m_cUnregKeyboard, 1);
        ok_long(cat.m_cUnregDisplayAttr, 1);
        ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szRollbackClsidKey), "CLSID key not cleaned on unregister\n");
        ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szRollbackTipKey), "TIP key not cleaned on unregister\n");

        prof.m_hrUnregister = S_OK;
        cat.m_hrUnregDisplayAttr = E_FAIL;
        ok_hr(LiberPyUnregisterTipWithServices(&cfg, &prof, &cat), E_FAIL);

        cat.m_hrUnregDisplayAttr = S_OK;
        cat.m_hrUnregKeyboard = E_UNEXPECTED;
        ok_hr(LiberPyUnregisterTipWithServices(&cfg, &prof, &cat), E_UNEXPECTED);

        cat.m_hrUnregKeyboard = S_OK;
        ok_hr(LiberPyUnregisterTipWithServices(&cfg, &prof, &cat), S_OK);
    }

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szRollbackClsidKey);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, s_szRollbackTipKey);
}

static BOOL
ActivateLiberPy(_In_ ITfInputProcessorProfiles *pProfiles)
{
    ITfInputProcessorProfileMgr *pMgr = NULL;
    HRESULT hr;

    pProfiles->ChangeCurrentLanguage(LIBERPY_LANGID);
    pProfiles->EnableLanguageProfile(s_ClsidLiberPy, LIBERPY_LANGID, s_GuidLiberPyProfile, TRUE);
    hr = pProfiles->ActivateLanguageProfile(s_ClsidLiberPy, LIBERPY_LANGID, s_GuidLiberPyProfile);
    if (FAILED(hr) && SUCCEEDED(pProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, (void **)&pMgr)) && pMgr)
    {
        hr = pMgr->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,
                                   LIBERPY_LANGID,
                                   s_ClsidLiberPy,
                                   s_GuidLiberPyProfile,
                                   NULL,
                                   TF_IPPMF_FORPROCESS | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
        pMgr->Release();
    }
    return SUCCEEDED(hr);
}

static void
DeactivateLiberPy(_In_ ITfInputProcessorProfiles *pProfiles)
{
    ITfInputProcessorProfileMgr *pMgr = NULL;

    if (SUCCEEDED(pProfiles->QueryInterface(IID_ITfInputProcessorProfileMgr, (void **)&pMgr)) && pMgr)
    {
        pMgr->DeactivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,
                                LIBERPY_LANGID,
                                s_ClsidLiberPy,
                                s_GuidLiberPyProfile,
                                NULL,
                                0);
        pMgr->Release();
    }
    pProfiles->ActivateLanguageProfile(CLSID_NULL, LIBERPY_LANGID, GUID_NULL);
}

static BOOL
HasFullDictionaryOnDisk(void)
{
    static const WCHAR szDictSuffix[] = L"\\liberpy.dat";
    static const WCHAR szSysnativeDictSuffix[] = L"\\Sysnative\\liberpy.dat";
    WCHAR szPath[MAX_PATH];
    UINT cch = GetSystemDirectoryW(szPath, _countof(szPath));
    if (cch > 0 && cch <= _countof(szPath) - _countof(szDictSuffix) &&
        SUCCEEDED(StringCchCatW(szPath, _countof(szPath), szDictSuffix)) &&
        GetFileAttributesW(szPath) != INVALID_FILE_ATTRIBUTES)
    {
        return TRUE;
    }

    {
        BOOL bWow64 = FALSE;
        if (IsWow64Process(GetCurrentProcess(), &bWow64) && bWow64)
        {
            cch = GetSystemWindowsDirectoryW(szPath, _countof(szPath));
            if (cch > 0 && cch <= _countof(szPath) - _countof(szSysnativeDictSuffix) &&
                SUCCEEDED(StringCchCatW(szPath, _countof(szPath), szSysnativeDictSuffix)) &&
                GetFileAttributesW(szPath) != INVALID_FILE_ATTRIBUTES)
            {
                return TRUE;
            }
        }
    }

    return FALSE;
}

static void
RunTsfIntegration(_In_opt_ FN_DLLCANUNLOADNOW pfnCanUnload)
{
    ITfThreadMgr *pThreadMgr = NULL;
    ITfKeystrokeMgr *pKeyMgr = NULL;
    ITfInputProcessorProfiles *pProfiles = NULL;
    TfClientId tid = TF_CLIENTID_NULL;
    LIBERPY_DOC doc1, doc2;
    BYTE origKeys[256], testKeys[256];
    LONG compStart = -1, compEnd = -1;
    HWND hwndCand;
    HRESULT hr;
    BOOL bHasFullDict;

    ZeroMemory(&doc1, sizeof(doc1));
    ZeroMemory(&doc2, sizeof(doc2));

    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER,
                          IID_ITfThreadMgr, (void **)&pThreadMgr);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !pThreadMgr)
        return;

    hr = pThreadMgr->Activate(&tid);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        pThreadMgr->Release();
        return;
    }

    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                          IID_ITfInputProcessorProfiles, (void **)&pProfiles);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !pProfiles)
    {
        pThreadMgr->Deactivate();
        pThreadMgr->Release();
        return;
    }

    if (!Doc_Init(pThreadMgr, tid, L"", &doc1) || !Doc_Init(pThreadMgr, tid, L"", &doc2))
    {
        Doc_Done(&doc1);
        Doc_Done(&doc2);
        pProfiles->Release();
        pThreadMgr->Deactivate();
        pThreadMgr->Release();
        return;
    }

    ok_hr(pThreadMgr->SetFocus(doc1.pDocMgr), S_OK);
    if (!ActivateLiberPy(pProfiles))
    {
        skip("Could not activate LiberPy profile on current host\n");
        goto Cleanup;
    }

    hr = pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeyMgr);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !pKeyMgr)
        goto Cleanup;

    /* Verify LiberPy took foreground keystroke sink */
    {
        CLSID clsidFg = GUID_NULL;
        ok_hr(pKeyMgr->GetForeground(&clsidFg), S_OK);
        ok(IsEqualCLSID(clsidFg, s_ClsidLiberPy), "LiberPy is not the foreground TIP\n");
    }

    GetKeyboardState(origKeys);
    ZeroMemory(testKeys, sizeof(testKeys));
    SetKeyboardState(testKeys);

    /* 1. nihao -> Space -> "你好" exactly once */
    doc1.pStore->ResetCounts();
    TypeLetters(pKeyMgr, "NIHAO");
    ok_wstr(doc1.pStore->Text(), L"ni'hao");
    ok_long(CountCompositions(doc1.pContext), 1);
    ok_long(doc1.pStore->m_cStartComp, 1);
    ok(GetFirstCompositionExtent(doc1.pContext, tid, &compStart, &compEnd), "No composition extent\n");
    ok(compStart == 0 && compEnd == 6, "Unexpected composition range [%ld,%ld]\n", compStart, compEnd);
    ok(doc1.pStore->m_selection.acpStart == 6 && doc1.pStore->m_selection.acpEnd == 6,
       "Unexpected selection [%ld,%ld]\n", doc1.pStore->m_selection.acpStart, doc1.pStore->m_selection.acpEnd);
    hwndCand = FindThreadCandidateWindow();
    ok(hwndCand != NULL && IsWindowVisible(hwndCand), "Candidate window not visible for nihao\n");
    ok(GetFocus() != hwndCand, "Candidate window stole focus\n");

    ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not eaten\n");
    ok_wstr(doc1.pStore->Text(), L"你好");
    ok_long(CountCompositions(doc1.pContext), 0);
    ok_long(doc1.pStore->m_cEndComp, 1);
    ok(doc1.pStore->m_selection.acpStart == 2 && doc1.pStore->m_selection.acpEnd == 2,
       "Unexpected selection after commit [%ld,%ld]\n",
       doc1.pStore->m_selection.acpStart, doc1.pStore->m_selection.acpEnd);
    ok(!IsWindowVisible(hwndCand), "Candidate window still visible after commit\n");

    /* 2. ni -> Esc -> document unchanged, candidate window hidden */
    TypeLetters(pKeyMgr, "NI");
    ok_wstr(doc1.pStore->Text(), L"你好ni");
    ok(IsWindowVisible(hwndCand), "Candidate window not visible for ni\n");
    ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Escape not eaten\n");
    ok_wstr(doc1.pStore->Text(), L"你好");
    ok_long(CountCompositions(doc1.pContext), 0);
    ok(!IsWindowVisible(hwndCand), "Candidate window still visible after Esc\n");

    /* 3. Jianpin nh -> "你好", full zhongwen -> "中文" */
    TypeLetters(pKeyMgr, "NH");
    ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not eaten for nh\n");
    ok_wstr(doc1.pStore->Text(), L"你好你好");
    TypeLetters(pKeyMgr, "ZHONGWEN");
    ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not eaten for zhongwen\n");
    ok_wstr(doc1.pStore->Text(), L"你好你好中文");

    /* 4. Optional full dictionary: caozuoxitong -> "操作系统", zhelishi -> "这里是" */
    bHasFullDict = HasFullDictionaryOnDisk();
    if (bHasFullDict)
    {
        TypeLetters(pKeyMgr, "CAOZUOXITONG");
        ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not eaten for caozuoxitong\n");
        ok_wstr(doc1.pStore->Text(), L"你好你好中文操作系统");

        TypeLetters(pKeyMgr, "ZHELISHI");
        ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not eaten for zhelishi\n");
        ok_wstr(doc1.pStore->Text(), L"你好你好中文操作系统这里是");
    }

    /* 5. Segmented selection on xi'an -> '1' commits first syllable, Esc cancels remainder "an" */
    {
        WCHAR szBefore[256];
        SIZE_T cchBefore;
        StringCchCopyW(szBefore, _countof(szBefore), doc1.pStore->Text());
        cchBefore = wcslen(szBefore);

        TypeLetters(pKeyMgr, "XI'AN");
        ok_long(CountCompositions(doc1.pContext), 1);
        ok(SendTsfKey(pKeyMgr, '1', 1, FALSE, TRUE), "Digit 1 not eaten for segmented commit\n");
        ok_long(CountCompositions(doc1.pContext), 1);
        ok(GetFirstCompositionExtent(doc1.pContext, tid, &compStart, &compEnd), "Missing remaining composition\n");
        ok(compStart == (LONG)(cchBefore + 1) && compEnd == (LONG)(cchBefore + 3),
           "Unexpected remaining range [%ld,%ld] after segmented commit\n", compStart, compEnd);
        ok(wcsncmp(doc1.pStore->Text() + compStart, L"an", 2) == 0,
           "Remaining composition is not 'an'\n");

        ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc not eaten after segmented commit\n");
        ok_long(CountCompositions(doc1.pContext), 0);
        ok(wcslen(doc1.pStore->Text()) == cchBefore + 1, "Expected 1 committed char kept after Esc\n");
        ok(wcsncmp(doc1.pStore->Text(), szBefore, cchBefore) == 0, "Earlier text corrupted\n");
    }

    /* 6. Enter commits raw user string without auto-inserted apostrophe */
    {
        WCHAR szExpected[256];
        StringCchPrintfW(szExpected, _countof(szExpected), L"%lsnihao", doc1.pStore->Text());
        TypeLetters(pKeyMgr, "NIHAO");
        ok(SendTsfKey(pKeyMgr, VK_RETURN, 1, FALSE, TRUE), "Enter not eaten\n");
        ok_wstr(doc1.pStore->Text(), szExpected);
        ok_long(CountCompositions(doc1.pContext), 0);
    }

    /* 7. Shortcuts not swallowed, Shift tap toggles once, Shift+A does not toggle */
    {
        BOOL fEaten = TRUE;
        testKeys[VK_CONTROL] = 0x80;
        SetKeyboardState(testKeys);
        ok(!SendTsfKey(pKeyMgr, 'C', 1, FALSE, TRUE), "Ctrl+C was swallowed\n");
        testKeys[VK_CONTROL] = 0;
        SetKeyboardState(testKeys);

        ok_hr(pKeyMgr->KeyDown(VK_F4, (KF_ALTDOWN << 16) | 1, &fEaten), S_OK);
        ok(!fEaten, "Alt+F4 was swallowed\n");

        /* Clean Shift tap -> English mode */
        testKeys[VK_SHIFT] = 0x80;
        SetKeyboardState(testKeys);
        ok(SendTsfKey(pKeyMgr, VK_SHIFT, 1, FALSE, TRUE), "Shift down not handled\n");
        testKeys[VK_SHIFT] = 0;
        SetKeyboardState(testKeys);
        ok(SendTsfKey(pKeyMgr, VK_SHIFT, 0xC0000001L, TRUE, TRUE), "Shift up not handled\n");
        ok(!SendTsfKey(pKeyMgr, 'A', 1, FALSE, TRUE), "Letter eaten while in English mode\n");

        /* Second Shift tap -> back to Chinese mode */
        testKeys[VK_SHIFT] = 0x80;
        SetKeyboardState(testKeys);
        ok(SendTsfKey(pKeyMgr, VK_SHIFT, 1, FALSE, TRUE), "Second Shift down not handled\n");
        testKeys[VK_SHIFT] = 0;
        SetKeyboardState(testKeys);
        ok(SendTsfKey(pKeyMgr, VK_SHIFT, 0xC0000001L, TRUE, TRUE), "Second Shift up not handled\n");

        /* Shift+A must NOT toggle mode */
        testKeys[VK_SHIFT] = 0x80;
        SetKeyboardState(testKeys);
        ok(SendTsfKey(pKeyMgr, VK_SHIFT, 1, FALSE, TRUE), "Shift down for Shift+A\n");
        ok(!SendTsfKey(pKeyMgr, 'A', 1, FALSE, TRUE), "Shift+A was eaten\n");
        testKeys[VK_SHIFT] = 0;
        SetKeyboardState(testKeys);
        ok(!SendTsfKey(pKeyMgr, VK_SHIFT, 0xC0000001L, TRUE, TRUE), "Shift+A toggled mode on Shift up\n");

        /* Ctrl+Space preserved key toggles to English and back */
        fEaten = FALSE;
        ok_hr(pKeyMgr->SimulatePreservedKey(doc1.pContext, s_GuidLiberPyToggleMode, &fEaten), S_OK);
        ok(fEaten, "Ctrl+Space preserved key not eaten\n");
        ok(!SendTsfKey(pKeyMgr, 'A', 1, FALSE, TRUE), "Still Chinese after Ctrl+Space\n");
        fEaten = FALSE;
        ok_hr(pKeyMgr->SimulatePreservedKey(doc1.pContext, s_GuidLiberPyToggleMode, &fEaten), S_OK);
        ok(fEaten, "Second Ctrl+Space not eaten\n");
    }

    /* 8. Layout not ready / empty rect hides candidate window until OnLayoutChange */
    doc1.pStore->m_hrTextExt = TS_E_NOLAYOUT;
    TypeLetters(pKeyMgr, "NI");
    ok_long(CountCompositions(doc1.pContext), 1);
    ok(!IsWindowVisible(hwndCand), "Candidate window shown despite TS_E_NOLAYOUT\n");

    doc1.pStore->m_hrTextExt = S_OK;
    SetRectEmpty(&doc1.pStore->m_rcTextExt);
    if (doc1.pStore->m_pSink)
        doc1.pStore->m_pSink->OnLayoutChange(TS_LC_CHANGE, 1);
    ok(!IsWindowVisible(hwndCand), "Candidate window shown for empty rect\n");

    SetRect(&doc1.pStore->m_rcTextExt, 140, 220, 190, 240);
    if (doc1.pStore->m_pSink)
        doc1.pStore->m_pSink->OnLayoutChange(TS_LC_CHANGE, 1);
    ok(IsWindowVisible(hwndCand), "Candidate window did not appear after valid OnLayoutChange\n");
    {
        RECT rcWin;
        ok(GetWindowRect(hwndCand, &rcWin), "GetWindowRect failed\n");
        ok(rcWin.left == 140 && rcWin.top == 244,
           "Candidate window at (%ld,%ld), expected (140,244)\n", rcWin.left, rcWin.top);
    }

    /* 9. Focus switch hides candidate window; returning to same context restores it */
    ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
    ok(!IsWindowVisible(hwndCand), "Candidate window visible after focus moved to doc2\n");
    ok_wstr(doc2.pStore->Text(), L"");

    ok_hr(pThreadMgr->SetFocus(doc1.pDocMgr), S_OK);
    ok(IsWindowVisible(hwndCand), "Candidate window not restored on return to doc1\n");

    /* 10. Typing in doc2 cleanly cancels doc1 composition and writes only to doc2 */
    ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
    TypeLetters(pKeyMgr, "ZW");
    ok_long(CountCompositions(doc1.pContext), 0);
    ok_long(CountCompositions(doc2.pContext), 1);
    ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not eaten in doc2\n");
    ok_wstr(doc2.pStore->Text(), L"中文");
    ok_long(CountCompositions(doc2.pContext), 0);

    /* 11. Async edit session arriving after focus change must not write into either document */
    {
        WCHAR szDoc1Before[256];
        StringCchCopyW(szDoc1Before, _countof(szDoc1Before), doc1.pStore->Text());

        ok_hr(pThreadMgr->SetFocus(doc1.pDocMgr), S_OK);
        doc1.pStore->m_lockMode = LOCK_GRANT_ASYNC;
        ok(SendTsfKey(pKeyMgr, 'N', 1, FALSE, TRUE), "Async key not queued\n");
        ok_wstr(doc1.pStore->Text(), szDoc1Before);

        ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
        PumpPendingMessages();
        doc1.pStore->GrantPending();
        ok_wstr(doc1.pStore->Text(), szDoc1Before);
        ok_wstr(doc2.pStore->Text(), L"中文");
        ok_long(CountCompositions(doc1.pContext), 0);
        ok_long(CountCompositions(doc2.pContext), 0);
        ok(!IsWindowVisible(hwndCand), "Candidate window opened from stale async session\n");
        doc1.pStore->m_lockMode = LOCK_GRANT_SYNC;
    }

    /* 12. Read-only document does not accept edits */
    doc2.pStore->m_dwDynamicFlags = TS_SD_READONLY;
    ok(!SendTsfKey(pKeyMgr, 'N', 1, FALSE, TRUE), "Key eaten on read-only document\n");
    ok_wstr(doc2.pStore->Text(), L"中文");
    ok_long(CountCompositions(doc2.pContext), 0);
    ok(!IsWindowVisible(hwndCand), "Candidate window shown on read-only document\n");
    doc2.pStore->m_dwDynamicFlags = 0;

    /* 13. Refused StartComposition (*pfOk = FALSE, S_OK + NULL composition) */
    doc2.pStore->m_fAcceptComposition = FALSE;
    doc2.pStore->ResetCounts();
    {
        BOOL fEaten = TRUE;
        ok_hr(pKeyMgr->KeyDown('N', 1, &fEaten), S_OK);
        ok(!fEaten, "Key reported eaten when StartComposition was refused\n");
    }
    ok_long(doc2.pStore->m_cStartComp, 1);
    ok_long(doc2.pStore->m_cSetText, 0);
    ok_wstr(doc2.pStore->Text(), L"中文");
    ok_long(CountCompositions(doc2.pContext), 0);
    ok(!IsWindowVisible(hwndCand), "Candidate window shown when composition refused\n");
    doc2.pStore->m_fAcceptComposition = TRUE;

    /* 14. External TerminateComposition clears state and prevents ghost restore */
    TypeLetters(pKeyMgr, "NI");
    ok_long(CountCompositions(doc2.pContext), 1);
    ok(IsWindowVisible(hwndCand), "Candidate window not visible before TerminateComposition\n");
    {
        ITfContextOwnerCompositionServices *pServices = NULL;
        ok_hr(doc2.pContext->QueryInterface(IID_ITfContextOwnerCompositionServices, (void **)&pServices), S_OK);
        if (pServices)
        {
            ok_hr(pServices->TerminateComposition(NULL), S_OK);
            pServices->Release();
        }
    }
    ok_long(CountCompositions(doc2.pContext), 0);
    ok(!IsWindowVisible(hwndCand), "Candidate window still visible after external TerminateComposition\n");
    ok_hr(pThreadMgr->SetFocus(doc1.pDocMgr), S_OK);
    ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
    ok(!IsWindowVisible(hwndCand), "Candidate window reopened after terminated composition\n");

    /* 15. Repeated deactivate & reactivate leaves zero orphan windows and stays functional */
    TypeLetters(pKeyMgr, "NI");
    ok(IsWindowVisible(hwndCand), "Candidate window not visible before deactivate\n");
    DeactivateLiberPy(pProfiles);
    ok(!IsWindow(hwndCand), "Candidate window survived Deactivate\n");
    ok_long(CountCompositions(doc2.pContext), 0);

    ok(ActivateLiberPy(pProfiles), "Could not reactivate LiberPy\n");
    ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
    {
        WCHAR szExpected[256];
        StringCchPrintfW(szExpected, _countof(szExpected), L"%ls你好", doc2.pStore->Text());
        TypeLetters(pKeyMgr, "NIHAO");
        ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not eaten after reactivate\n");
        ok_wstr(doc2.pStore->Text(), szExpected);
    }

    /* 16. Preserve pre-existing selection on cancel (Esc / Backspace) and keep partial commit */
    {
        LIBERPY_DOC a;

        /* 16a. Esc restores pre-existing selected text */
        if (Doc_Init(pThreadMgr, tid, L"abc", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_selection.acpStart = 1;
            a.pStore->m_selection.acpEnd = 2;
            TypeLetters(pKeyMgr, "N");
            ok_wstr(a.pStore->Text(), L"anc");
            ok_long(CountCompositions(a.pContext), 1);
            ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc ignored on selection cancel\n");
            ok_wstr(a.pStore->Text(), L"abc");
            ok_long(CountCompositions(a.pContext), 0);
            ok(a.pStore->m_selection.acpStart == 1 && a.pStore->m_selection.acpEnd == 2,
               "Selection not restored after Esc [%ld,%ld]\n",
               a.pStore->m_selection.acpStart, a.pStore->m_selection.acpEnd);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 16b. Last Backspace cancels and restores pre-existing selected text */
        if (Doc_Init(pThreadMgr, tid, L"abc", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_selection.acpStart = 1;
            a.pStore->m_selection.acpEnd = 2;
            TypeLetters(pKeyMgr, "N");
            ok_wstr(a.pStore->Text(), L"anc");
            ok(SendTsfKey(pKeyMgr, VK_BACK, 1, FALSE, TRUE), "Backspace ignored on selection cancel\n");
            ok_wstr(a.pStore->Text(), L"abc");
            ok_long(CountCompositions(a.pContext), 0);
            ok(a.pStore->m_selection.acpStart == 1 && a.pStore->m_selection.acpEnd == 2,
               "Selection not restored after Backspace [%ld,%ld]\n",
               a.pStore->m_selection.acpStart, a.pStore->m_selection.acpEnd);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 16c. Segmented partial commit discards saved selection so Esc keeps committed Hanzi */
        if (Doc_Init(pThreadMgr, tid, L"abc", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_selection.acpStart = 1;
            a.pStore->m_selection.acpEnd = 2;
            TypeLetters(pKeyMgr, "XI'AN");
            ok_long(CountCompositions(a.pContext), 1);
            ok(SendTsfKey(pKeyMgr, '1', 1, FALSE, TRUE), "Digit 1 ignored for segmented commit over selection\n");
            ok_long(CountCompositions(a.pContext), 1);
            ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc ignored after segmented commit over selection\n");
            ok_long(CountCompositions(a.pContext), 0);
            ok(wcslen(a.pStore->Text()) == 3 && a.pStore->Text()[0] == L'a' &&
               a.pStore->Text()[1] != L'b' && a.pStore->Text()[2] == L'c',
               "Segmented commit over selection corrupted text: %ls\n", a.pStore->Text());
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 16d. Normal commit replaces selected text cleanly */
        if (Doc_Init(pThreadMgr, tid, L"abc", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_selection.acpStart = 1;
            a.pStore->m_selection.acpEnd = 2;
            TypeLetters(pKeyMgr, "NI");
            ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space ignored for commit over selection\n");
            ok_wstr(a.pStore->Text(), L"a你c");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }
    }

    /* 17. Cross-context Ctrl+Space and Shift tap must never commit/mutate another context */
    {
        LIBERPY_DOC a;
        BOOL eaten = FALSE;

        /* 17a. Ctrl+Space in doc2 preserves doc1 composition */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "NIHAO");
            ok_wstr(a.pStore->Text(), L"ni'hao");
            ok_long(CountCompositions(a.pContext), 1);

            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            ok_hr(pKeyMgr->SimulatePreservedKey(doc2.pContext, s_GuidLiberPyToggleMode, &eaten), S_OK);
            ok(eaten, "Ctrl+Space in doc2 not eaten\n");
            ok_wstr(a.pStore->Text(), L"ni'hao");
            ok_long(CountCompositions(a.pContext), 1);
            ok(!SendTsfKey(pKeyMgr, 'A', 1, FALSE, TRUE), "Doc2 not in English mode after Ctrl+Space\n");

            /* Toggle back to Chinese in doc2 and return to doc1 */
            eaten = FALSE;
            ok_hr(pKeyMgr->SimulatePreservedKey(doc2.pContext, s_GuidLiberPyToggleMode, &eaten), S_OK);
            ok(eaten, "Second Ctrl+Space in doc2 not eaten\n");
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            ok_wstr(a.pStore->Text(), L"ni'hao");
            ok_long(CountCompositions(a.pContext), 1);
            hwndCand = FindThreadCandidateWindow();
            ok(hwndCand != NULL && IsWindowVisible(hwndCand),
               "Candidate window not restored in doc1 after round-trip Ctrl+Space in doc2\n");
            ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc failed after returning to doc1\n");
            ok_wstr(a.pStore->Text(), L"");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 17b. Shift tap in doc2 preserves doc1 composition */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "NIHAO");
            ok_wstr(a.pStore->Text(), L"ni'hao");
            ok_long(CountCompositions(a.pContext), 1);

            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            testKeys[VK_SHIFT] = 0x80;
            SetKeyboardState(testKeys);
            ok(SendTsfKey(pKeyMgr, VK_SHIFT, 1, FALSE, TRUE), "Shift down in doc2 not eaten\n");
            testKeys[VK_SHIFT] = 0;
            SetKeyboardState(testKeys);
            ok(SendTsfKey(pKeyMgr, VK_SHIFT, 0xC0000001L, TRUE, TRUE), "Shift up in doc2 not eaten\n");
            ok_wstr(a.pStore->Text(), L"ni'hao");
            ok_long(CountCompositions(a.pContext), 1);
            ok(!SendTsfKey(pKeyMgr, 'A', 1, FALSE, TRUE), "Doc2 not in English mode after Shift tap\n");

            testKeys[VK_SHIFT] = 0x80;
            SetKeyboardState(testKeys);
            ok(SendTsfKey(pKeyMgr, VK_SHIFT, 1, FALSE, TRUE), "Second Shift down in doc2 not eaten\n");
            testKeys[VK_SHIFT] = 0;
            SetKeyboardState(testKeys);
            ok(SendTsfKey(pKeyMgr, VK_SHIFT, 0xC0000001L, TRUE, TRUE), "Second Shift up in doc2 not eaten\n");

            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            ok_wstr(a.pStore->Text(), L"ni'hao");
            ok_long(CountCompositions(a.pContext), 1);
            ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space failed in doc1 after Shift round-trip\n");
            ok_wstr(a.pStore->Text(), L"你好");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }
    }

    /* 18. Async edit-session key queue consistency (LOCK_GRANT_ASYNC) */
    {
        LIBERPY_DOC a;

        /* 18a. Async NI + Space commits "你", trailing Space is not eaten */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            TypeLetters(pKeyMgr, "NI");
            ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE),
               "Space was not eaten before granting async edit session\n");
            ok(!SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE),
               "Extra Space after predicted commit was wrongly eaten\n");
            ok_long((LONG)wcslen(a.pStore->Text()), 0);
            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            ok_hr(a.pStore->GrantPending(), S_OK);
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"你");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 18b. Async NI + '1' commits "你" */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            TypeLetters(pKeyMgr, "NI");
            ok(SendTsfKey(pKeyMgr, '1', 1, FALSE, TRUE), "Digit '1' not eaten in async queue\n");
            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            ok_hr(a.pStore->GrantPending(), S_OK);
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"你");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 18c. Async NI + Backspace + Backspace cancels predicted composition so Space is not eaten */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            TypeLetters(pKeyMgr, "NI");
            ok(SendTsfKey(pKeyMgr, VK_BACK, 1, FALSE, TRUE), "First Backspace not eaten in async queue\n");
            ok(SendTsfKey(pKeyMgr, VK_BACK, 1, FALSE, TRUE), "Second Backspace not eaten in async queue\n");
            ok(!SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space eaten after async Backspace cancel\n");
            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            ok_hr(a.pStore->GrantPending(), S_OK);
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 18d. Async NI + Esc cancels cleanly */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            TypeLetters(pKeyMgr, "NI");
            ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc not eaten in async queue\n");
            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            ok_hr(a.pStore->GrantPending(), S_OK);
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }

        /* 18e. Async NI + Space when StartComposition is refused cleanly aborts remaining queue */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_fAcceptComposition = FALSE;
            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            a.pStore->ResetCounts();
            TypeLetters(pKeyMgr, "NI");
            ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space not queued before async rejection\n");
            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            a.pStore->GrantPending();
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"");
            ok_long(CountCompositions(a.pContext), 0);
            ok_long(a.pStore->m_cSetText, 0);

            /* Subsequent normal input works cleanly once composition is accepted again */
            a.pStore->m_fAcceptComposition = TRUE;
            TypeLetters(pKeyMgr, "NI");
            ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space failed after async rejection recovery\n");
            ok_wstr(a.pStore->Text(), L"你");
            ok_long(CountCompositions(a.pContext), 0);
            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }
    }

    /* 19. Async cross-context cancel (old doc is LOCK_GRANT_ASYNC while typing in new doc) */
    {
        LIBERPY_DOC a, b;

        /* 19a. Old doc cancelled asynchronously without disturbing new doc */
        ZeroMemory(&a, sizeof(a));
        ZeroMemory(&b, sizeof(b));
        if (Doc_Init(pThreadMgr, tid, L"", &a) && Doc_Init(pThreadMgr, tid, L"", &b))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "NI");
            ok_wstr(a.pStore->Text(), L"ni");
            ok_long(CountCompositions(a.pContext), 1);

            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            a.pStore->ResetCounts();
            ok_hr(pThreadMgr->SetFocus(b.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "Z");
            ok_wstr(b.pStore->Text(), L"z");
            ok_long(CountCompositions(b.pContext), 1);
            ok(a.pStore->m_pendingLock != 0, "Expected async cancel lock pending on doc A\n");

            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            ok_hr(a.pStore->GrantPending(), S_OK);
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"");
            ok_long(CountCompositions(a.pContext), 0);
            ok(a.pStore->m_cEndComp >= 1, "Expected OnEndComposition on doc A after async cancel\n");
            ok_wstr(b.pStore->Text(), L"z");
            ok_long(CountCompositions(b.pContext), 1);

            ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc failed on doc B\n");
            ok_wstr(b.pStore->Text(), L"");
            ok_long(CountCompositions(b.pContext), 0);
        }
        ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
        Doc_Done(&b);
        Doc_Done(&a);

        /* 19b. Async cross-context cancel also restores pre-existing selection on old doc */
        ZeroMemory(&a, sizeof(a));
        ZeroMemory(&b, sizeof(b));
        if (Doc_Init(pThreadMgr, tid, L"abc", &a) && Doc_Init(pThreadMgr, tid, L"", &b))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_selection.acpStart = 1;
            a.pStore->m_selection.acpEnd = 2;
            TypeLetters(pKeyMgr, "NI");
            ok_wstr(a.pStore->Text(), L"anic");

            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            ok_hr(pThreadMgr->SetFocus(b.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "Z");
            ok_wstr(b.pStore->Text(), L"z");

            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            ok_hr(a.pStore->GrantPending(), S_OK);
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"abc");
            ok_long(CountCompositions(a.pContext), 0);
            ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc failed on doc B (19b)\n");
        }
        ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
        Doc_Done(&b);
        Doc_Done(&a);
    }

    /* 20. Async Deactivate cancel, DllCanUnloadNow refcount safety, and destroyed-context safety */
    {
        LIBERPY_DOC a, b;

        /* 20a. Deactivate while doc is LOCK_GRANT_ASYNC keeps DLL alive until cancel session completes */
        if (Doc_Init(pThreadMgr, tid, L"", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "NI");
            ok_wstr(a.pStore->Text(), L"ni");
            ok_long(CountCompositions(a.pContext), 1);

            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            a.pStore->ResetCounts();
            DeactivateLiberPy(pProfiles);
            ok(FindThreadCandidateWindow() == NULL, "Candidate window survived async Deactivate\n");
            ok(a.pStore->m_pendingLock != 0, "Expected async cancel lock pending after Deactivate\n");
            if (pfnCanUnload)
                ok_hr(pfnCanUnload(), S_FALSE);

            a.pStore->m_lockMode = LOCK_GRANT_SYNC;
            ok_hr(a.pStore->GrantPending(), S_OK);
            PumpPendingMessages();
            ok_wstr(a.pStore->Text(), L"");
            ok_long(CountCompositions(a.pContext), 0);
            ok(a.pStore->m_cEndComp >= 1, "Expected OnEndComposition after async Deactivate cancel\n");
            if (pfnCanUnload)
                ok_hr(pfnCanUnload(), S_OK);

            Doc_Done(&a);
        }

        /* 20b. Destroyed old doc before GrantPending() does not crash or leak DLL refs */
        ok(ActivateLiberPy(pProfiles), "Could not reactivate LiberPy for 20b\n");
        ZeroMemory(&a, sizeof(a));
        ZeroMemory(&b, sizeof(b));
        if (Doc_Init(pThreadMgr, tid, L"", &a) && Doc_Init(pThreadMgr, tid, L"", &b))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "NI");
            a.pStore->m_lockMode = LOCK_GRANT_ASYNC;
            ok_hr(pThreadMgr->SetFocus(b.pDocMgr), S_OK);
            TypeLetters(pKeyMgr, "Z");
            ok(a.pStore->m_pendingLock != 0, "Expected pending async cancel before destroying doc A\n");
            Doc_Done(&a);
            ok_wstr(b.pStore->Text(), L"z");
            ok_long(CountCompositions(b.pContext), 1);
            ok(SendTsfKey(pKeyMgr, VK_ESCAPE, 1, FALSE, TRUE), "Esc failed on doc B (20b)\n");
            ok_wstr(b.pStore->Text(), L"");
        }
        ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
        Doc_Done(&b);
        Doc_Done(&a);
    }

    /* 21. Fallback to GetSelection when InsertTextAtSelection fails, and reject empty selection */
    {
        LIBERPY_DOC a;

        if (Doc_Init(pThreadMgr, tid, L"abc", &a))
        {
            ok_hr(pThreadMgr->SetFocus(a.pDocMgr), S_OK);
            a.pStore->m_selection.acpStart = 1;
            a.pStore->m_selection.acpEnd = 2;
            a.pStore->m_hrInsertTextAtSelection = E_FAIL;

            TypeLetters(pKeyMgr, "NI");
            ok_wstr(a.pStore->Text(), L"anic");
            ok_long(CountCompositions(a.pContext), 1);
            ok(SendTsfKey(pKeyMgr, VK_SPACE, 1, FALSE, TRUE), "Space failed after GetSelection fallback\n");
            ok_wstr(a.pStore->Text(), L"a你c");
            ok_long(CountCompositions(a.pContext), 0);

            a.pStore->m_fEmptySelection = TRUE;
            {
                BOOL fEaten = TRUE;
                ok_hr(pKeyMgr->KeyDown('N', 1, &fEaten), S_OK);
                ok(!fEaten, "Key reported eaten when both InsertTextAtSelection failed and GetSelection was empty\n");
            }
            ok_wstr(a.pStore->Text(), L"a你c");
            ok_long(CountCompositions(a.pContext), 0);
            ok(FindThreadCandidateWindow() == NULL || !IsWindowVisible(FindThreadCandidateWindow()),
               "Candidate window visible after empty selection rejection\n");

            ok_hr(pThreadMgr->SetFocus(doc2.pDocMgr), S_OK);
            Doc_Done(&a);
        }
    }

    SetKeyboardState(origKeys);
    pKeyMgr->Release();

Cleanup:
    DeactivateLiberPy(pProfiles);
    ok(FindThreadCandidateWindow() == NULL, "Orphan candidate window remained after final Deactivate\n");
    Doc_Done(&doc2);
    Doc_Done(&doc1);
    pProfiles->Release();
    pThreadMgr->Deactivate();
    pThreadMgr->Release();
}

static void
TestCandidateWindowClose(void)
{
    ITfThreadMgrEx *pThreadMgr = NULL;
    ITfInputProcessorProfiles *pProfiles = NULL;
    ITfKeystrokeMgr *pKeyMgr = NULL;
    TfClientId tid = TF_CLIENTID_NULL;
    BYTE origKeys[256], testKeys[256] = { 0 };
    LIBERPY_DOC doc;
    HWND hwndEdit, hwndCand;
    CLSID clsidFg;
    DWORD dwFlags;

    ok_hr(CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgrEx, (void **)&pThreadMgr),
          S_OK);
    ok_hr(CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles,
                           (void **)&pProfiles), S_OK);
    if (!pThreadMgr || !pProfiles)
        return;

    ok_hr(pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeyMgr), S_OK);
    ok_hr(pThreadMgr->Activate(&tid), S_OK);
    hwndEdit = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                               GetModuleHandleW(NULL), NULL);
    SetForegroundWindow(hwndEdit);
    SetFocus(hwndEdit);
    PumpPendingMessages();
    GetKeyboardState(origKeys);
    SetKeyboardState(testKeys);

    if (Doc_Init(pThreadMgr, tid, L"", &doc) && ActivateLiberPy(pProfiles))
    {
        ok_hr(pThreadMgr->SetFocus(doc.pDocMgr), S_OK);
        TypeLetters(pKeyMgr, "NI");
        hwndCand = FindThreadCandidateWindow();
        ok(hwndCand && IsWindowVisible(hwndCand), "no candidate window\n");
        ok(GetClassLongPtrW(hwndCand, GCL_STYLE) & CS_IME, "the candidate window is no IME window\n");

        ok(DestroyWindow(hwndCand), "DestroyWindow failed: %lu\n", GetLastError());
        PumpPendingMessages();
        ok_hr(pThreadMgr->GetActiveFlags(&dwFlags), S_OK);
        ok(!(dwFlags & TF_TMF_NOACTIVATETIP), "candidate window closed: flags 0x%lx\n", dwFlags);
        ok_hr(pKeyMgr->GetForeground(&clsidFg), S_OK);
        ok(IsEqualCLSID(clsidFg, s_ClsidLiberPy), "candidate window closed: LiberPy is not in the foreground\n");

        TypeLetters(pKeyMgr, "H");
        ok_wstr(doc.pStore->Text(), L"ni'h");
        hwndCand = FindThreadCandidateWindow();
        ok(hwndCand && IsWindowVisible(hwndCand), "no candidate window after the next key\n");

        ok(DestroyWindow(hwndEdit), "DestroyWindow failed: %lu\n", GetLastError());
        PumpPendingMessages();
        ok_hr(pThreadMgr->GetActiveFlags(&dwFlags), S_OK);
        ok(dwFlags & TF_TMF_NOACTIVATETIP, "editor closed: flags 0x%lx\n", dwFlags);
        ok(!FindThreadCandidateWindow(), "editor closed: the candidate window is still there\n");
    }
    else
    {
        skip("Could not activate LiberPy\n");
    }

    SetKeyboardState(origKeys);
    DeactivateLiberPy(pProfiles);
    Doc_Done(&doc);
    if (IsWindow(hwndEdit))
        DestroyWindow(hwndEdit);
    pKeyMgr->Release();
    pProfiles->Release();
    ok_hr(pThreadMgr->Deactivate(), S_OK);
    pThreadMgr->Release();
}

START_TEST(liberpy)
{
    WCHAR szPath[MAX_PATH];
    WCHAR *pSlash;
    DWORD cch;
    HMODULE hMod;
    HKL hklOrig = GetKeyboardLayout(0);
    HKL hklZh = NULL;
    BOOL bLoadedZh = FALSE;
    FN_DLLREGISTERSERVER pfnReg;
    FN_DLLUNREGISTERSERVER pfnUnreg;
    FN_DLLCANUNLOADNOW pfnCanUnload;
    PROD_REG_SNAPSHOT prodBefore;

    ok(wcscmp(LIBERPY_CLSID_STR, LIBERPY_PROD_CLSID_STR) != 0,
       "Test CLSID must not collide with production LiberPy CLSID\n");
    ok(wcscmp(LIBERPY_PROFILE_STR, LIBERPY_PROD_PROFILE_STR) != 0,
       "Test Profile GUID must not collide with production LiberPy Profile GUID\n");

    CaptureProdSnapshot(&prodBefore);
    CoInitialize(NULL);

    cch = GetModuleFileNameW(NULL, szPath, _countof(szPath));
    pSlash = (cch && cch < _countof(szPath)) ? wcsrchr(szPath, L'\\') : NULL;
    if (!pSlash || FAILED(StringCchCopyW(pSlash + 1, _countof(szPath) - (SIZE_T)(pSlash + 1 - szPath),
                                         L"liberpy_test.dll")))
    {
        ok(FALSE, "Cannot build path to liberpy_test.dll\n");
        VerifyProdSnapshotUnchanged(&prodBefore, "path-error");
        CoUninitialize();
        return;
    }

    hMod = LoadLibraryW(szPath);
    ok(hMod != NULL, "LoadLibraryW(%ls) failed with %lu\n", szPath, GetLastError());
    if (!hMod)
    {
        VerifyProdSnapshotUnchanged(&prodBefore, "load-error");
        CoUninitialize();
        return;
    }

    TestComLifecycle(hMod);
    TestReentrantDeactivate(hMod);
    TestRegistrationRollback();
    VerifyProdSnapshotUnchanged(&prodBefore, "after-rollback");

    pfnReg = (FN_DLLREGISTERSERVER)GetProcAddress(hMod, "DllRegisterServer");
    pfnUnreg = (FN_DLLUNREGISTERSERVER)GetProcAddress(hMod, "DllUnregisterServer");
    pfnCanUnload = (FN_DLLCANUNLOADNOW)GetProcAddress(hMod, "DllCanUnloadNow");
    ok(pfnReg != NULL && pfnUnreg != NULL && pfnCanUnload != NULL, "Missing COM registration exports\n");

    if (pfnReg && pfnUnreg && TestRegistrationIsolation(pfnReg, pfnUnreg))
    {
        VerifyProdSnapshotUnchanged(&prodBefore, "after-reg-isolation");

        if (LOWORD(HandleToUlong(hklOrig)) != LIBERPY_LANGID)
        {
            HKL aHkl[64];
            int cHkl = GetKeyboardLayoutList(_countof(aHkl), aHkl);
            BOOL bAlreadyLoaded = FALSE;
            for (int i = 0; i < cHkl; ++i)
            {
                if (LOWORD(HandleToUlong(aHkl[i])) == LIBERPY_LANGID)
                {
                    hklZh = aHkl[i];
                    bAlreadyLoaded = TRUE;
                    break;
                }
            }
            if (!bAlreadyLoaded)
            {
                hklZh = LoadKeyboardLayoutW(L"00000804", KLF_NOTELLSHELL);
                bLoadedZh = (hklZh != NULL);
            }
            if (hklZh)
                ActivateKeyboardLayout(hklZh, 0);
        }

        RunTsfIntegration(pfnCanUnload);
        TestCandidateWindowClose();

        if (hklOrig)
            ActivateKeyboardLayout(hklOrig, 0);
        if (bLoadedZh && hklZh)
            UnloadKeyboardLayout(hklZh);

        ok_hr(pfnUnreg(), S_OK);
        ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szLiberPyClsidKey), "CLSID key remained at end of test\n");
        ok(!KeyExists(HKEY_LOCAL_MACHINE, s_szLiberPyTipKey), "TIP key remained at end of test\n");
    }

    VerifyProdSnapshotUnchanged(&prodBefore, "final");

    if (pfnCanUnload)
        ok_hr(pfnCanUnload(), S_OK);

    FreeLibrary(hMod);
    CoUninitialize();
}
