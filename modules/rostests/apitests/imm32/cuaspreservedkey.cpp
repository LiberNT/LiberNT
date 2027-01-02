/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for preserved keys of a text service in an IMM application
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <ole2.h>
#include <msctf.h>
#include <imm.h>
#include <ime.h>
#include <apitest.h>
#include "../msctf/testtip.h"

#define HELD_SHIFT      0x1
#define HELD_CONTROL    0x2
#define HELD_ALT        0x4

static const GUID GUID_AltKanji = { 0x2f1c7a54, 0x90be, 0x4d53, { 0x8e, 0x21, 0x5b, 0x7d, 0x13, 0xc4, 0xa6, 0x0f } };
static WPARAM s_vkCounted;
static LONG s_cDown;

class CPreservedKeySink : public ITfKeyEventSink
{
public:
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
        return Ignore(pfEaten);
    }
    STDMETHODIMP OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override
    {
        return Ignore(pfEaten);
    }
    STDMETHODIMP OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override
    {
        return Ignore(pfEaten);
    }
    STDMETHODIMP OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten) override
    {
        return Ignore(pfEaten);
    }
    STDMETHODIMP OnPreservedKey(ITfContext *pic, REFGUID rguid, BOOL *pfEaten) override
    {
        if (IsEqualGUID(rguid, GUID_AltKanji))
            ++m_cPreserved;
        *pfEaten = TRUE;
        return S_OK;
    }

    LONG m_cPreserved = 0;

private:
    HRESULT Ignore(BOOL *pfEaten)
    {
        *pfEaten = FALSE;
        return S_OK;
    }
};

static void Pump(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        if (msg.wParam == s_vkCounted && (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN))
            ++s_cDown;
        TranslateMessage(&msg);
        if (msg.message != WM_SYSKEYDOWN && msg.message != WM_SYSKEYUP)
            DispatchMessageW(&msg);
    }
}

static void SendKey(WORD vk, BOOL fUp)
{
    INPUT input = { INPUT_KEYBOARD };

    input.ki.wVk = vk;
    input.ki.dwFlags = fUp ? KEYEVENTF_KEYUP : 0;
    ok_int(SendInput(1, &input, sizeof(input)), 1);
    Pump();
}

static void CheckKey(HWND hwnd, CPreservedKeySink *pSink, WORD vk, UINT uHeld, LONG cPreserved, BOOL fToggle)
{
    static const WORD modifiers[] = { VK_SHIFT, VK_CONTROL, VK_MENU };
    HIMC hIMC = ImmGetContext(hwnd);
    BOOL fOpen = ImmGetOpenStatus(hIMC);

    winetest_push_context("key %02x, held %x", vk, uHeld);
    pSink->m_cPreserved = s_cDown = 0;
    s_vkCounted = vk;
    for (UINT i = 0; i < _countof(modifiers); ++i)
    {
        if (uHeld & (1 << i))
            SendKey(modifiers[i], FALSE);
    }
    SendKey(vk, FALSE);
    SendKey(vk, TRUE);
    for (UINT i = 0; i < _countof(modifiers); ++i)
    {
        if (uHeld & (1 << i))
            SendKey(modifiers[i], TRUE);
    }
    ok_long(pSink->m_cPreserved, cPreserved);
    ok_long(s_cDown, fToggle ? 0 : 1);
    ok_int(!ImmGetOpenStatus(hIMC), fToggle ? fOpen : !fOpen);
    winetest_pop_context();
    ImmReleaseContext(hwnd, hIMC);
}

static void CheckPreservedKeys(HWND hwnd, ITfKeystrokeMgr *pKeystrokeMgr, CPreservedKeySink *pSink)
{
    static const struct
    {
        UINT uModifiers;
        LONG cPreserved;
    } tests[] =
    {
        { TF_MOD_IGNORE_ALL_MODIFIER, 1 },
        { TF_MOD_IGNORE_ALL_MODIFIER | TF_MOD_ON_KEYUP, 1 },
        { TF_MOD_IGNORE_ALL_MODIFIER | TF_MOD_ALT, 0 },
        { TF_MOD_ALT, 0 },
        { TF_MOD_SHIFT, 0 },
    };
    static const WORD keys[] = { VK_KANJI, VK_CONVERT, VK_DBE_DBCSCHAR };

    for (UINT i = 0; i < _countof(tests); ++i)
    {
        for (UINT j = 0; j < _countof(keys); ++j)
        {
            TF_PRESERVEDKEY key = { keys[j], tests[i].uModifiers };

            winetest_push_context("modifiers %x", tests[i].uModifiers);
            ok_hr(pKeystrokeMgr->PreserveKey(g_pTip->tid, GUID_AltKanji, &key, L"key", 3), S_OK);
            CheckKey(hwnd, pSink, keys[j], HELD_ALT, tests[i].cPreserved, FALSE);
            CheckKey(hwnd, pSink, keys[j], HELD_ALT | HELD_SHIFT, tests[i].cPreserved, FALSE);
            ok_hr(pKeystrokeMgr->UnpreserveKey(GUID_AltKanji, &key), S_OK);
            winetest_pop_context();
        }
    }

    CheckKey(hwnd, pSink, VK_KANJI, HELD_ALT, 0, FALSE);
    CheckKey(hwnd, pSink, VK_KANJI, 0, 0, TRUE);
    CheckKey(hwnd, pSink, VK_KANJI, HELD_SHIFT, 0, TRUE);
    CheckKey(hwnd, pSink, VK_KANJI, HELD_CONTROL, 0, TRUE);
    CheckKey(hwnd, pSink, VK_KANJI, HELD_CONTROL | HELD_ALT, 0, TRUE);
    CheckKey(hwnd, pSink, VK_KANJI, 0, 0, TRUE);
}

static DWORD WINAPI StartedThread(LPVOID pParam)
{
    typedef BOOL (WINAPI *FN_CtfImmIsCiceroStartedInThread)(VOID);
    FN_CtfImmIsCiceroStartedInThread pfnIsStarted;
    ITfThreadMgr *pThreadMgr = NULL;
    TfClientId tid;

    pfnIsStarted = (FN_CtfImmIsCiceroStartedInThread)
        GetProcAddress(GetModuleHandleW(L"imm32.dll"), "CtfImmIsCiceroStartedInThread");
    if (!pfnIsStarted)
    {
        skip("CtfImmIsCiceroStartedInThread is not exported\n");
        return 0;
    }

    CoInitialize(NULL);
    ok_int(pfnIsStarted(), FALSE);
    CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pThreadMgr);
    ok(pThreadMgr != NULL, "no thread manager\n");
    if (pThreadMgr)
    {
        ok_int(pfnIsStarted(), FALSE);
        ok_hr(pThreadMgr->Activate(&tid), S_OK);
        ok_int(pfnIsStarted(), TRUE);
        pThreadMgr->Activate(&tid);
        ok_int(pfnIsStarted(), TRUE);
        ok_hr(pThreadMgr->Deactivate(), S_OK);
        ok_int(pfnIsStarted(), TRUE);
        ok_hr(pThreadMgr->Deactivate(), S_OK);
        ok_int(pfnIsStarted(), FALSE);
        pThreadMgr->Release();
    }
    CoUninitialize();
    return 0;
}

START_TEST(cuaspreservedkey)
{
    ITfKeystrokeMgr *pKeystrokeMgr = NULL;
    ITfThreadMgr *pThreadMgr = NULL;
    CPreservedKeySink sink;
    HKL hklPrevious;
    TfClientId tid;
    HANDLE hThread;
    BOOL fEaten;
    HWND hwnd;

    hThread = CreateThread(NULL, 0, StartedThread, NULL, 0, NULL);
    ok(hThread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (hThread)
    {
        WaitForSingleObject(hThread, INFINITE);
        CloseHandle(hThread);
    }

    CoInitialize(NULL);
    if (!TestTip_Register(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT)))
    {
        skip("Cannot register the test text service; run as administrator\n");
        TestTip_Unregister();
        CoUninitialize();
        return;
    }

    hwnd = CreateWindowW(L"EDIT", L"preserved key", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 100,
                         NULL, NULL, NULL, NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Pump();
    hklPrevious = ActivateKeyboardLayout(LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL), 0);
    Pump();

    CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pThreadMgr);
    if (pThreadMgr)
    {
        pThreadMgr->Activate(&tid);
        pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr, (void **)&pKeystrokeMgr);
    }
    TestTip_Activate();
    if (pKeystrokeMgr)
        pKeystrokeMgr->TestKeyDown(VK_F24, 1, &fEaten);
    Pump();

    if (!pKeystrokeMgr || !g_pTip->tid || GetFocus() != hwnd)
    {
        skip("The test text service did not activate\n");
    }
    else
    {
        ok_int(LOWORD(GetKeyboardLayout(0)), MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT));
        ok_hr(pKeystrokeMgr->AdviseKeyEventSink(g_pTip->tid, &sink, TRUE), S_OK);
        CheckPreservedKeys(hwnd, pKeystrokeMgr, &sink);
        ok_hr(pKeystrokeMgr->UnadviseKeyEventSink(g_pTip->tid), S_OK);
    }

    TestTip_Deactivate();
    if (pKeystrokeMgr)
        pKeystrokeMgr->Release();
    if (pThreadMgr)
    {
        pThreadMgr->Deactivate();
        pThreadMgr->Release();
    }
    ActivateKeyboardLayout(hklPrevious, 0);
    DestroyWindow(hwnd);
    TestTip_Unregister();
    CoUninitialize();
}
