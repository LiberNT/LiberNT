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
    CRealKeySink() : m_vkEat(0) { Reset(); }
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

    WPARAM m_vkEat, m_vkLastDown, m_vkLastUp;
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

static BOOL PumpUntil(BOOL (*pfnDone)(HWND), HWND hwnd)
{
    DWORD dwEnd = GetTickCount() + 10000;
    MSG msg;
    for (;;)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        LONG cLeft = (LONG)(dwEnd - GetTickCount());
        if (pfnDone(hwnd) || cLeft <= 0)
            return pfnDone(hwnd);
        MsgWaitForMultipleObjects(0, NULL, FALSE, min(cLeft, 50), QS_ALLINPUT);
    }
}

static BOOL IsServiceActive(HWND hwnd)
{
    return g_pTip->tid != 0;
}

static BOOL HasInput(HWND hwnd)
{
    return GetForegroundWindow() == hwnd && GetFocus() == hwnd;
}

static ITfKeystrokeMgr *s_pKeyMgr;
static CRealKeySink *s_pSink;

static BOOL GetsKeys(HWND hwnd)
{
    BOOL fEaten;
    s_pSink->Reset();
    s_pKeyMgr->TestKeyDown('Z', 1 | (MapVirtualKeyW('Z', MAPVK_VK_TO_VSC) << 16), &fEaten);
    return s_pSink->m_cTestKeyDown != 0;
}

static BOOL ClickToFront(HWND hwnd)
{
    RECT rc;
    POINT ptOld;
    INPUT input[2];
    GetCursorPos(&ptOld);
    GetClientRect(hwnd, &rc);
    MapWindowPoints(hwnd, NULL, (POINT *)&rc, 2);
    SetCursorPos((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
    ZeroMemory(input, sizeof(input));
    input[0].type = input[1].type = INPUT_MOUSE;
    input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, input, sizeof(INPUT));
    BOOL fFront = PumpUntil(HasInput, hwnd);
    SetCursorPos(ptOld.x, ptOld.y);
    return fFront;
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
    PumpFor(300);
}

static void CheckRealKey(CRealKeySink *pSink, WORD vk, BOOL fEaten)
{
    pSink->Reset();
    SendRealKey(vk);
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

static void RestoreLayout(HKL hklTest, HKL hklOld, const HKL *phkl, int cLayouts)
{
    ActivateKeyboardLayout(hklOld, 0);
    for (int i = 0; i < cLayouts; i++)
    {
        if (phkl[i] == hklTest)
            return;
    }
    UnloadKeyboardLayout(hklTest);
}

START_TEST(keyroute)
{
    WNDCLASSW wc = { 0 };
    ITfDocumentMgr *pPrev = NULL;
    ITfKeystrokeMgr *pKeyMgr = NULL;
    CRealKeySink sink;
    TSF_FIXTURE fixture;
    HWND hwnd;
    HKL hklOld = GetKeyboardLayout(0), ahkl[64];
    int cLayouts = GetKeyboardLayoutList(_countof(ahkl), ahkl);

    CoInitialize(NULL);
    wc.lpfnWndProc = RealKeyWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"MsctfKeyRouteTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"key route", WS_OVERLAPPEDWINDOW, 0, 0, 300, 100, NULL,
                           NULL, wc.hInstance, NULL);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    HKL hklEnglish = LoadKeyboardLayoutW(L"00000409", KLF_ACTIVATE);
    ok(hklEnglish != NULL, "no English keyboard layout, error %lu\n", GetLastError());
    PumpFor(300);
    if (!TestTip_Register())
    {
        skip("Cannot register the test text service; run as administrator\n");
        RestoreLayout(hklEnglish, hklOld, ahkl, cLayouts);
        DestroyWindow(hwnd);
        CoUninitialize();
        return;
    }
    if (Fixture_Init(&fixture, L"abc"))
    {
        fixture.pThreadMgr->AssociateFocus(hwnd, fixture.pDocMgr, &pPrev);
        if (pPrev)
            pPrev->Release();
        fixture.pThreadMgr->SetFocus(fixture.pDocMgr);
        TestTip_Activate();
        BOOL fActive = PumpUntil(IsServiceActive, hwnd);
        ok(fActive, "the test text service is not active\n");
        ok_hr(fixture.pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeyMgr), S_OK);
        if (pKeyMgr && fActive)
        {
            ok_hr(pKeyMgr->AdviseKeyEventSink(g_pTip->tid, &sink, TRUE), S_OK);
            sink.m_vkEat = 'Q';
            BOOL fFront = ClickToFront(hwnd);
            ok(fFront, "the test window %p did not get the keyboard, %p is in front\n", hwnd, GetForegroundWindow());
            s_pKeyMgr = pKeyMgr;
            s_pSink = &sink;
            ok(PumpUntil(GetsKeys, hwnd), "the test text service gets no keys\n");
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
    TestTip_Unregister();
    RestoreLayout(hklEnglish, hklOld, ahkl, cLayouts);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
}
