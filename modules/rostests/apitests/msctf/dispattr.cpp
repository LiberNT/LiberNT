/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Text services that ITfDisplayAttributeMgr asks for display attributes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <cguid.h>
#include "testtip.h"

static ITfCategoryMgr *s_pCategoryMgr;

static void
PumpMessages(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

#define check_get(guid, hr, fInfo, cGet, cEnum) check_get_(__LINE__, guid, hr, fInfo, cGet, cEnum)
static void
check_get_(int line, REFGUID guid, HRESULT hrExpected, BOOL fInfo, ULONG cGet, ULONG cEnum)
{
    ITfDisplayAttributeInfo *const pUnset = (ITfDisplayAttributeInfo *)(ULONG_PTR)1;
    ITfDisplayAttributeInfo *pInfo = pUnset;
    ITfDisplayAttributeMgr *pMgr = NULL;
    CLSID clsidOwner = GUID_TestDisplayAttribute;
    GUID guidInfo = GUID_NULL;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_TF_DisplayAttributeMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfDisplayAttributeMgr,
                          (void **)&pMgr);
    ok_(__FILE__, line)(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    g_pTip->cGetDisplayAttribute = g_pTip->cEnumDisplayAttributes = 0;
    hr = pMgr->GetDisplayAttributeInfo(guid, &pInfo, &clsidOwner);
    ok_(__FILE__, line)(hr == hrExpected, "GetDisplayAttributeInfo returned 0x%lx\n", hr);
    ok_(__FILE__, line)(pInfo != pUnset, "info not written\n");
    if (pInfo == pUnset)
        pInfo = NULL;
    ok_(__FILE__, line)((pInfo != NULL) == fInfo, "info %p\n", pInfo);
    ok_(__FILE__, line)(IsEqualCLSID(clsidOwner, fInfo ? CLSID_TestTip : CLSID_NULL), "wrong owner %08lx\n",
                        clsidOwner.Data1);
    ok_(__FILE__, line)(g_pTip->cGetDisplayAttribute == cGet, "asked %lu times for the attribute\n",
                        g_pTip->cGetDisplayAttribute);
    ok_(__FILE__, line)(g_pTip->cEnumDisplayAttributes == cEnum, "asked %lu times for all attributes\n",
                        g_pTip->cEnumDisplayAttributes);
    if (pInfo)
    {
        pInfo->GetGUID(&guidInfo);
        pInfo->Release();
        ok_(__FILE__, line)(IsEqualGUID(guidInfo, guid), "wrong attribute %08lx\n", guidInfo.Data1);
    }
    pMgr->Release();
}

static ULONG
CountEnumerated(REFGUID guid)
{
    IEnumTfDisplayAttributeInfo *pEnum = NULL;
    ITfDisplayAttributeMgr *pMgr = NULL;
    ITfDisplayAttributeInfo *pInfo;
    ULONG cFound = 0;
    GUID guidInfo;

    CoCreateInstance(CLSID_TF_DisplayAttributeMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfDisplayAttributeMgr,
                     (void **)&pMgr);
    if (!pMgr)
        return 0;
    ok_hr(pMgr->EnumDisplayAttributeInfo(&pEnum), S_OK);
    while (pEnum && pEnum->Next(1, &pInfo, NULL) == S_OK)
    {
        if (SUCCEEDED(pInfo->GetGUID(&guidInfo)) && IsEqualGUID(guidInfo, guid))
            ++cFound;
        pInfo->Release();
    }
    if (pEnum)
        pEnum->Release();
    pMgr->Release();
    return cFound;
}

static void
ClearText(TfEditCookie ec, void *pv)
{
    TSF_FIXTURE *pFixture = (TSF_FIXTURE *)pv;
    ITfRange *pRange = Range_New(pFixture, ec, 0, (LONG)wcslen(pFixture->pStore->Text()));

    ok_hr(pRange->SetText(ec, 0, L"", 0), S_OK);
    pRange->Release();
    pFixture->pStore->m_selection.acpStart = pFixture->pStore->m_selection.acpEnd = 0;
}

static void
CheckAttribute(TfEditCookie ec, void *pv)
{
    TSF_FIXTURE *pFixture = (TSF_FIXTURE *)pv;
    ITfProperty *pProperty = NULL;
    ITfRange *pRange = Range_New(pFixture, ec, 0, 3);
    TfGuidAtom atom = 0;
    VARIANT var;

    VariantInit(&var);
    ok_hr(s_pCategoryMgr->RegisterGUID(g_pTip->guidAttribute, &atom), S_OK);
    ok_hr(pFixture->pContext->GetProperty(GUID_PROP_ATTRIBUTE, &pProperty), S_OK);
    if (pProperty)
    {
        ok_hr(pProperty->GetValue(ec, pRange, &var), S_OK);
        ok(V_VT(&var) == VT_I4 && V_I4(&var) == (LONG)atom, "type %d value %ld\n", V_VT(&var), V_I4(&var));
        pProperty->Release();
    }
    pRange->Release();
}

static void
TestDocument(TSF_FIXTURE *pFixture)
{
    ITfDisplayAttributeMgr *pMgr = NULL;
    ITfDocumentMgr *pOther = NULL;
    ITfContext *pSecond = NULL;
    TfEditCookie ec;

    g_pTip->fSetAttribute = TRUE;
    g_pTip->guidAttribute = GUID_TestDisplayAttribute;
    g_pTip->guidAttribute.Data1 += 0x1000;
    g_pTip->guidAttribute2 = GUID_TestDisplayAttribute;
    g_pTip->guidAttribute2.Data1 += 0x1001;

    winetest_push_context("no composition");
    check_get(g_pTip->guidAttribute, E_FAIL, FALSE, 0, 0);
    winetest_pop_context();

    winetest_push_context("composition");
    ok_hr(g_pfnCompose(L"xyz", TESTTIP_START), S_OK);
    check_get(g_pTip->guidAttribute, S_OK, TRUE, 1, 0);
    check_get(g_pTip->guidAttribute2, E_INVALIDARG, FALSE, 1, 1);
    g_pTip->fRefuseGet = TRUE;
    check_get(g_pTip->guidAttribute, S_OK, TRUE, 1, 1);
    check_get(g_pTip->guidAttribute2, E_NOTIMPL, FALSE, 1, 1);
    g_pTip->fRefuseGet = FALSE;
    winetest_pop_context();

    winetest_push_context("ended composition");
    ok_hr(g_pfnCompose(NULL, TESTTIP_END), S_OK);
    Fixture_RunSync(pFixture, CheckAttribute, pFixture, TF_ES_SYNC | TF_ES_READ);
    check_get(g_pTip->guidAttribute, E_FAIL, FALSE, 0, 0);
    Fixture_RunSync(pFixture, ClearText, pFixture, TF_ES_SYNC | TF_ES_READWRITE);
    winetest_pop_context();

    winetest_push_context("composition without attribute");
    g_pTip->fSetAttribute = FALSE;
    ok_hr(g_pfnCompose(L"xyz", TESTTIP_START), S_OK);
    check_get(GUID_TestDisplayAttribute, S_OK, TRUE, 1, 0);
    winetest_pop_context();

    winetest_push_context("second context");
    ok_hr(pFixture->pDocMgr->CreateContext(pFixture->tid, 0, NULL, &pSecond, &ec), S_OK);
    ok_hr(pFixture->pDocMgr->Push(pSecond), S_OK);
    check_get(GUID_TestDisplayAttribute, E_FAIL, FALSE, 0, 0);
    ok_hr(pFixture->pDocMgr->Pop(0), S_OK);
    pSecond->Release();
    check_get(GUID_TestDisplayAttribute, S_OK, TRUE, 1, 0);
    winetest_pop_context();

    ok_hr(CoCreateInstance(CLSID_TF_DisplayAttributeMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfDisplayAttributeMgr,
                           (void **)&pMgr), S_OK);
    ok_hr(pMgr->GetDisplayAttributeInfo(GUID_TestDisplayAttribute, NULL, NULL), E_INVALIDARG);
    pMgr->Release();

    winetest_push_context("other document");
    ok_hr(pFixture->pThreadMgr->CreateDocumentMgr(&pOther), S_OK);
    ok_hr(pFixture->pThreadMgr->SetFocus(pOther), S_OK);
    check_get(GUID_TestDisplayAttribute, E_FAIL, FALSE, 0, 0);
    ok_hr(pFixture->pThreadMgr->SetFocus(NULL), S_OK);
    check_get(GUID_TestDisplayAttribute, E_FAIL, FALSE, 0, 0);
    pOther->Release();
    winetest_pop_context();

    ok_long(g_pTip->cCreate, 1);
}

START_TEST(dispattr)
{
    ITfDocumentMgr *pPrevious = NULL;
    TSF_FIXTURE fixture;
    HWND hwnd;

    CoInitialize(NULL);
    if (!TestTip_Register())
    {
        skip("Cannot register the test text service; run as administrator\n");
        TestTip_Unregister();
        CoUninitialize();
        return;
    }
    ok_hr(CoCreateInstance(CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                           (void **)&s_pCategoryMgr), S_OK);
    hwnd = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    PumpMessages();
    if (Fixture_Init(&fixture, L"abc"))
    {
        ok_hr(fixture.pThreadMgr->AssociateFocus(hwnd, fixture.pDocMgr, &pPrevious), S_OK);
        if (pPrevious)
            pPrevious->Release();
        ok_hr(fixture.pThreadMgr->SetFocus(fixture.pDocMgr), S_OK);
        TestTip_Activate();
        PumpMessages();
        ok(g_pTip->tid != 0, "the test text service is not active\n");
        if (g_pTip->tid)
            TestDocument(&fixture);
    }
    Fixture_Done(&fixture);
    DestroyWindow(hwnd);

    ok_hr(s_pCategoryMgr->RegisterCategory(CLSID_TestTip, GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER, CLSID_TestTip), S_OK);
    ok_long(CountEnumerated(GUID_TestDisplayAttribute), 1);
    check_get(GUID_TestDisplayAttribute, E_FAIL, FALSE, 0, 0);
    s_pCategoryMgr->UnregisterCategory(CLSID_TestTip, GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER, CLSID_TestTip);
    s_pCategoryMgr->Release();
    TestTip_Unregister();
    CoUninitialize();
}
