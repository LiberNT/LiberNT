/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that avrt refuses thread ordering groups
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>

#include <windef.h>
#include <winbase.h>
#include <avrt.h>
#include <pseh/pseh2.h>

static BOOL (WINAPI *pAvRtCreateThreadOrderingGroup)(PHANDLE, PLARGE_INTEGER, GUID *, PLARGE_INTEGER);
static BOOL (WINAPI *pAvRtCreateThreadOrderingGroupExA)(PHANDLE, PLARGE_INTEGER, GUID *, PLARGE_INTEGER, LPCSTR);
static BOOL (WINAPI *pAvRtCreateThreadOrderingGroupExW)(PHANDLE, PLARGE_INTEGER, GUID *, PLARGE_INTEGER, LPCWSTR);
static BOOL (WINAPI *pAvRtJoinThreadOrderingGroup)(PHANDLE, GUID *, BOOL);
static BOOL (WINAPI *pAvRtWaitOnThreadOrderingGroup)(HANDLE);
static BOOL (WINAPI *pAvRtLeaveThreadOrderingGroup)(HANDLE);
static BOOL (WINAPI *pAvRtDeleteThreadOrderingGroup)(HANDLE);

#define ok_refused(Call) \
    do \
    { \
        DWORD Exception = 0; \
        DWORD Error = 0; \
        BOOL Ret = TRUE; \
        SetLastError(0xdeadbeef); \
        _SEH2_TRY \
        { \
            Ret = (Call); \
            Error = GetLastError(); \
        } \
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) \
        { \
            Exception = _SEH2_GetExceptionCode(); \
        } \
        _SEH2_END; \
        ok(Exception == 0 && Ret == FALSE && Error == ERROR_SERVICE_DISABLED, \
           "%s: exception 0x%lx, returned %d, error %lu\n", #Call, Exception, Ret, Error); \
    } while (0)

static VOID
TestCreate(VOID)
{
    static const GUID Original = { 0x7d1f3b52, 0x94c6, 0x4e0a, { 0x8b, 0x21, 0x5c, 0x3e, 0x6f, 0x70, 0x19, 0xad } };
    static const GUID Null;
    HANDLE Context = (HANDLE)0x5a5a;
    LARGE_INTEGER Period, Timeout;
    GUID Guid = Original, NullGuid = Null;

    Period.QuadPart = 100000;
    Timeout.QuadPart = 1000000;

    ok_refused(pAvRtCreateThreadOrderingGroup(&Context, &Period, &Guid, &Timeout));
    ok_refused(pAvRtCreateThreadOrderingGroup(&Context, &Period, &NullGuid, &Timeout));
    ok_refused(pAvRtCreateThreadOrderingGroup(&Context, &Period, &Guid, NULL));
    ok_refused(pAvRtCreateThreadOrderingGroup(&Context, &Period, &Guid, THREAD_ORDER_GROUP_INFINITE_TIMEOUT));
    ok_refused(pAvRtCreateThreadOrderingGroup(NULL, NULL, NULL, NULL));

    ok_refused(pAvRtCreateThreadOrderingGroupExA(&Context, &Period, &Guid, &Timeout, "Pro Audio"));
    ok_refused(pAvRtCreateThreadOrderingGroupExA(&Context, &Period, &Guid, &Timeout, "No Such Task"));
    ok_refused(pAvRtCreateThreadOrderingGroupExA(NULL, NULL, NULL, NULL, NULL));

    ok_refused(pAvRtCreateThreadOrderingGroupExW(&Context, &Period, &Guid, &Timeout, L"Pro Audio"));
    ok_refused(pAvRtCreateThreadOrderingGroupExW(&Context, &Period, &Guid, &Timeout, L"No Such Task"));
    ok_refused(pAvRtCreateThreadOrderingGroupExW(NULL, NULL, NULL, NULL, NULL));

    Period.QuadPart = 0;
    ok_refused(pAvRtCreateThreadOrderingGroup(&Context, &Period, &Guid, &Timeout));
    ok_refused(pAvRtJoinThreadOrderingGroup(&Context, &Guid, FALSE));
    ok_refused(pAvRtJoinThreadOrderingGroup(&Context, &Guid, TRUE));
    ok_refused(pAvRtJoinThreadOrderingGroup(NULL, NULL, FALSE));

    ok_ptr(Context, (HANDLE)0x5a5a);
    ok(!memcmp(&Guid, &Original, sizeof(Guid)), "the group identifier changed\n");
    ok(!memcmp(&NullGuid, &Null, sizeof(NullGuid)), "a group identifier was generated\n");
}

static VOID
TestContext(
    _In_ PCSTR Name,
    _In_ HANDLE Context)
{
    winetest_push_context("%s", Name);
    ok_refused(pAvRtWaitOnThreadOrderingGroup(Context));
    ok_refused(pAvRtLeaveThreadOrderingGroup(Context));
    ok_refused(pAvRtDeleteThreadOrderingGroup(Context));
    winetest_pop_context();
}

START_TEST(ThreadOrderingGroup)
{
    HMODULE Avrt = LoadLibraryW(L"avrt.dll");
    HANDLE Event;
    DWORD Flags;

    ok(Avrt != NULL, "avrt.dll not loaded: %lu\n", GetLastError());
    if (!Avrt)
        return;
    pAvRtCreateThreadOrderingGroup = (PVOID)GetProcAddress(Avrt, "AvRtCreateThreadOrderingGroup");
    pAvRtCreateThreadOrderingGroupExA = (PVOID)GetProcAddress(Avrt, "AvRtCreateThreadOrderingGroupExA");
    pAvRtCreateThreadOrderingGroupExW = (PVOID)GetProcAddress(Avrt, "AvRtCreateThreadOrderingGroupExW");
    pAvRtJoinThreadOrderingGroup = (PVOID)GetProcAddress(Avrt, "AvRtJoinThreadOrderingGroup");
    pAvRtWaitOnThreadOrderingGroup = (PVOID)GetProcAddress(Avrt, "AvRtWaitOnThreadOrderingGroup");
    pAvRtLeaveThreadOrderingGroup = (PVOID)GetProcAddress(Avrt, "AvRtLeaveThreadOrderingGroup");
    pAvRtDeleteThreadOrderingGroup = (PVOID)GetProcAddress(Avrt, "AvRtDeleteThreadOrderingGroup");
    if (!pAvRtCreateThreadOrderingGroup || !pAvRtCreateThreadOrderingGroupExA || !pAvRtCreateThreadOrderingGroupExW ||
        !pAvRtJoinThreadOrderingGroup || !pAvRtWaitOnThreadOrderingGroup || !pAvRtLeaveThreadOrderingGroup ||
        !pAvRtDeleteThreadOrderingGroup)
    {
        ok(0, "avrt export missing\n");
        FreeLibrary(Avrt);
        return;
    }

    TestCreate();
    TestContext("NULL", NULL);
    TestContext("INVALID_HANDLE_VALUE", INVALID_HANDLE_VALUE);

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "no event: %lu\n", GetLastError());
    if (Event != NULL)
    {
        TestContext("event", Event);
        ok(GetHandleInformation(Event, &Flags), "the event was closed: %lu\n", GetLastError());
        CloseHandle(Event);
    }

    FreeLibrary(Avrt);
}
