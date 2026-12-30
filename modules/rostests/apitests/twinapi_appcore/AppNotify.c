/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the app state change notifications of twinapi.appcore.dll
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <ndk/rtlfuncs.h>
#include <pseh/pseh2.h>
#include <appnotify.h>

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x1234)

static LONG Calls;

static VOID Routine(BOOLEAN Value, PVOID Context)
{
    InterlockedIncrement(&Calls);
}

START_TEST(AppNotify)
{
    static const WCHAR *const Sets[] = { L"api-ms-win-core-psm-appnotify-l1-1-0.dll", L"api-ms-win-core-psm-appnotify-l1-1-1.dll" };
    ULONG (NTAPI *RegisterState)(PAPPSTATE_CHANGE_ROUTINE, PVOID, PAPPSTATE_REGISTRATION *);
    VOID (NTAPI *UnregisterState)(PAPPSTATE_REGISTRATION);
    ULONG (NTAPI *RegisterConstrained)(PAPPCONSTRAIN_CHANGE_ROUTINE, PVOID, PAPPCONSTRAIN_REGISTRATION *);
    VOID (NTAPI *UnregisterConstrained)(PAPPCONSTRAIN_REGISTRATION);
    PAPPSTATE_REGISTRATION First = UNTOUCHED, Second = UNTOUCHED;
    PAPPCONSTRAIN_REGISTRATION Constrained = UNTOUCHED;
    HMODULE Module = LoadLibraryW(L"twinapi.appcore.dll");
    ULONG Index;

    ok(Module != NULL, "twinapi.appcore.dll: error %lu\n", GetLastError());
    for (Index = 0; Index < RTL_NUMBER_OF(Sets); ++Index)
    {
        HMODULE Host = LoadLibraryW(Sets[Index]);

        ok(Host != NULL && Host == Module, "%ls is %p, expected %p\n", Sets[Index], Host, Module);
    }
    RegisterState = (PVOID)GetProcAddress(Module, "RegisterAppStateChangeNotification");
    UnregisterState = (PVOID)GetProcAddress(Module, "UnregisterAppStateChangeNotification");
    RegisterConstrained = (PVOID)GetProcAddress(Module, "RegisterAppConstrainedChangeNotification");
    UnregisterConstrained = (PVOID)GetProcAddress(Module, "UnregisterAppConstrainedChangeNotification");
    ok(RegisterState != NULL, "No RegisterAppStateChangeNotification\n");
    ok(UnregisterState != NULL, "No UnregisterAppStateChangeNotification\n");
    ok(RegisterConstrained != NULL, "No RegisterAppConstrainedChangeNotification\n");
    ok(UnregisterConstrained != NULL, "No UnregisterAppConstrainedChangeNotification\n");
    if (!RegisterState || !UnregisterState || !RegisterConstrained || !UnregisterConstrained)
        return;

    ok_eq_ulong(RegisterState(Routine, &Calls, &First), (ULONG)ERROR_SUCCESS);
    ok_eq_ulong(RegisterState(Routine, &Calls, &Second), (ULONG)ERROR_SUCCESS);
    ok(First != NULL && First != UNTOUCHED, "First registration is %p\n", First);
    ok(Second != NULL && Second != UNTOUCHED, "Second registration is %p\n", Second);
    ok(First != Second, "Both registrations are %p\n", First);
    UnregisterState(First);
    UnregisterState(Second);
    First = UNTOUCHED;
    ok_eq_ulong(RegisterState(NULL, NULL, &First), (ULONG)ERROR_SUCCESS);
    ok(First != NULL && First != UNTOUCHED, "Registration without a routine is %p\n", First);
    UnregisterState(First);
    StartSeh()
        RegisterState(Routine, NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        UnregisterState(NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);

    ok_eq_ulong(RegisterConstrained(Routine, &Calls, &Constrained), (ULONG)ERROR_SUCCESS);
    ok_eq_pointer(Constrained, UNTOUCHED);
    UnregisterConstrained(Constrained);
    ok_eq_ulong(RegisterConstrained(NULL, NULL, &Constrained), (ULONG)ERROR_SUCCESS);
    ok_eq_pointer(Constrained, UNTOUCHED);
    ok_eq_ulong(RegisterConstrained(NULL, NULL, NULL), (ULONG)ERROR_SUCCESS);
    UnregisterConstrained(NULL);
    ok_eq_long(Calls, 0L);
}
