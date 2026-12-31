/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the network providers are loaded by the first call and not with mpr.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnetwk.h>
#include "../include/waitlimit.h"

typedef DWORD (WINAPI *GET_PROVIDER_NAME)(DWORD, LPWSTR, LPDWORD);

typedef struct _FIRST_CALL
{
    HANDLE Start;
    GET_PROVIDER_NAME GetProviderName;
    DWORD Error;
    WCHAR Name[64];
} FIRST_CALL;

static DWORD WINAPI FirstCall(PVOID Parameter)
{
    FIRST_CALL *Call = Parameter;
    DWORD Size = ARRAYSIZE(Call->Name);

    WaitForSingleObject(Call->Start, INFINITE);
    Call->Error = Call->GetProviderName(WNNC_NET_LANMAN, Call->Name, &Size);
    return 0;
}

START_TEST(WNetProviderLoad)
{
    HANDLE Threads[8];
    FIRST_CALL Calls[ARRAYSIZE(Threads)];
    GET_PROVIDER_NAME GetProviderName;
    HANDLE Start;
    HMODULE Mpr;
    UINT i;

    ok(GetModuleHandleW(L"mpr") == NULL, "mpr is already there\n");
    ok(GetModuleHandleW(L"ntlanman") == NULL, "The provider is there before mpr\n");
    Mpr = LoadLibraryW(L"mpr");
    ok(Mpr != NULL, "LoadLibraryW failed with error %lu\n", GetLastError());
    if (!Mpr)
        return;
    ok(GetModuleHandleW(L"ntlanman") == NULL, "The provider comes with mpr\n");
    GetProviderName = (GET_PROVIDER_NAME)GetProcAddress(Mpr, "WNetGetProviderNameW");
    Start = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(GetProviderName != NULL && Start != NULL, "no function or no event\n");
    if (!GetProviderName || !Start)
        return;

    ZeroMemory(Calls, sizeof(Calls));
    for (i = 0; i < ARRAYSIZE(Threads); i++)
    {
        Calls[i].Start = Start;
        Calls[i].GetProviderName = GetProviderName;
        Threads[i] = CreateThread(NULL, 0, FirstCall, &Calls[i], 0, NULL);
        ok(Threads[i] != NULL, "CreateThread failed with error %lu\n", GetLastError());
    }
    SetEvent(Start);
    for (i = 0; i < ARRAYSIZE(Threads); i++)
    {
        if (!Threads[i])
            continue;
        AwaitThread(Threads[i]);
        CloseHandle(Threads[i]);
        ok(Calls[i].Error == NO_ERROR, "%u: error %lu\n", i, Calls[i].Error);
        ok(!wcscmp(Calls[i].Name, L"Microsoft Windows Network"), "%u: \"%ls\"\n", i, Calls[i].Name);
    }
    CloseHandle(Start);
    FreeLibrary(Mpr);
}
