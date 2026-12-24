/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that threads can advise sinks and register GUIDs at the same time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define THREADS 8
#define SINKS 400
#define GUIDS 200

class CSink : public ITfThreadMgrEventSink
{
public:
    LONG m_cRefs = 1;

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = NULL;
        if (riid != IID_IUnknown && riid != IID_ITfThreadMgrEventSink)
            return E_NOINTERFACE;
        *ppv = static_cast<ITfThreadMgrEventSink *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_cRefs); }
    STDMETHODIMP_(ULONG) Release() override { return InterlockedDecrement(&m_cRefs); }
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr *) override { return S_OK; }
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr *) override { return S_OK; }
    STDMETHODIMP OnSetFocus(ITfDocumentMgr *, ITfDocumentMgr *) override { return S_OK; }
    STDMETHODIMP OnPushContext(ITfContext *) override { return S_OK; }
    STDMETHODIMP OnPopContext(ITfContext *) override { return S_OK; }
};

struct THREAD_DATA
{
    HANDLE hReady;
    HRESULT hrSetup;
    ULONG cAdviseFailed, cUnadviseFailed, cRegisterFailed, cRefsLeft;
    CSink Sinks[SINKS];
    DWORD Cookies[SINKS];
    TfGuidAtom Atoms[GUIDS];
};

static THREAD_DATA g_Threads[THREADS];
static HANDLE g_hStart;
static GUID g_Guids[GUIDS];

static DWORD WINAPI SinkThread(LPVOID pv)
{
    THREAD_DATA *pData = (THREAD_DATA *)pv;
    ITfThreadMgr *pThreadMgr = NULL;
    ITfSource *pSource = NULL;
    ITfCategoryMgr *pCategoryMgr = NULL;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_TF_ThreadMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr, (void **)&pThreadMgr);
    if (SUCCEEDED(hr))
        hr = pThreadMgr->QueryInterface(IID_ITfSource, (void **)&pSource);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                              (void **)&pCategoryMgr);
    pData->hrSetup = hr;
    SetEvent(pData->hReady);
    WaitForSingleObject(g_hStart, INFINITE);

    if (SUCCEEDED(hr))
    {
        for (ULONG i = 0; i < SINKS; i++)
        {
            if (pSource->AdviseSink(IID_ITfThreadMgrEventSink, &pData->Sinks[i], &pData->Cookies[i]) != S_OK)
                pData->cAdviseFailed++;
        }
        for (ULONG i = 0; i < GUIDS; i++)
        {
            if (pCategoryMgr->RegisterGUID(g_Guids[i], &pData->Atoms[i]) != S_OK)
                pData->cRegisterFailed++;
        }
        for (ULONG i = 0; i < SINKS; i++)
        {
            if (pSource->UnadviseSink(pData->Cookies[i]) != S_OK)
                pData->cUnadviseFailed++;
            if (pData->Sinks[i].m_cRefs != 1)
                pData->cRefsLeft++;
        }
    }

    if (pCategoryMgr)
        pCategoryMgr->Release();
    if (pSource)
        pSource->Release();
    if (pThreadMgr)
        pThreadMgr->Release();
    CoUninitialize();
    return 0;
}

START_TEST(sinkthreads)
{
    HANDLE hThreads[THREADS];
    ULONG i, j, cThreads = 0, cDifferent = 0;
    DWORD dwWait;

    for (i = 0; i < GUIDS; i++)
        ok_hr(CoCreateGuid(&g_Guids[i]), S_OK);

    g_hStart = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (i = 0; i < THREADS; i++)
    {
        g_Threads[i].hReady = CreateEventW(NULL, TRUE, FALSE, NULL);
        hThreads[i] = CreateThread(NULL, 0, SinkThread, &g_Threads[i], 0, NULL);
        ok(hThreads[i] != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (!hThreads[i])
            break;
        cThreads++;
        WaitForSingleObject(g_Threads[i].hReady, INFINITE);
    }
    SetEvent(g_hStart);
    dwWait = WaitForMultipleObjects(cThreads, hThreads, TRUE, 60000);
    ok(dwWait == WAIT_OBJECT_0, "the threads did not end: 0x%lx\n", dwWait);
    if (dwWait != WAIT_OBJECT_0)
        return;

    for (i = 0; i < cThreads; i++)
    {
        winetest_push_context("thread %lu", i);
        ok_hr(g_Threads[i].hrSetup, S_OK);
        ok_long(g_Threads[i].cAdviseFailed, 0);
        ok_long(g_Threads[i].cUnadviseFailed, 0);
        ok_long(g_Threads[i].cRefsLeft, 0);
        ok_long(g_Threads[i].cRegisterFailed, 0);
        for (j = 0; j < GUIDS; j++)
        {
            if (g_Threads[i].Atoms[j] != g_Threads[0].Atoms[j])
                cDifferent++;
        }
        winetest_pop_context();
        CloseHandle(hThreads[i]);
        CloseHandle(g_Threads[i].hReady);
    }
    ok(cDifferent == 0, "%lu atoms differ between the threads\n", cDifferent);
    CloseHandle(g_hStart);
}
