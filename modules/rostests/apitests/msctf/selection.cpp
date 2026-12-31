/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ITfContext::GetSelection and ITfInsertAtSelection
 * COPYRIGHT:   Copyright 2026 Chenghao Liu <linkmecry@gmail.com>
 *              Copyright 2026 LiberNT
 */

#include "precomp.h"

class CSelectionStore final : public CTestStore
{
public:
    explicit CSelectionStore(LPCWSTR pszText)
        : CTestStore(pszText)
        , m_hrGetSelection(S_OK)
        , m_cGetSelectionReturn(1)
        , m_cGetSelectionCalls(0)
        , m_lastUlIndex(0)
        , m_lastUlCount(0)
        , m_hrInsertAtSelection(S_OK)
        , m_cInsertAtSelectionCalls(0)
    {
        m_selSecond.acpStart = 4;
        m_selSecond.acpEnd = 5;
        m_selSecond.style.ase = TS_AE_END;
        m_selSecond.style.fInterimChar = FALSE;
    }

    STDMETHODIMP GetSelection(ULONG ulIndex, ULONG ulCount, TS_SELECTION_ACP *pSelection, ULONG *pcFetched) override
    {
        ++m_cGetSelectionCalls;
        m_lastUlIndex = ulIndex;
        m_lastUlCount = ulCount;

        if (FAILED(m_hrGetSelection))
        {
            if (pcFetched)
                *pcFetched = 0;
            return m_hrGetSelection;
        }

        if (ulCount == 0 || m_cGetSelectionReturn == 0)
        {
            *pcFetched = 0;
            return S_OK;
        }

        ULONG cOut = min(ulCount, m_cGetSelectionReturn);
        if (ulIndex == (ULONG)TF_DEFAULT_SELECTION || ulIndex == 0)
        {
            pSelection[0] = m_selection;
            if (cOut > 1)
                pSelection[1] = m_selSecond;
            *pcFetched = cOut;
            return S_OK;
        }

        if (ulIndex == 1 && m_cGetSelectionReturn > 1)
        {
            pSelection[0] = m_selSecond;
            *pcFetched = 1;
            return S_OK;
        }

        *pcFetched = 0;
        return S_OK;
    }

    STDMETHODIMP InsertTextAtSelection(DWORD dwFlags, const WCHAR *pchText, ULONG cch,
                                       LONG *pacpStart, LONG *pacpEnd, TS_TEXTCHANGE *pChange) override
    {
        ++m_cInsertAtSelectionCalls;
        if (FAILED(m_hrInsertAtSelection))
            return m_hrInsertAtSelection;
        return CTestStore::InsertTextAtSelection(dwFlags, pchText, cch, pacpStart, pacpEnd, pChange);
    }

    HRESULT m_hrGetSelection;
    ULONG m_cGetSelectionReturn;
    ULONG m_cGetSelectionCalls;
    ULONG m_lastUlIndex;
    ULONG m_lastUlCount;
    TS_SELECTION_ACP m_selSecond;
    HRESULT m_hrInsertAtSelection;
    ULONG m_cInsertAtSelectionCalls;
};

struct SELECTION_TEST
{
    ITfContext *pContext;
    CSelectionStore *pStore;
};

static void SelectionSession(TfEditCookie ec, void *pv)
{
    SELECTION_TEST *pTest = (SELECTION_TEST *)pv;
    ITfRange *const pSentinel = (ITfRange *)(ULONG_PTR)0x1234;
    TF_SELECTION sels[2];
    ULONG cFetched;
    LONG s, e;
    HRESULT hr;

    pTest->pStore->m_selection.acpStart = 1;
    pTest->pStore->m_selection.acpEnd = 3;

    /* 1. TF_DEFAULT_SELECTION with ulCount == 0 must not write past caller buffer */
    sels[0].range = pSentinel;
    sels[0].style.ase = TF_AE_START;
    sels[0].style.fInterimChar = TRUE;
    cFetched = 99;
    pTest->pStore->m_cGetSelectionCalls = 0;
    hr = pTest->pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 0, sels, &cFetched);
    ok_hr(hr, S_OK);
    ok_long(cFetched, 0);
    ok(sels[0].range == pSentinel, "GetSelection(DEFAULT, 0) clobbered pSelection[0].range (%p)\n", sels[0].range);

    /* 2. ulIndex == 0 with ulCount == 0 */
    sels[0].range = pSentinel;
    cFetched = 99;
    hr = pTest->pContext->GetSelection(ec, 0, 0, sels, &cFetched);
    ok_hr(hr, S_OK);
    ok_long(cFetched, 0);
    ok(sels[0].range == pSentinel, "GetSelection(0, 0) clobbered pSelection[0].range (%p)\n", sels[0].range);

    /* 3. Store returning S_OK with fetched == 0 must not fabricate a range */
    pTest->pStore->m_hrGetSelection = S_OK;
    pTest->pStore->m_cGetSelectionReturn = 0;
    sels[0].range = pSentinel;
    cFetched = 99;
    hr = pTest->pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, sels, &cFetched);
    ok_hr(hr, S_OK);
    ok_long(cFetched, 0);
    ok(sels[0].range == pSentinel, "GetSelection(fetched=0) wrote pSelection[0].range (%p)\n", sels[0].range);
    if (sels[0].range && sels[0].range != pSentinel)
        sels[0].range->Release();

    /* 4. Store returning TF_E_NOSELECTION propagates error with cFetched == 0 */
    pTest->pStore->m_hrGetSelection = TF_E_NOSELECTION;
    sels[0].range = pSentinel;
    cFetched = 99;
    hr = pTest->pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, sels, &cFetched);
    ok_hr(hr, TF_E_NOSELECTION);
    ok_long(cFetched, 0);

    /* 5. Store returning TS_E_NOLOCK maps to TF_E_NOLOCK with cFetched == 0 */
    pTest->pStore->m_hrGetSelection = TS_E_NOLOCK;
    sels[0].range = pSentinel;
    cFetched = 99;
    hr = pTest->pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, sels, &cFetched);
    ok_hr(hr, TF_E_NOLOCK);
    ok_long(cFetched, 0);

    /* 6. Multi-selection query passes ulCount to store and returns all fetched ranges */
    pTest->pStore->m_hrGetSelection = S_OK;
    pTest->pStore->m_cGetSelectionReturn = 2;
    pTest->pStore->m_cGetSelectionCalls = 0;
    ZeroMemory(sels, sizeof(sels));
    cFetched = 99;
    hr = pTest->pContext->GetSelection(ec, 0, 2, sels, &cFetched);
    ok_hr(hr, S_OK);
    ok_long(cFetched, 2);
    ok_long(pTest->pStore->m_cGetSelectionCalls, 1);
    ok_long(pTest->pStore->m_lastUlCount, 2);
    if (cFetched >= 1 && sels[0].range)
    {
        Range_GetExtent(ec, sels[0].range, &s, &e);
        ok(s == 1 && e == 3, "sel[0] is [%ld,%ld], expected [1,3]\n", s, e);
        sels[0].range->Release();
    }
    if (cFetched >= 2 && sels[1].range)
    {
        Range_GetExtent(ec, sels[1].range, &s, &e);
        ok(s == 4 && e == 5, "sel[1] is [%ld,%ld], expected [4,5]\n", s, e);
        sels[1].range->Release();
    }

    /* 7. Store returning fewer selections than requested leaves trailing slots untouched */
    pTest->pStore->m_cGetSelectionReturn = 1;
    sels[0].range = NULL;
    sels[1].range = pSentinel;
    cFetched = 99;
    hr = pTest->pContext->GetSelection(ec, 0, 2, sels, &cFetched);
    ok_hr(hr, S_OK);
    ok_long(cFetched, 1);
    ok(sels[1].range == pSentinel, "sel[1].range clobbered (%p)\n", sels[1].range);
    if (sels[0].range)
        sels[0].range->Release();

    /* 8. ITfInsertAtSelection::InsertTextAtSelection(TF_IAS_QUERYONLY) when store returns E_NOTIMPL */
    ITfInsertAtSelection *pInsert = NULL;
    hr = pTest->pContext->QueryInterface(IID_ITfInsertAtSelection, (void **)&pInsert);
    ok_hr(hr, S_OK);
    if (pInsert)
    {
        ITfRange *pRange = NULL;

        pTest->pStore->m_hrGetSelection = S_OK;
        pTest->pStore->m_cGetSelectionReturn = 1;
        pTest->pStore->m_hrInsertAtSelection = E_NOTIMPL;
        hr = pInsert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, NULL, 0, &pRange);
        ok_hr(hr, S_OK);
        ok(pRange != NULL, "Expected fallback range when store InsertTextAtSelection returns E_NOTIMPL\n");
        if (pRange)
        {
            Range_GetExtent(ec, pRange, &s, &e);
            ok(s == 1 && e == 3, "fallback range is [%ld,%ld], expected [1,3]\n", s, e);
            pRange->Release();
        }

        /* When store returns E_FAIL, InsertTextAtSelection fails cleanly */
        pRange = NULL;
        pTest->pStore->m_hrInsertAtSelection = E_FAIL;
        hr = pInsert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, NULL, 0, &pRange);
        ok_hr(hr, E_FAIL);
        ok(pRange == NULL, "pRange non-NULL on E_FAIL (%p)\n", pRange);

        pTest->pStore->m_hrInsertAtSelection = S_OK;
        pInsert->Release();
    }
}

START_TEST(selection)
{
    ITfThreadMgr *pThreadMgr = NULL;
    ITfDocumentMgr *pDocMgr = NULL;
    TfClientId tid = TF_CLIENTID_NULL;
    TfEditCookie ecTextStore = 0;
    SELECTION_TEST test;
    CTestEditSession *pSession;
    HRESULT hr, hrSession;

    CoInitialize(NULL);
    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER,
                          IID_ITfThreadMgr, (void **)&pThreadMgr);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !pThreadMgr)
    {
        CoUninitialize();
        return;
    }

    hr = pThreadMgr->Activate(&tid);
    ok_hr(hr, S_OK);
    hr = pThreadMgr->CreateDocumentMgr(&pDocMgr);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !pDocMgr)
    {
        pThreadMgr->Deactivate();
        pThreadMgr->Release();
        CoUninitialize();
        return;
    }

    ZeroMemory(&test, sizeof(test));
    test.pStore = new CSelectionStore(L"abcdef");
    hr = pDocMgr->CreateContext(tid, 0, static_cast<ITextStoreACP *>(test.pStore),
                                &test.pContext, &ecTextStore);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && test.pContext)
    {
        hr = pDocMgr->Push(test.pContext);
        ok_hr(hr, S_OK);
        pSession = new CTestEditSession(SelectionSession, &test);
        hrSession = E_FAIL;
        hr = test.pContext->RequestEditSession(tid, pSession, TF_ES_SYNC | TF_ES_READWRITE, &hrSession);
        ok_hr(hr, S_OK);
        ok_hr(hrSession, S_OK);
        ok_long(pSession->m_cCalls, 1);
        pSession->Release();
        pDocMgr->Pop(TF_POPF_ALL);
        test.pContext->Release();
    }

    test.pStore->Release();
    pDocMgr->Release();
    pThreadMgr->Deactivate();
    pThreadMgr->Release();
    CoUninitialize();
}
