/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a text service is activated on the thread manager of every thread
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include "testtip.h"

struct THREAD_RESULT
{
    DWORD dwCoInit;
    BOOL fFixture;
    BOOL fOnThisThread;
    HRESULT hrApartment;
    HRESULT hrAdvise;
    APTTYPE AptType;
    APTTYPEQUALIFIER AptQualifier;
    ULONG cActivateAfterWindow;
    ULONG cActivateAfterFocus;
    ULONG cActivateAfterProfile;
    BOOL fOnThisManager;
};

#define NO_COINIT 0xffffffff

static ULONG g_cExpectedActivations;
static HANDLE g_hMtaStop;

static DWORD PumpWhileWaiting(HANDLE hObject, DWORD dwTimeout)
{
    DWORD dwStart = GetTickCount(), dwElapsed, dwWait;
    MSG msg;

    while ((dwElapsed = GetTickCount() - dwStart) < dwTimeout)
    {
        dwWait = MsgWaitForMultipleObjects(1, &hObject, FALSE, dwTimeout - dwElapsed, QS_ALLINPUT);
        if (dwWait != WAIT_OBJECT_0 + 1)
            return dwWait;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
    }
    return WAIT_TIMEOUT;
}

static BOOL WaitOk(HANDLE hObject, DWORD dwTimeout, LPCSTR pszWhat)
{
    DWORD dwWait = PumpWhileWaiting(hObject, dwTimeout);

    ok(dwWait == WAIT_OBJECT_0, "%s: the wait returned 0x%lx, error %lu\n", pszWhat, dwWait, GetLastError());
    return dwWait == WAIT_OBJECT_0;
}

static HANDLE StartThread(LPTHREAD_START_ROUTINE pfn, LPVOID pv)
{
    HANDLE hThread = CreateThread(NULL, 0, pfn, pv, 0, NULL);

    ok(hThread != NULL, "CreateThread failed with %lu\n", GetLastError());
    return hThread;
}

static HANDLE CreateTestEvent(void)
{
    HANDLE hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);

    ok(hEvent != NULL, "CreateEventW failed with %lu\n", GetLastError());
    return hEvent;
}

static BOOL JoinThreads(HANDLE *phThreads, UINT cThreads)
{
    BOOL fEnded = TRUE;

    for (UINT i = 0; i < cThreads; i++)
    {
        if (!phThreads[i])
            continue;
        if (PumpWhileWaiting(phThreads[i], INFINITE) == WAIT_OBJECT_0)
        {
            CloseHandle(phThreads[i]);
            phThreads[i] = NULL;
        }
        else
        {
            fEnded = FALSE;
        }
    }
    return fEnded;
}

static BOOL JoinOk(HANDLE *phThreads, UINT cThreads)
{
    BOOL fEnded = JoinThreads(phThreads, cThreads);

    ok(fEnded, "a thread may still run, error %lu\n", GetLastError());
    return fEnded;
}

static DWORD WINAPI WaitingThread(LPVOID pv)
{
    return pv ? WaitForSingleObject((HANDLE)pv, INFINITE) : 0;
}

static BOOL TestFailedJoin(void)
{
    HANDLE hStop = CreateTestEvent(), hThread, ahThreads[2] = { NULL, NULL };
    DWORD dwFlags;

    if (!hStop)
        return TRUE;
    hThread = StartThread(WaitingThread, hStop);
    if (hThread)
    {
        ok(DuplicateHandle(GetCurrentProcess(), hThread, GetCurrentProcess(), &ahThreads[0],
                           THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0), "DuplicateHandle failed with %lu\n",
           GetLastError());
        ahThreads[1] = StartThread(WaitingThread, NULL);
        ok(!JoinThreads(ahThreads, _countof(ahThreads)), "a thread without the right to wait was joined\n");
        ok(ahThreads[0] && GetHandleInformation(ahThreads[0], &dwFlags), "the first thread has no handle\n");
        ok(!ahThreads[1], "the second thread was not joined\n");
        ok(WaitForSingleObject(hThread, 0) == WAIT_TIMEOUT, "the first thread does not run\n");
        if (ahThreads[0])
            CloseHandle(ahThreads[0]);
        SetEvent(hStop);
        if (!JoinOk(&hThread, 1))
            return FALSE;
    }
    CloseHandle(hStop);
    return TRUE;
}

static DWORD WINAPI MtaThread(LPVOID pv)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    ok_hr(hr, S_OK);
    SetEvent((HANDLE)pv);
    WaitForSingleObject(g_hMtaStop, INFINITE);
    if (SUCCEEDED(hr))
        CoUninitialize();
    return 0;
}

static void WaitForActivations(ULONG cActivate)
{
    for (int i = 0; i < 40 && g_pTip->cActivate < cActivate; i++)
    {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
        Sleep(50);
    }
}

static DWORD WINAPI SecondThread(LPVOID pv)
{
    THREAD_RESULT *pResult = (THREAD_RESULT *)pv;
    TSF_FIXTURE fixture;
    HRESULT hrCoInit = S_FALSE;
    HWND hwnd;

    if (pResult->dwCoInit != NO_COINIT)
    {
        hrCoInit = CoInitializeEx(NULL, pResult->dwCoInit);
        ok_hr(hrCoInit, S_OK);
        if (FAILED(hrCoInit))
            return 0;
    }
    hwnd = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    if (hwnd)
    {
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
    }
    WaitForActivations(g_cExpectedActivations);
    pResult->cActivateAfterWindow = g_pTip->cActivate;
    pResult->fFixture = Fixture_Init(&fixture, L"abc");
    if (pResult->fFixture)
    {
        fixture.pThreadMgr->SetFocus(fixture.pDocMgr);
        WaitForActivations(g_cExpectedActivations);
        pResult->cActivateAfterFocus = g_pTip->cActivate;
        if (g_pTip->cActivate < g_cExpectedActivations)
            TestTip_Activate();
        WaitForActivations(g_cExpectedActivations);
        pResult->cActivateAfterProfile = g_pTip->cActivate;
        pResult->fOnThisManager = (g_pTip->pThreadMgr == fixture.pThreadMgr);
        pResult->fOnThisThread = (g_pTip->dwActivateThreadId == GetCurrentThreadId());
        pResult->hrAdvise = g_pTip->hrAdviseProvider;
        pResult->hrApartment = CoGetApartmentType(&pResult->AptType, &pResult->AptQualifier);
    }
    Fixture_Done(&fixture);
    if (hwnd)
        DestroyWindow(hwnd);
    if (hrCoInit == S_OK)
        CoUninitialize();
    return 0;
}

static BOOL TestSecondThread(DWORD dwCoInit)
{
    static THREAD_RESULT result;
    ULONG cActivate = g_pTip->cActivate, cDeactivate = g_pTip->cDeactivate;
    HANDLE hThread;

    winetest_push_context("%s", dwCoInit == NO_COINIT ? "no COM" : "STA");
    g_cExpectedActivations = cActivate + 1;
    ZeroMemory(&result, sizeof(result));
    result.dwCoInit = dwCoInit;
    hThread = StartThread(SecondThread, &result);
    if (!hThread || !JoinOk(&hThread, 1))
    {
        winetest_pop_context();
        return hThread == NULL;
    }
    trace("activations %lu after the window, %lu after the focus, %lu after the profile, deactivations %lu, "
          "apartment 0x%lx %d %d, AdviseSingleSink 0x%lx\n",
          result.cActivateAfterWindow, result.cActivateAfterFocus, result.cActivateAfterProfile,
          g_pTip->cDeactivate, result.hrApartment, result.AptType, result.AptQualifier, result.hrAdvise);
    ok(result.fFixture, "the thread has no thread manager\n");
    ok_long(result.cActivateAfterProfile, cActivate + 1);
    ok(result.fOnThisManager, "the text service was not activated on the thread's manager\n");
    ok(result.fOnThisThread, "the text service was not activated on the thread\n");
    ok_long(g_pTip->cDeactivate, cDeactivate + 1);
    ok_hr(result.hrAdvise, S_OK);
    ok_hr(result.hrApartment, S_OK);
    ok_int(result.AptType, APTTYPE_STA);
    winetest_pop_context();
    return TRUE;
}

static DWORD WINAPI PausedThread(LPVOID pv)
{
    HRESULT *phrAdvise = (HRESULT *)pv;
    TSF_FIXTURE fixture;
    HRESULT hrCoInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok_hr(hrCoInit, S_OK);
    if (FAILED(hrCoInit))
        return 0;
    g_pTip->dwPauseThreadId = GetCurrentThreadId();
    if (Fixture_Init(&fixture, L"abc"))
    {
        fixture.pThreadMgr->SetFocus(fixture.pDocMgr);
        if (WaitForSingleObject(g_pTip->hPaused, 0) != WAIT_OBJECT_0)
            TestTip_Activate();
        *phrAdvise = g_pTip->hrAdviseProvider;
    }
    g_pTip->dwPauseThreadId = 0;
    Fixture_Done(&fixture);
    CoUninitialize();
    return 0;
}

static BOOL PauseFirstActivation(void)
{
    static THREAD_RESULT result;
    static HRESULT hrAdvise;
    HANDLE ahThreads[2] = { NULL, NULL };

    hrAdvise = E_PENDING;
    ZeroMemory(&result, sizeof(result));
    result.dwCoInit = COINIT_APARTMENTTHREADED;
    result.hrAdvise = E_PENDING;
    ahThreads[0] = StartThread(PausedThread, &hrAdvise);
    if (!ahThreads[0])
        return TRUE;
    if (WaitOk(g_pTip->hPaused, 10000, "the activation on the first thread"))
    {
        g_cExpectedActivations = g_pTip->cActivate + 1;
        ahThreads[1] = StartThread(SecondThread, &result);
        if (ahThreads[1] && WaitOk(ahThreads[1], 20000, "the second thread while the first one is held"))
        {
            ok(result.fOnThisThread, "the text service was not activated on the second thread\n");
            ok_hr(result.hrAdvise, S_OK);
            g_pTip->hrAdviseProvider = E_PENDING;
        }
    }
    SetEvent(g_pTip->hContinue);
    if (!JoinOk(ahThreads, _countof(ahThreads)))
        return FALSE;
    trace("AdviseSingleSink on the first thread 0x%lx, on the second 0x%lx\n", hrAdvise, result.hrAdvise);
    ok_hr(hrAdvise, S_OK);
    return TRUE;
}

static BOOL TestActivationDuringActivation(void)
{
    g_pTip->hPaused = CreateTestEvent();
    g_pTip->hContinue = CreateTestEvent();
    if (g_pTip->hPaused && g_pTip->hContinue && !PauseFirstActivation())
        return FALSE;
    if (g_pTip->hPaused)
        CloseHandle(g_pTip->hPaused);
    if (g_pTip->hContinue)
        CloseHandle(g_pTip->hContinue);
    g_pTip->hPaused = g_pTip->hContinue = NULL;
    return TRUE;
}

static BOOL TestThreadWithoutCom(void)
{
    HANDLE hReady = CreateTestEvent(), hMta = NULL;
    BOOL fEnded = TRUE;

    g_hMtaStop = CreateTestEvent();
    if (hReady && g_hMtaStop)
        hMta = StartThread(MtaThread, hReady);
    if (hMta)
    {
        if (WaitOk(hReady, 5000, "the multithreaded apartment"))
            fEnded = TestSecondThread(NO_COINIT);
        SetEvent(g_hMtaStop);
        if (!JoinOk(&hMta, 1) || !fEnded)
            return FALSE;
    }
    if (hReady)
        CloseHandle(hReady);
    if (g_hMtaStop)
        CloseHandle(g_hMtaStop);
    return TRUE;
}

START_TEST(tipthread)
{
    TSF_FIXTURE fixture;
    ITfThreadMgr *pActiveMgr = NULL;
    TfClientId tidActive = 0;
    BOOL fActivated;

    CoInitialize(NULL);
    if (!TestTip_Register())
    {
        skip("Cannot register the test text service; run as administrator\n");
        CoUninitialize();
        return;
    }
    CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pActiveMgr);
    if (pActiveMgr)
        pActiveMgr->Activate(&tidActive);
    fActivated = TestTip_Activate();
    trace("first activation %d, %lu activations\n", fActivated, g_pTip->cActivate);
    if (!Fixture_Init(&fixture, L"abc"))
    {
        Fixture_Done(&fixture);
        TestTip_Unregister();
        CoUninitialize();
        return;
    }
    if (!g_pTip->cActivate)
    {
        fixture.pThreadMgr->SetFocus(fixture.pDocMgr);
        fActivated = TestTip_Activate();
        trace("second activation %d, %lu activations\n", fActivated, g_pTip->cActivate);
    }
    ok_long(g_pTip->cActivate, 1);
    ok(g_pTip->pThreadMgr == fixture.pThreadMgr, "the text service is not on the first thread's manager\n");

    if (!TestFailedJoin() || !TestSecondThread(COINIT_APARTMENTTHREADED) || !TestThreadWithoutCom() ||
        !TestActivationDuringActivation())
    {
        TestTip_Unregister();
        return;
    }

    TestTip_Deactivate();
    Fixture_Done(&fixture);
    if (pActiveMgr)
    {
        pActiveMgr->Deactivate();
        pActiveMgr->Release();
    }
    ok(g_pTip->cDeactivate == g_pTip->cActivate, "activated %lu times, deactivated %lu times\n", g_pTip->cActivate,
       g_pTip->cDeactivate);
    TestTip_Unregister();
    CoUninitialize();
}
