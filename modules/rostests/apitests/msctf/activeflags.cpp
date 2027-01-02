/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the activation flags of a thread manager with and without a focused window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "testtip.h"

#define ACTIVATED 0x80000000
#define FLAGS_KEPT ~(TF_TMAE_NOACTIVATETIP | TF_TMAE_NOACTIVATEKEYBOARDLAYOUT)

static void Pump(void)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

static ITfThreadMgrEx *CreateManager(void)
{
    ITfThreadMgrEx *pMgr = NULL;
    ok_hr(CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgrEx, (void **)&pMgr), S_OK);
    return pMgr;
}

static HWND CreateFocusedWindow(void)
{
    HWND hwnd = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                                GetModuleHandleW(NULL), NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Pump();
    ok(GetFocus() == hwnd, "the window has no focus\n");
    return hwnd;
}

#define ok_flags(pMgr, dwExpected) ok_flags_(__LINE__, pMgr, dwExpected)
static void ok_flags_(int line, ITfThreadMgrEx *pMgr, DWORD dwExpected)
{
    DWORD dwFlags = 0xdeadbeef;
    HRESULT hr = pMgr->GetActiveFlags(&dwFlags);
    ok_(__FILE__, line)(hr == S_OK, "GetActiveFlags returned 0x%lx\n", hr);
    ok_(__FILE__, line)(dwFlags == dwExpected, "flags 0x%lx, expected 0x%lx\n", dwFlags, dwExpected);
}

static void TestWithoutWindow(void)
{
    static const DWORD s_flags[] = { 0, 1, 2, 4, 8, 0x10, 0x20, 0x40 };
    ITfThreadMgrEx *pMgr = CreateManager();
    TfClientId tid, tidNested;

    if (!pMgr)
        return;
    for (UINT i = 0; i < _countof(s_flags); i++)
    {
        winetest_push_context("flags 0x%lx", s_flags[i]);
        ok_flags(pMgr, 0);
        ok_hr(pMgr->ActivateEx(&tid, s_flags[i]), S_OK);
        ok_flags(pMgr, ACTIVATED | (s_flags[i] & ~TF_TMAE_NOACTIVATEKEYBOARDLAYOUT));
        ok_hr(pMgr->ActivateEx(&tidNested, 0), S_FALSE);
        ok(tidNested == tid, "client id 0x%lx, expected 0x%lx\n", tidNested, tid);
        ok_flags(pMgr, ACTIVATED | (s_flags[i] & FLAGS_KEPT));
        ok_hr(pMgr->Deactivate(), S_OK);
        ok_flags(pMgr, ACTIVATED | (s_flags[i] & FLAGS_KEPT));
        ok_hr(pMgr->Deactivate(), S_OK);
        ok_flags(pMgr, 0);
        ok_hr(pMgr->Deactivate(), E_UNEXPECTED);
        winetest_pop_context();
    }

    ok_hr(pMgr->ActivateEx(&tid, 0), S_OK);
    ok_hr(pMgr->ActivateEx(&tid, TF_TMAE_NOACTIVATETIP), S_FALSE);
    ok_flags(pMgr, ACTIVATED);
    ok_hr(pMgr->ActivateEx(&tid, TF_TMAE_NOACTIVATEKEYBOARDLAYOUT), S_FALSE);
    ok_flags(pMgr, ACTIVATED);
    ok_hr(pMgr->ActivateEx(&tid, TF_TMAE_UIELEMENTENABLEDONLY), S_FALSE);
    ok_flags(pMgr, ACTIVATED | TF_TMF_UIELEMENTENABLEDONLY);
    pMgr->Deactivate();
    pMgr->Deactivate();
    pMgr->Deactivate();
    ok_flags(pMgr, ACTIVATED | TF_TMF_UIELEMENTENABLEDONLY);
    pMgr->Deactivate();
    ok_flags(pMgr, 0);
    pMgr->Release();
}

static void TestActivateThenWindow(DWORD dwFlags)
{
    ITfThreadMgrEx *pMgr = CreateManager();
    TfClientId tid;
    ULONG cActivate = g_pTip->cActivate, cDeactivate = g_pTip->cDeactivate;

    if (!pMgr)
        return;
    winetest_push_context("activate 0x%lx, then window", dwFlags);
    ok_hr(pMgr->ActivateEx(&tid, dwFlags), S_OK);
    ok_flags(pMgr, ACTIVATED | dwFlags);
    ok_long(g_pTip->cActivate - cActivate, dwFlags ? 0 : 1);
    for (ULONG i = 1; i <= 2; i++)
    {
        HWND hwnd = CreateFocusedWindow();
        ok_flags(pMgr, ACTIVATED);
        ok_long(g_pTip->cActivate - cActivate, i);
        ok_long(g_pTip->cDeactivate - cDeactivate, i - 1);
        DestroyWindow(hwnd);
        Pump();
        ok_flags(pMgr, ACTIVATED | TF_TMF_NOACTIVATETIP);
        ok_long(g_pTip->cActivate - cActivate, i);
        ok_long(g_pTip->cDeactivate - cDeactivate, i);
    }
    ok_hr(pMgr->Deactivate(), S_OK);
    ok_flags(pMgr, 0);
    ok_long(g_pTip->cDeactivate - cDeactivate, 2);
    pMgr->Release();
    winetest_pop_context();
}

static void TestWindowThenActivate(void)
{
    ULONG cActivate = g_pTip->cActivate, cDeactivate = g_pTip->cDeactivate;
    HWND hwnd = CreateFocusedWindow();
    ITfThreadMgrEx *pMgr = CreateManager();
    TfClientId tid;

    if (!pMgr)
        return;
    ok_flags(pMgr, ACTIVATED);
    ok_long(g_pTip->cActivate - cActivate, 1);
    ok_hr(pMgr->ActivateEx(&tid, TF_TMAE_NOACTIVATETIP), S_FALSE);
    ok_flags(pMgr, ACTIVATED);
    ok_hr(pMgr->ActivateEx(&tid, TF_TMAE_UIELEMENTENABLEDONLY), S_FALSE);
    ok_flags(pMgr, ACTIVATED | TF_TMF_UIELEMENTENABLEDONLY);
    ok_long(g_pTip->cActivate - cActivate, 1);
    DestroyWindow(hwnd);
    Pump();
    ok_flags(pMgr, ACTIVATED | TF_TMF_NOACTIVATETIP | TF_TMF_UIELEMENTENABLEDONLY);
    ok_long(g_pTip->cDeactivate - cDeactivate, 1);
    pMgr->Deactivate();
    pMgr->Deactivate();
    ok_flags(pMgr, 0);
    pMgr->Release();
}

static DWORD WINAPI TestThread(LPVOID pv)
{
    CoInitialize(NULL);
    switch ((UINT_PTR)pv)
    {
        case 0:
            ActivateKeyboardLayout(LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL), 0);
            winetest_push_context("no text service");
            TestWithoutWindow();
            winetest_pop_context();
            break;
        case 1:
            winetest_push_context("text service");
            TestWithoutWindow();
            winetest_pop_context();
            break;
        case 2: TestActivateThenWindow(0); break;
        case 3: TestActivateThenWindow(TF_TMAE_NOACTIVATETIP); break;
        case 4: TestWindowThenActivate(); break;
    }
    CoUninitialize();
    return 0;
}

static void RunThread(UINT_PTR iTest)
{
    HANDLE hThread = CreateThread(NULL, 0, TestThread, (LPVOID)iTest, 0, NULL);
    ok(WaitForSingleObject(hThread, 30000) == WAIT_OBJECT_0, "test %u hangs\n", (UINT)iTest);
    CloseHandle(hThread);
}

static DWORD WINAPI IsSelectedThread(LPVOID pv)
{
    ITfInputProcessorProfileMgr *pProfileMgr = NULL;
    TF_INPUTPROCESSORPROFILE profile = { 0 };
    TfClientId tid;

    CoInitialize(NULL);
    ITfThreadMgrEx *pMgr = CreateManager();
    if (pMgr)
        pMgr->ActivateEx(&tid, 0);
    CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr,
                     (void **)&pProfileMgr);
    if (pProfileMgr)
    {
        pProfileMgr->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &profile);
        pProfileMgr->Release();
    }
    *(BOOL *)pv = !!IsEqualGUID(profile.clsid, CLSID_TestTip);
    if (pMgr)
    {
        pMgr->Deactivate();
        pMgr->Release();
    }
    CoUninitialize();
    return 0;
}

static BOOL IsSelected(void)
{
    BOOL fSelected = FALSE;
    HANDLE hThread = CreateThread(NULL, 0, IsSelectedThread, &fSelected, 0, NULL);
    WaitForSingleObject(hThread, 30000);
    CloseHandle(hThread);
    return fSelected;
}

static BOOL SelectTestTip(void)
{
    ITfThreadMgr *pMgr = NULL;
    ITfInputProcessorProfileMgr *pProfileMgr = NULL;
    TfClientId tid;

    CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pMgr);
    CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr,
                     (void **)&pProfileMgr);
    if (pMgr && pProfileMgr && SUCCEEDED(pMgr->Activate(&tid)))
    {
        TestTip_Activate();
        pProfileMgr->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, LOWORD(GetKeyboardLayout(0)), CLSID_TestTip,
                                     GUID_TestTipProfile, NULL,
                                     TF_IPPMF_FORSESSION | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
        for (UINT i = 0; i < 50 && !IsSelected(); i++)
        {
            Pump();
            MsgWaitForMultipleObjects(0, NULL, FALSE, 100, QS_ALLINPUT);
        }
        pMgr->Deactivate();
    }
    if (pProfileMgr)
        pProfileMgr->Release();
    if (pMgr)
        pMgr->Release();
    return IsSelected();
}

START_TEST(activeflags)
{
    CoInitialize(NULL);
    RunThread(0);
    if (TestTip_Register())
    {
        BOOL fSelected = SelectTestTip();
        ok(fSelected, "the test text service is not selected\n");
        for (UINT_PTR i = 1; fSelected && i < 5; i++)
            RunThread(i);
    }
    else
    {
        skip("Cannot register the test text service; run as administrator\n");
    }
    TestTip_Unregister();
    CoUninitialize();
}
