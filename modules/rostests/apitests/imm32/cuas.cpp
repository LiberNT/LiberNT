/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for text service compositions reaching IMM applications
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <ole2.h>
#include <msctf.h>
#include <imm.h>
#include <strsafe.h>
#include <apitest.h>
#include "../msctf/testtip.h"

static char s_szMessages[1024];
static WCHAR s_szComp[64], s_szResult[64];

static void AddMessage(const char *psz)
{
    if (s_szMessages[0])
        StringCchCatA(s_szMessages, _countof(s_szMessages), ",");
    StringCchCatA(s_szMessages, _countof(s_szMessages), psz);
}

static void ReadCompositionString(HWND hwnd, DWORD dwIndex, LPWSTR psz, SIZE_T cch)
{
    HIMC hIMC = ImmGetContext(hwnd);
    LONG cb;
    ZeroMemory(psz, cch * sizeof(WCHAR));
    if (!hIMC)
        return;
    cb = ImmGetCompositionStringW(hIMC, dwIndex, psz, (DWORD)((cch - 1) * sizeof(WCHAR)));
    if (cb < 0)
        psz[0] = UNICODE_NULL;
    ImmReleaseContext(hwnd, hIMC);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    char sz[64];
    switch (uMsg)
    {
        case WM_IME_STARTCOMPOSITION:
            AddMessage("start");
            return 0;
        case WM_IME_ENDCOMPOSITION:
            AddMessage("end");
            return 0;
        case WM_IME_COMPOSITION:
            StringCchPrintfA(sz, _countof(sz), "comp(%s%s)", (lParam & GCS_COMPSTR) ? "C" : "",
                             (lParam & GCS_RESULTSTR) ? "R" : "");
            AddMessage(sz);
            if (lParam & GCS_COMPSTR)
                ReadCompositionString(hwnd, GCS_COMPSTR, s_szComp, _countof(s_szComp));
            if (lParam & GCS_RESULTSTR)
                ReadCompositionString(hwnd, GCS_RESULTSTR, s_szResult, _countof(s_szResult));
            return 0;
        case WM_IME_CHAR:
            return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

#define check_details(hwnd, attr, clause, cursor) check_details_(__LINE__, hwnd, attr, clause, cursor)
static void check_details_(int line, HWND hwnd, const char *pszAttr, const char *pszClause, LONG lCursorExpected)
{
    HIMC hIMC = ImmGetContext(hwnd);
    BYTE attr[64];
    DWORD clause[16];
    LONG cbAttr, cbClause, lCursor, i;
    char szAttr[256] = "", szClause[256] = "";

    cbAttr = ImmGetCompositionStringW(hIMC, GCS_COMPATTR, attr, sizeof(attr));
    cbClause = ImmGetCompositionStringW(hIMC, GCS_COMPCLAUSE, clause, sizeof(clause));
    lCursor = ImmGetCompositionStringW(hIMC, GCS_CURSORPOS, NULL, 0);
    for (i = 0; i < cbAttr && i < (LONG)sizeof(attr); i++)
    {
        char t[8];
        StringCchPrintfA(t, _countof(t), "%s%u", i ? "," : "", attr[i]);
        StringCchCatA(szAttr, _countof(szAttr), t);
    }
    for (i = 0; i < cbClause / (LONG)sizeof(DWORD) && i < (LONG)_countof(clause); i++)
    {
        char t[16];
        StringCchPrintfA(t, _countof(t), "%s%lu", i ? "," : "", clause[i]);
        StringCchCatA(szClause, _countof(szClause), t);
    }
    ok_(__FILE__, line)(!strcmp(szAttr, pszAttr), "GCS_COMPATTR is \"%s\", expected \"%s\"\n", szAttr, pszAttr);
    ok_(__FILE__, line)(!strcmp(szClause, pszClause), "GCS_COMPCLAUSE is \"%s\", expected \"%s\"\n", szClause, pszClause);
    ok_(__FILE__, line)(lCursor == lCursorExpected, "GCS_CURSORPOS is %ld, expected %ld\n", lCursor, lCursorExpected);
    ImmReleaseContext(hwnd, hIMC);
}

static void Pump(void)
{
    MSG msg;
    for (int i = 0; i < 10; i++)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(30);
    }
}

static void Reset(void)
{
    s_szMessages[0] = 0;
    s_szComp[0] = s_szResult[0] = UNICODE_NULL;
}

#define check_wstr(actual, expected) check_wstr_(__LINE__, actual, expected)
static void check_wstr_(int line, LPCWSTR pszActual, LPCWSTR pszExpected)
{
    char sz[256] = "";
    for (LPCWSTR p = pszActual; *p && strlen(sz) < 240; ++p)
        StringCchPrintfA(sz + strlen(sz), _countof(sz) - strlen(sz), "%04x ", *p);
    ok_(__FILE__, line)(!wcscmp(pszActual, pszExpected), "string is [%s]\n", sz);
}

#define check_messages(expected) check_messages_(__LINE__, expected)
static void check_messages_(int line, const char *pszExpected)
{
    ok_(__FILE__, line)(!strcmp(s_szMessages, pszExpected), "messages \"%s\", expected \"%s\"\n", s_szMessages, pszExpected);
}

static DWORD WINAPI SecondThread(LPVOID pParam)
{
    ITfThreadMgr *pThreadMgr = NULL;
    ITfDocumentMgr *pFocus = NULL;
    HWND hwnd;

    CoInitialize(NULL);
    hwnd = CreateWindowW(L"MsctfCuasTest", L"cuas", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 100, NULL, NULL,
                         GetModuleHandleW(NULL), NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Pump();

    ok_hr(CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pThreadMgr), S_OK);
    if (pThreadMgr)
    {
        ok_hr(pThreadMgr->GetFocus(&pFocus), S_OK);
        ok(pFocus != NULL, "no focused document manager\n");
        if (pFocus)
            pFocus->Release();
        pThreadMgr->Release();
    }

    DestroyWindow(hwnd);
    CoUninitialize();
    return 0;
}

struct OTHER_WINDOW
{
    HANDLE hShown;
    HANDLE hBack;
};

static DWORD WINAPI OtherWindowThread(LPVOID pParam)
{
    OTHER_WINDOW *pOther = (OTHER_WINDOW *)pParam;
    HWND hwnd;

    hwnd = CreateWindowW(L"MsctfCuasTest", L"other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 400, 0, 300, 100, NULL, NULL,
                         GetModuleHandleW(NULL), NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Pump();
    SetEvent(pOther->hShown);
    WaitForSingleObject(pOther->hBack, 30000);
    DestroyWindow(hwnd);
    return 0;
}

static DWORD WINAPI AppFirstThread(LPVOID pParam)
{
    ITfThreadMgrEx *pThreadMgr = NULL;
    ITfDocumentMgr *pFocus = NULL;
    TfClientId tid = 0;
    DWORD dwFlags = 0xdead;
    HWND hwnd;

    CoInitialize(NULL);
    ok_hr(CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgrEx,
                           (void **)&pThreadMgr), S_OK);
    if (!pThreadMgr)
    {
        CoUninitialize();
        return 0;
    }
    ok_hr(pThreadMgr->ActivateEx(&tid, 0), S_OK);

    hwnd = CreateWindowW(L"MsctfCuasTest", L"cuas", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 100, NULL, NULL,
                         GetModuleHandleW(NULL), NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Pump();

    ok_hr(pThreadMgr->GetFocus(&pFocus), S_OK);
    ok(pFocus != NULL, "no focused document manager after the application activated first\n");
    if (pFocus)
        pFocus->Release();

    DestroyWindow(hwnd);
    Pump();
    ok_hr(pThreadMgr->Deactivate(), S_OK);
    pThreadMgr->GetActiveFlags(&dwFlags);
    ok(dwFlags == 0, "thread manager flags 0x%lx after the application deactivated\n", dwFlags);
    pThreadMgr->Release();
    CoUninitialize();
    return 0;
}

static DWORD WINAPI SelectLayoutThread(LPVOID pParam)
{
    HWND hwnd = CreateWindowW(L"STATIC", L"cuas layout", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 100, NULL, NULL,
                              NULL, NULL);

    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Pump();
    ActivateKeyboardLayout(static_cast<HKL>(pParam), 0);
    Pump();
    DestroyWindow(hwnd);
    return 0;
}

static void SelectLayout(HKL hkl)
{
    HANDLE hThread = CreateThread(NULL, 0, SelectLayoutThread, hkl, 0, NULL);

    ok(hThread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (hThread)
    {
        WaitForSingleObject(hThread, INFINITE);
        CloseHandle(hThread);
    }
}

START_TEST(cuas)
{
    WNDCLASSW wc = { 0 };
    ITfThreadMgr *pThreadMgr = NULL;
    TfClientId tid;
    HWND hwnd;
    HIMC hIMC;
    WCHAR sz[64];
    HANDLE hThread;
    HRESULT hr;
    HKL hklPrevious = GetKeyboardLayout(0);
    HKL hklJapanese = LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL);

    SelectLayout(hklJapanese);
    CoInitialize(NULL);
    if (!TestTip_Register(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT)))
    {
        skip("Cannot register the test text service; run as administrator\n");
        TestTip_Unregister();
        CoUninitialize();
        SelectLayout(hklPrevious);
        return;
    }

    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"MsctfCuasTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(L"MsctfCuasTest", L"cuas", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 100, NULL, NULL,
                         wc.hInstance, NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Pump();
    ActivateKeyboardLayout(hklJapanese, 0);
    Pump();

    CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pThreadMgr);
    if (pThreadMgr)
        pThreadMgr->Activate(&tid);
    TestTip_Activate();
    if (pThreadMgr)
    {
        ITfKeystrokeMgr *pKeystrokeMgr = NULL;
        BOOL fEaten;
        pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeystrokeMgr);
        if (pKeystrokeMgr)
        {
            pKeystrokeMgr->TestKeyDown(VK_F24, 1, &fEaten);
            pKeystrokeMgr->Release();
        }
    }
    Pump();
    if (!g_pTip->tid || !g_pfnCompose)
    {
        skip("The test text service did not activate\n");
        goto done;
    }

    Reset();
    hr = g_pfnCompose(L"\x3042\x3044", TESTTIP_START);
    Pump();
    ok_hr(hr, S_OK);
    check_messages("start,comp(C)");
    check_wstr(s_szComp, L"\x3042\x3044");
    hIMC = ImmGetContext(hwnd);
    ok(hIMC != NULL, "no input context\n");
    ReadCompositionString(hwnd, GCS_COMPSTR, sz, _countof(sz));
    check_wstr(sz, L"\x3042\x3044");
    check_details(hwnd, "0,0", "0,2", 2);

    Reset();
    hr = g_pfnCompose(L"\x3042\x3044\x3046", TESTTIP_UPDATE);
    Pump();
    ok_hr(hr, S_OK);
    check_messages("comp(C)");
    check_wstr(s_szComp, L"\x3042\x3044\x3046");
    check_details(hwnd, "0,0,0", "0,3", 3);

    Reset();
    hr = g_pfnCompose(NULL, TESTTIP_END);
    Pump();
    ok_hr(hr, S_OK);
    check_messages("comp(R),end");
    check_wstr(s_szResult, L"\x3042\x3044\x3046");

    Reset();
    g_pfnCompose(L"\x304b\x304d", TESTTIP_START);
    Pump();
    Reset();
    g_pTip->cTerminated = 0;
    ok_int(ImmNotifyIME(hIMC, NI_COMPOSITIONSTR, CPS_COMPLETE, 0), TRUE);
    Pump();
    check_messages("comp(R),end");
    check_wstr(s_szResult, L"\x304b\x304d");
    ok_long(g_pTip->cTerminated, 1);

    Reset();
    g_pfnCompose(L"\x3055\x3057", TESTTIP_START);
    Pump();
    Reset();
    g_pTip->cTerminated = 0;
    ok_int(ImmNotifyIME(hIMC, NI_COMPOSITIONSTR, CPS_CANCEL, 0), TRUE);
    Pump();
    check_messages("end");
    check_wstr(s_szResult, L"");
    ReadCompositionString(hwnd, GCS_COMPSTR, sz, _countof(sz));
    check_wstr(sz, L"");
    ok_long(g_pTip->cTerminated, 1);

    Reset();
    ok_int(ImmNotifyIME(hIMC, NI_COMPOSITIONSTR, CPS_COMPLETE, 0), TRUE);
    Pump();
    check_messages("");

    Reset();
    g_pfnCompose(L"\x305f\x3061", TESTTIP_START);
    Pump();
    Reset();
    g_pTip->cTerminated = 0;
    g_pTip->fCancelInSession = 2;
    hr = g_pfnCompose(NULL, TESTTIP_CANCEL);
    Pump();
    ok_hr(hr, S_OK);
    ok_int(g_pTip->fCancelInSession, TRUE);
    ok_long(g_pTip->cTerminated, 0);
    check_messages("");
    Reset();
    hr = g_pfnCompose(NULL, TESTTIP_END);
    Pump();
    ok_hr(hr, S_OK);
    check_messages("comp(R),end");
    check_wstr(s_szResult, L"\x305f\x3061");
    ImmReleaseContext(hwnd, hIMC);

    {
        HWND hwnd2 = CreateWindowW(L"MsctfCuasTest", L"same", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 200, 300, 100,
                                   NULL, NULL, GetModuleHandleW(NULL), NULL);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        Pump();
        Reset();
        ok_hr(g_pfnCompose(L"\x306c\x306d", TESTTIP_START), S_OK);
        Pump();
        check_messages("start,comp(C)");
        Reset();
        g_pTip->cTerminated = 0;
        SetFocus(hwnd2);
        Pump();
        check_messages("comp(R),end");
        check_wstr(s_szResult, L"\x306c\x306d");
        ReadCompositionString(hwnd, GCS_COMPSTR, sz, _countof(sz));
        check_wstr(sz, L"");
        ok_long(g_pTip->cTerminated, 1);
        Reset();
        SetFocus(hwnd);
        Pump();
        check_messages("");
        DestroyWindow(hwnd2);
        Pump();
    }

    {
        OTHER_WINDOW other;
        HANDLE hOther;

        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        Pump();
        Reset();
        ok_hr(g_pfnCompose(L"\x306a\x306b", TESTTIP_START), S_OK);
        Pump();
        check_messages("start,comp(C)");
        Reset();
        g_pTip->cTerminated = 0;
        other.hShown = CreateEventW(NULL, TRUE, FALSE, NULL);
        other.hBack = CreateEventW(NULL, TRUE, FALSE, NULL);
        hOther = CreateThread(NULL, 0, OtherWindowThread, &other, 0, NULL);
        ok(hOther != NULL, "CreateThread failed, error %lu\n", GetLastError());
        ok_long(WaitForSingleObject(other.hShown, 30000), WAIT_OBJECT_0);
        Pump();
        check_messages("comp(R),end");
        check_wstr(s_szResult, L"\x306a\x306b");
        ReadCompositionString(hwnd, GCS_COMPSTR, sz, _countof(sz));
        check_wstr(sz, L"");
        ok_long(g_pTip->cTerminated, 1);
        Reset();
        SetEvent(other.hBack);
        ok_long(WaitForSingleObject(hOther, 30000), WAIT_OBJECT_0);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        Pump();
        check_messages("");
        CloseHandle(hOther);
        CloseHandle(other.hShown);
        CloseHandle(other.hBack);
    }

    ok(GetKeyboardLayout(0) == (HKL)(ULONG_PTR)0x04110411, "layout %p\n", GetKeyboardLayout(0));
    ok_long(ImmGetProperty(GetKeyboardLayout(0), IGP_PROPERTY), 0x001D000A);

    hThread = CreateThread(NULL, 0, SecondThread, NULL, 0, NULL);
    ok(hThread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (hThread)
    {
        ok_long(WaitForSingleObject(hThread, 30000), WAIT_OBJECT_0);
        CloseHandle(hThread);
    }

    hThread = CreateThread(NULL, 0, AppFirstThread, NULL, 0, NULL);
    ok(hThread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (hThread)
    {
        ok_long(WaitForSingleObject(hThread, 30000), WAIT_OBJECT_0);
        CloseHandle(hThread);
    }

done:
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    ActivateKeyboardLayout(hklPrevious, 0);
    Pump();
    DestroyWindow(hwnd);
    TestTip_Deactivate();
    if (pThreadMgr)
    {
        pThreadMgr->Deactivate();
        pThreadMgr->Release();
    }
    TestTip_Unregister();
    CoUninitialize();
}
