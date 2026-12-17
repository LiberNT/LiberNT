/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests TF_Notify
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define NOTIFY_MOUSE 0x70000

typedef LRESULT (WINAPI *FN_TF_NOTIFY)(UINT, WPARAM, LPARAM);

static void CheckNotify(FN_TF_NOTIFY pNotify, HWND hWnd, const char *State)
{
    static const UINT Messages[] =
    {
        WM_NULL, WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_RBUTTONDOWN, WM_RBUTTONUP,
        WM_MOUSEWHEEL, WM_MOUSEHWHEEL, WM_NCLBUTTONDOWN, WM_KEYDOWN
    };
    MOUSEHOOKSTRUCT Hook = { { 278, 241 }, hWnd, HTCLIENT, 0 }, Copy = Hook;
    LRESULT Result;

    for (UINT Message : Messages)
    {
        SetLastError(0xdeadbeef);
        Result = pNotify(NOTIFY_MOUSE, Message, (LPARAM)&Hook);
        ok(Result == 0, "%s, message %x: got %Ix\n", State, Message, (ULONG_PTR)Result);
        ok(!memcmp(&Hook, &Copy, sizeof(Hook)), "%s, message %x: the record changed\n", State, Message);
    }
}

START_TEST(notify)
{
    HMODULE hMsctf = LoadLibraryW(L"msctf.dll");
    FN_TF_NOTIFY pNotify = (FN_TF_NOTIFY)GetProcAddress(hMsctf, "TF_Notify");
    ITfThreadMgr *pThreadMgr = NULL;
    TfClientId Id;
    HRESULT hr;
    HWND hWnd;

    ok(pNotify != NULL, "TF_Notify is missing\n");
    if (!pNotify)
        return;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    hWnd = CreateWindowExW(0, L"EDIT", NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    SetFocus(hWnd);
    CheckNotify(pNotify, hWnd, "no thread manager");

    hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pThreadMgr);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = pThreadMgr->Activate(&Id);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        CheckNotify(pNotify, hWnd, "active");
        pThreadMgr->Deactivate();
        CheckNotify(pNotify, hWnd, "deactivated");
        pThreadMgr->Release();
    }
    DestroyWindow(hWnd);
    CoUninitialize();
}
