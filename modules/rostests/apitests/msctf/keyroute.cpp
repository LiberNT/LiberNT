/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for keystrokes reaching a text service in a TSF-aware thread
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include "testtip.h"

static LONG s_cWndKeyDown, s_cWndChar, s_cWndSysKeyDown, s_cWndSysChar;

class CRealKeySink : public ITfKeyEventSink
{
public:
    CRealKeySink() : m_vkEat(0), m_vkBarrier(0), m_hBarrier(CreateEventW(NULL, TRUE, FALSE, NULL)) { Reset(); }
    ~CRealKeySink() { CloseHandle(m_hBarrier); }
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfKeyEventSink))
        {
            *ppv = static_cast<ITfKeyEventSink *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP OnSetFocus(BOOL fForeground) override { return S_OK; }
    STDMETHODIMP OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override
    {
        return Count(&m_cTestKeyDown, pic, wParam, pfEaten);
    }
    STDMETHODIMP OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override
    {
        return Count(&m_cTestKeyUp, pic, wParam, pfEaten);
    }
    STDMETHODIMP OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override
    {
        m_vkLastDown = wParam;
        return Count(&m_cKeyDown, pic, wParam, pfEaten);
    }
    STDMETHODIMP OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override
    {
        m_vkLastUp = wParam;
        if (wParam == m_vkBarrier)
            SetEvent(m_hBarrier);
        return Count(&m_cKeyUp, pic, wParam, pfEaten);
    }
    STDMETHODIMP OnPreservedKey(ITfContext *pic, REFGUID rguid, BOOL *pfEaten) override
    {
        ++m_cPreserved;
        *pfEaten = m_fEatPreserved;
        return S_OK;
    }
    void Reset()
    {
        m_cTestKeyDown = m_cTestKeyUp = m_cKeyDown = m_cKeyUp = m_cNoContext = m_cPreserved = 0;
        m_vkLastDown = m_vkLastUp = 0;
        s_cWndKeyDown = s_cWndChar = s_cWndSysKeyDown = s_cWndSysChar = 0;
    }

    WPARAM m_vkEat, m_vkBarrier, m_vkLastDown, m_vkLastUp;
    HANDLE m_hBarrier;
    BOOL m_fEatPreserved = TRUE;
    LONG m_cTestKeyDown, m_cTestKeyUp, m_cKeyDown, m_cKeyUp, m_cNoContext, m_cPreserved;

private:
    HRESULT Count(LONG *pc, ITfContext *pic, WPARAM wParam, BOOL *pfEaten)
    {
        ++*pc;
        if (!pic)
            ++m_cNoContext;
        *pfEaten = (wParam == m_vkEat);
        return S_OK;
    }
};

class CFocusSink : public ITfThreadFocusSink
{
public:
    CFocusSink() : m_hFocus(CreateEventW(NULL, TRUE, FALSE, NULL)) { }
    ~CFocusSink() { CloseHandle(m_hFocus); }
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfThreadFocusSink))
        {
            *ppv = static_cast<ITfThreadFocusSink *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP OnSetThreadFocus() override
    {
        SetEvent(m_hFocus);
        return S_OK;
    }
    STDMETHODIMP OnKillThreadFocus() override
    {
        ResetEvent(m_hFocus);
        return S_OK;
    }

    HANDLE m_hFocus;
};

static LRESULT CALLBACK RealKeyWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_KEYDOWN)
        ++s_cWndKeyDown;
    else if (uMsg == WM_CHAR)
        ++s_cWndChar;
    else if (uMsg == WM_SYSKEYDOWN)
        ++s_cWndSysKeyDown;
    else if (uMsg == WM_SYSCHAR)
        ++s_cWndSysChar;
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static void PumpFor(DWORD dwMs)
{
    DWORD dwEnd = GetTickCount() + dwMs;
    MSG msg;
    while ((LONG)(dwEnd - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

static BOOL PumpUntilSignaled(HANDLE hEvent)
{
    DWORD dwStart = GetTickCount(), dwElapsed;
    MSG msg;
    while ((dwElapsed = GetTickCount() - dwStart) < 10000)
    {
        if (MsgWaitForMultipleObjects(1, &hEvent, FALSE, 10000 - dwElapsed, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            break;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return WaitForSingleObject(hEvent, 0) == WAIT_OBJECT_0;
}

static BOOL HasInput(HWND hwnd)
{
    return GetForegroundWindow() == hwnd && GetFocus() == hwnd;
}

static BOOL ClickWindow(HWND hwnd)
{
    RECT rc;
    POINT ptOld, ptCenter, ptNow;
    INPUT input[2];
    if (!GetCursorPos(&ptOld) || !GetWindowRect(hwnd, &rc))
        return FALSE;
    ptCenter.x = (rc.left + rc.right) / 2;
    ptCenter.y = (rc.top + rc.bottom) / 2;
    if (!SetCursorPos(ptCenter.x, ptCenter.y))
        return FALSE;
    UINT cSent = 0;
    if (GetCursorPos(&ptNow) && ptNow.x == ptCenter.x && ptNow.y == ptCenter.y && WindowFromPoint(ptCenter) == hwnd)
    {
        ZeroMemory(input, sizeof(input));
        input[0].type = input[1].type = INPUT_MOUSE;
        input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        cSent = SendInput(2, input, sizeof(INPUT));
        if (cSent == 1)
            SendInput(1, &input[1], sizeof(INPUT));
    }
    SetCursorPos(ptOld.x, ptOld.y);
    return cSent == 2;
}

static BOOL BringToFront(ITfThreadMgr *pThreadMgr, HWND hwnd)
{
    CFocusSink focus;
    ITfSource *pSource = NULL;
    DWORD dwCookie = TF_INVALID_COOKIE;
    BOOL fFocus = FALSE;
    HRESULT hr = pThreadMgr->QueryInterface(IID_ITfSource, (void **)&pSource);
    if (SUCCEEDED(hr))
        hr = pSource->AdviseSink(IID_ITfThreadFocusSink, static_cast<ITfThreadFocusSink *>(&focus), &dwCookie);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        if (!HasInput(hwnd))
            fFocus = ClickWindow(hwnd) && PumpUntilSignaled(focus.m_hFocus);
        else
            pThreadMgr->IsThreadFocus(&fFocus);
        pSource->UnadviseSink(dwCookie);
    }
    if (pSource)
        pSource->Release();
    return fFocus && HasInput(hwnd);
}

static void SendRealKey(WORD vk)
{
    INPUT input[2];
    ZeroMemory(input, sizeof(input));
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = vk;
    input[0].ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    input[1] = input[0];
    input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, input, sizeof(INPUT));
}

static BOOL PassBarrierKey(CRealKeySink *pSink)
{
    pSink->m_vkBarrier = 'Z';
    SendRealKey('Z');
    BOOL fPassed = PumpUntilSignaled(pSink->m_hBarrier);
    pSink->m_vkBarrier = 0;
    return fPassed;
}

static void CheckRealKey(CRealKeySink *pSink, WORD vk, BOOL fEaten)
{
    pSink->Reset();
    SendRealKey(vk);
    PumpFor(300);
    winetest_push_context("key %c", vk);
    ok_long(pSink->m_cTestKeyDown, 0);
    ok_long(pSink->m_cKeyDown, 1);
    ok_long(pSink->m_cTestKeyUp, 0);
    ok_long(pSink->m_cKeyUp, 1);
    ok_long(pSink->m_cNoContext, 0);
    ok_long(s_cWndKeyDown, fEaten ? 0 : 1);
    ok_long(s_cWndChar, fEaten ? 0 : 1);
    winetest_pop_context();
}

static void SendRealChord(WORD vkMod, WORD vk)
{
    INPUT input[4];
    ZeroMemory(input, sizeof(input));
    for (int i = 0; i < 4; i++)
        input[i].type = INPUT_KEYBOARD;
    input[0].ki.wVk = vkMod;
    input[0].ki.wScan = (WORD)MapVirtualKeyW(vkMod, MAPVK_VK_TO_VSC);
    input[1].ki.wVk = vk;
    input[1].ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    input[2] = input[1];
    input[2].ki.dwFlags = KEYEVENTF_KEYUP;
    input[3] = input[0];
    input[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, input, sizeof(INPUT));
    PumpFor(300);
}

static void CheckPreservedKey(ITfKeystrokeMgr *pKeyMgr, CRealKeySink *pSink, WORD vkMod, UINT uModifiers, BOOL fEat)
{
    static const GUID GUID_Preserved = {0x6b3a3f90, 0x51d2, 0x4c1e, {0x9a, 0x37, 0x1f, 0x52, 0x8c, 0x0e, 0x4d, 0x71}};
    TF_PRESERVEDKEY key = { 'K', uModifiers };
    BOOL fAlt = (vkMod == VK_MENU);

    winetest_push_context("modifiers %x, eaten %d", uModifiers, fEat);
    ok_hr(pKeyMgr->PreserveKey(g_pTip->tid, GUID_Preserved, &key, L"key", 3), S_OK);
    pSink->Reset();
    pSink->m_fEatPreserved = fEat;
    SendRealChord(vkMod, 'K');
    ok_long(pSink->m_cPreserved, 1);
    ok_long(pSink->m_cTestKeyDown, 0);
    ok_long(pSink->m_cKeyDown, fAlt ? 0 : 1);
    ok_long(pSink->m_cTestKeyUp, 0);
    ok_long(pSink->m_cKeyUp, fAlt ? 1 : 2);
    ok_long((LONG)pSink->m_vkLastUp, vkMod);
    ok_long(s_cWndKeyDown, fAlt ? 0 : 1);
    ok_long(s_cWndChar, 0);
    ok_long(s_cWndSysKeyDown, fAlt ? 1 : 0);
    ok_long(s_cWndSysChar, 0);
    ok_hr(pKeyMgr->UnpreserveKey(GUID_Preserved, &key), S_OK);
    winetest_pop_context();
}

static void CheckDirectKey(ITfKeystrokeMgr *pKeyMgr, CRealKeySink *pSink, WORD vk, BOOL fAlt, BOOL fEat)
{
    LPARAM lParam = 1 | (MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16) | (fAlt ? KF_ALTDOWN << 16 : 0);
    BOOL fEaten;

    winetest_push_context("direct key %c, Alt %d", vk, fAlt);
    pSink->Reset();
    fEaten = !fEat;
    ok_hr(pKeyMgr->TestKeyDown(vk, lParam, &fEaten), S_OK);
    ok_long(fEaten, fEat);
    fEaten = !fEat;
    ok_hr(pKeyMgr->KeyDown(vk, lParam, &fEaten), S_OK);
    ok_long(fEaten, fEat);
    fEaten = !fEat;
    ok_hr(pKeyMgr->TestKeyUp(vk, lParam | 0xC0000000, &fEaten), S_OK);
    ok_long(fEaten, fEat);
    fEaten = !fEat;
    ok_hr(pKeyMgr->KeyUp(vk, lParam | 0xC0000000, &fEaten), S_OK);
    ok_long(fEaten, fEat);
    ok_long(pSink->m_cTestKeyDown, 1);
    ok_long(pSink->m_cKeyDown, 1);
    ok_long(pSink->m_cTestKeyUp, 1);
    ok_long(pSink->m_cKeyUp, 1);
    winetest_pop_context();
}

static void CheckAltKey(CRealKeySink *pSink)
{
    pSink->Reset();
    SendRealChord(VK_MENU, 'J');
    ok_long(pSink->m_cKeyDown, 0);
    ok_long(pSink->m_cKeyUp, 1);
    ok_long((LONG)pSink->m_vkLastUp, VK_MENU);
    ok_long(s_cWndSysKeyDown, 2);
    ok_long(s_cWndSysChar, 1);
}

struct USED_LAYOUT
{
    HKL hkl;
    HKL hklOld;
    HKL ahklBefore[64];
    int cBefore;
};

static BOOL ListLayouts(USED_LAYOUT *pUsed)
{
    pUsed->cBefore = GetKeyboardLayoutList(_countof(pUsed->ahklBefore), pUsed->ahklBefore);
    return pUsed->cBefore > 0 && pUsed->cBefore < (int)_countof(pUsed->ahklBefore);
}

static BOOL WasLoaded(const USED_LAYOUT *pUsed, HKL hkl)
{
    for (int i = 0; i < pUsed->cBefore; i++)
    {
        if (pUsed->ahklBefore[i] == hkl)
            return TRUE;
    }
    return FALSE;
}

static void ReleaseLayout(const USED_LAYOUT *pUsed)
{
    ActivateKeyboardLayout(pUsed->hklOld, 0);
    HKL hkl = GetKeyboardLayout(0);
    ok(hkl == pUsed->hklOld, "the layout is %p after going back to %p\n", hkl, pUsed->hklOld);
    if (hkl == pUsed->hklOld && !WasLoaded(pUsed, pUsed->hkl))
        ok(UnloadKeyboardLayout(pUsed->hkl), "UnloadKeyboardLayout failed with error %lu\n", GetLastError());
}

static BOOL UseLayout(USED_LAYOUT *pUsed, LPCWSTR pszLayout)
{
    LANGID LangId = (LANGID)wcstoul(pszLayout, NULL, 16);
    HKL hklExpected = (HKL)(ULONG_PTR)MAKELONG(LangId, LangId);

    pUsed->cBefore = 0;
    pUsed->hklOld = GetKeyboardLayout(0);
    if (!pUsed->hklOld || !ListLayouts(pUsed))
    {
        ok(FALSE, "the layout %p or the list of %d layouts is not known\n", pUsed->hklOld, pUsed->cBefore);
        return FALSE;
    }
    pUsed->hkl = LoadKeyboardLayoutW(pszLayout, KLF_ACTIVATE);
    ok(pUsed->hkl == hklExpected, "layout %S is %p, error %lu\n", pszLayout, pUsed->hkl, GetLastError());
    if (pUsed->hkl && pUsed->hkl != hklExpected)
        ReleaseLayout(pUsed);
    return pUsed->hkl == hklExpected;
}

static void CheckLoadedLayoutStays(void)
{
    USED_LAYOUT German, English, After;

    if (!UseLayout(&German, L"00000407"))
        return;
    if (UseLayout(&English, L"00000409"))
    {
        ok(WasLoaded(&English, English.hkl), "the English layout is not in the list\n");
        ReleaseLayout(&English);
        ok(ListLayouts(&After) && WasLoaded(&After, English.hkl), "the English layout was unloaded\n");
    }
    ReleaseLayout(&German);
}

START_TEST(keyroute)
{
    WNDCLASSW wc = { 0 };
    ITfDocumentMgr *pPrev = NULL;
    ITfKeystrokeMgr *pKeyMgr = NULL;
    CRealKeySink sink;
    TSF_FIXTURE fixture;
    HWND hwnd;
    USED_LAYOUT English;

    if (!UseLayout(&English, L"00000409"))
        return;
    CheckLoadedLayoutStays();
    CoInitialize(NULL);
    wc.lpfnWndProc = RealKeyWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"MsctfKeyRouteTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"key route", WS_OVERLAPPEDWINDOW, 0, 0, 300, 100, NULL,
                           NULL, wc.hInstance, NULL);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    PumpFor(300);
    if (!TestTip_Register())
    {
        skip("Cannot register the test text service; run as administrator\n");
        ReleaseLayout(&English);
        DestroyWindow(hwnd);
        CoUninitialize();
        return;
    }
    HANDLE hActivated = g_pTip->hActivated = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Fixture_Init(&fixture, L"abc"))
    {
        fixture.pThreadMgr->AssociateFocus(hwnd, fixture.pDocMgr, &pPrev);
        if (pPrev)
            pPrev->Release();
        fixture.pThreadMgr->SetFocus(fixture.pDocMgr);
        TestTip_Activate();
        BOOL fActive = PumpUntilSignaled(hActivated);
        ok(fActive, "the test text service is not active\n");
        ok_hr(fixture.pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeyMgr), S_OK);
        if (pKeyMgr && fActive)
        {
            ok_hr(pKeyMgr->AdviseKeyEventSink(g_pTip->tid, &sink, TRUE), S_OK);
            sink.m_vkEat = 'Q';
            BOOL fFront = BringToFront(fixture.pThreadMgr, hwnd);
            ok(fFront, "the test window %p did not get the keyboard, %p is in front\n", hwnd, GetForegroundWindow());
            ok(fFront && PassBarrierKey(&sink), "the test text service gets no keys\n");
            CheckDirectKey(pKeyMgr, &sink, 'J', FALSE, FALSE);
            CheckDirectKey(pKeyMgr, &sink, 'J', TRUE, FALSE);
            CheckDirectKey(pKeyMgr, &sink, 'Q', TRUE, TRUE);
            if (fFront)
            {
                CheckRealKey(&sink, 'A', FALSE);
                CheckRealKey(&sink, 'Q', TRUE);
                CheckPreservedKey(pKeyMgr, &sink, VK_MENU, TF_MOD_ALT, TRUE);
                CheckPreservedKey(pKeyMgr, &sink, VK_MENU, TF_MOD_ALT, FALSE);
                CheckPreservedKey(pKeyMgr, &sink, VK_CONTROL, TF_MOD_CONTROL, TRUE);
                CheckPreservedKey(pKeyMgr, &sink, VK_CONTROL, TF_MOD_CONTROL, FALSE);
                CheckAltKey(&sink);
            }
            ok_hr(pKeyMgr->UnadviseKeyEventSink(g_pTip->tid), S_OK);
        }
        if (pKeyMgr)
            pKeyMgr->Release();
        fixture.pThreadMgr->AssociateFocus(hwnd, NULL, &pPrev);
        if (pPrev)
            pPrev->Release();
        TestTip_Deactivate();
    }
    Fixture_Done(&fixture);
    g_pTip->hActivated = NULL;
    CloseHandle(hActivated);
    TestTip_Unregister();
    ReleaseLayout(&English);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
}
