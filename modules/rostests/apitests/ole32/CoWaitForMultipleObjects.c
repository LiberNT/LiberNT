/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test CoWaitForMultipleObjects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>

#ifndef CWMO_MAX_HANDLES
#define CWMO_DEFAULT 0
#define CWMO_DISPATCH_CALLS 1
#define CWMO_DISPATCH_WINDOW_MESSAGES 2
#define CWMO_MAX_HANDLES 56
#endif

typedef HRESULT (WINAPI *PFN_WAIT)(DWORD, DWORD, ULONG, const HANDLE *, DWORD *);
static PFN_WAIT pWait;

static void
TestApartment(const char *Name)
{
    HANDLE Events[CWMO_MAX_HANDLES + 1];
    DWORD Index, i;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Events); i++)
        Events[i] = CreateEventW(NULL, TRUE, FALSE, NULL);

    trace("%s: wait %d\n", Name, 1);
    hr = pWait(4, 0, 1, Events, &Index);
    ok(hr == E_INVALIDARG, "%s: unknown flag: 0x%lx\n", Name, hr);
    Index = 0xdeadbeef;
    trace("%s: wait %d\n", Name, 2);
    hr = pWait(CWMO_DEFAULT, 0, 1, NULL, &Index);
    ok(hr == E_INVALIDARG, "%s: NULL handles: 0x%lx\n", Name, hr);
    trace("%s: wait %d\n", Name, 3);
    hr = pWait(CWMO_DEFAULT, 0, 0, Events, &Index);
    ok(hr == RPC_E_NO_SYNC, "%s: no handles: 0x%lx\n", Name, hr);
    trace("%s: wait %d\n", Name, 4);
    hr = pWait(CWMO_DEFAULT, 0, CWMO_MAX_HANDLES + 1, Events, &Index);
    ok(hr == E_INVALIDARG, "%s: %u handles: 0x%lx\n", Name, CWMO_MAX_HANDLES + 1, hr);

    Index = 0xdeadbeef;
    trace("%s: wait %d\n", Name, 5);
    hr = pWait(CWMO_DEFAULT, 0, 2, Events, &Index);
    ok(hr == RPC_S_CALLPENDING, "%s: nothing signaled: 0x%lx\n", Name, hr);

    SetEvent(Events[1]);
    Index = 0xdeadbeef;
    trace("%s: wait %d\n", Name, 6);
    hr = pWait(CWMO_DEFAULT, 0, 2, Events, &Index);
    ok(hr == S_OK && Index == 1, "%s: second signaled: 0x%lx, index %lu\n", Name, hr, Index);
    SetEvent(Events[0]);
    trace("%s: wait %d\n", Name, 7);
    hr = pWait(CWMO_DEFAULT, 0, 2, Events, &Index);
    ok(hr == S_OK && Index == 0, "%s: both signaled: 0x%lx, index %lu\n", Name, hr, Index);
    trace("%s: wait %d\n", Name, 8);
    hr = pWait(CWMO_DISPATCH_CALLS | CWMO_DISPATCH_WINDOW_MESSAGES, 0, 2, Events, &Index);
    ok(hr == S_OK && Index == 0, "%s: dispatch flags: 0x%lx, index %lu\n", Name, hr, Index);
    trace("%s: wait %d\n", Name, 9);
    hr = pWait(CWMO_DISPATCH_CALLS, 0, 1, &Events[1], &Index);
    ok(hr == S_OK && Index == 0, "%s: dispatch calls: 0x%lx, index %lu\n", Name, hr, Index);
    trace("%s: wait %d\n", Name, 10);
    hr = pWait(CWMO_DISPATCH_WINDOW_MESSAGES, 0, 1, &Events[1], &Index);
    ok(hr == CO_E_NOT_SUPPORTED, "%s: dispatching messages without calls: 0x%lx\n", Name, hr);

    for (i = 0; i < CWMO_MAX_HANDLES; i++)
        ResetEvent(Events[i]);
    SetEvent(Events[CWMO_MAX_HANDLES - 1]);
    trace("%s: wait %d\n", Name, 11);
    hr = pWait(CWMO_DEFAULT, 0, CWMO_MAX_HANDLES, Events, &Index);
    ok(hr == S_OK && Index == CWMO_MAX_HANDLES - 1, "%s: last of %u handles: 0x%lx, index %lu\n",
       Name, CWMO_MAX_HANDLES, hr, Index);

    CloseHandle(Events[0]);
    Events[0] = CreateEventW(NULL, FALSE, TRUE, NULL);
    trace("%s: wait %d\n", Name, 12);
    hr = pWait(CWMO_DEFAULT, 0, 1, Events, &Index);
    ok(hr == S_OK && Index == 0, "%s: auto-reset event: 0x%lx\n", Name, hr);
    trace("%s: wait %d\n", Name, 13);
    hr = pWait(CWMO_DEFAULT, 0, 1, Events, &Index);
    ok(hr == RPC_S_CALLPENDING, "%s: auto-reset event was not reset by the wait: 0x%lx\n", Name, hr);

    for (i = 0; i < ARRAYSIZE(Events); i++)
        CloseHandle(Events[i]);
}

START_TEST(CoWaitForMultipleObjects)
{
    pWait = (PFN_WAIT)GetProcAddress(GetModuleHandleW(L"combase.dll") ? GetModuleHandleW(L"combase.dll") : LoadLibraryW(L"combase.dll"),
                                     "CoWaitForMultipleObjects");
    ok(pWait != NULL, "combase does not export CoWaitForMultipleObjects\n");
    if (!pWait)
        return;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    TestApartment("STA");
    CoUninitialize();
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    TestApartment("MTA");
    CoUninitialize();
}
