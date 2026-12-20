/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test InstallApplication, UninstallApplication and EnumerateTraceGuids
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <appmgmt.h>
#include <wmistr.h>
#include <evntrace.h>
#include <evntprov.h>

static const GUID NullGuid;

static void
TestInstallApplication(void)
{
    INSTALLDATA Data;
    DWORD Status;

    Status = InstallApplication(NULL);
    if (Status == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        ok(UninstallApplication(NULL, 0) == ERROR_SERVICE_DOES_NOT_EXIST, "UninstallApplication without the service\n");
        skip("the application management service is not installed\n");
        return;
    }
    ok(Status == ERROR_INVALID_PARAMETER, "NULL data: %lu\n", Status);
    ZeroMemory(&Data, sizeof(Data));
    Data.Type = 0;
    Status = InstallApplication(&Data);
    ok(Status == ERROR_INVALID_PARAMETER, "type 0: %lu\n", Status);
    Data.Type = FILEEXT;
    Data.Spec.FileExt = NULL;
    Status = InstallApplication(&Data);
    ok(Status == ERROR_INVALID_PARAMETER, "a NULL extension: %lu\n", Status);
    Data.Spec.FileExt = L".lntnosuch";
    Status = InstallApplication(&Data);
    ok(Status != ERROR_SUCCESS, "an undeployed extension installed\n");
    trace("InstallApplication for an undeployed extension returned %lu\n", Status);
    Data.Type = APPNAME;
    Data.Spec.AppName.Name = L"LiberNT No Such Application";
    Status = InstallApplication(&Data);
    ok(Status != ERROR_SUCCESS, "an undeployed application installed\n");
    trace("InstallApplication for an undeployed application returned %lu\n", Status);

    Status = UninstallApplication(NULL, 0);
    ok(Status == ERROR_INVALID_PARAMETER, "UninstallApplication(NULL): %lu\n", Status);
    Status = UninstallApplication(L"{00000000-0000-0000-0000-000000000000}", ERROR_SUCCESS);
    trace("UninstallApplication returned %lu\n", Status);
}

static void
TestEnumerateTraceGuids(void)
{
    static const GUID TestProvider = { 0x5e1f3c2a, 0x7d41, 0x4b8e, { 0x9a, 0x0c, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x54 } };
    static TRACE_GUID_PROPERTIES Storage[2048];
    static PTRACE_GUID_PROPERTIES Array[2048];
    REGHANDLE Handle = 0;
    ULONG Count = 0, Status, i, Round, Listed;
    BOOL Found;

    for (i = 0; i < ARRAYSIZE(Array); i++) Array[i] = &Storage[i];
    ok(EventRegister(&TestProvider, NULL, NULL, &Handle) == ERROR_SUCCESS, "EventRegister failed\n");

    Status = EnumerateTraceGuids(Array, 0, &Count);
    ok(Status == ERROR_MORE_DATA && Count > 0, "a zero-length array: %lu, %lu\n", Status, Count);
    Status = EnumerateTraceGuids(NULL, 1, &Count);
    ok(Status == ERROR_INVALID_PARAMETER, "a NULL array: %lu\n", Status);

    Count = 0;
    Status = EnumerateTraceGuids(Array, 1, &Count);
    ok(Status == ERROR_SUCCESS || Status == ERROR_MORE_DATA, "a one-element array: %lu\n", Status);
    if (Status == ERROR_MORE_DATA)
        ok(Count > 1, "ERROR_MORE_DATA with %lu GUIDs\n", Count);

    Count = 0;
    Status = EnumerateTraceGuids(Array, ARRAYSIZE(Array), &Count);
    if (Status == ERROR_MORE_DATA)
    {
        skip("more than %u trace GUIDs are registered (%lu)\n", (unsigned)ARRAYSIZE(Array), Count);
        EventUnregister(Handle);
        return;
    }
    ok(Status == ERROR_SUCCESS, "EnumerateTraceGuids: %lu\n", Status);
    ok(Count > 0, "no trace GUIDs are registered\n");
    Found = FALSE;
    for (i = 0; i < Count && i < ARRAYSIZE(Array); i++)
    {
        ok(!IsEqualGUID(&Storage[i].Guid, &NullGuid), "GUID %lu is null\n", i);
        if (IsEqualGUID(&Storage[i].Guid, &TestProvider))
        {
            Found = TRUE;
            ok(!Storage[i].IsEnable, "the test provider is enabled\n");
        }
    }
    ok(Found, "the registered provider is not listed among %lu GUIDs\n", Count);
    trace("%lu trace GUIDs\n", Count);

    ok(EventUnregister(Handle) == ERROR_SUCCESS, "EventUnregister failed\n");
    Count = 0;
    Status = EnumerateTraceGuids(Array, ARRAYSIZE(Array), &Count);
    ok(Status == ERROR_SUCCESS, "EnumerateTraceGuids after EventUnregister: %lu\n", Status);
    Found = FALSE;
    for (i = 0; i < Count && i < ARRAYSIZE(Array); i++)
        Found |= IsEqualGUID(&Storage[i].Guid, &TestProvider);
    ok(!Found, "an unregistered provider is still listed\n");

    Listed = 0;
    for (Round = 0; Round < 200; Round++)
    {
        if (EventRegister(&TestProvider, NULL, NULL, &Handle) != ERROR_SUCCESS)
            break;
        EventUnregister(Handle);
        Count = 0;
        if (EnumerateTraceGuids(Array, ARRAYSIZE(Array), &Count) != ERROR_SUCCESS)
            break;
        for (i = 0; i < Count && i < ARRAYSIZE(Array); i++)
        {
            if (IsEqualGUID(&Storage[i].Guid, &TestProvider))
            {
                Listed++;
                break;
            }
        }
    }
    ok(Round == 200, "the register and unregister rounds stopped at %lu\n", Round);
    ok(Listed == 0, "an unregistered provider was listed in %lu of %lu rounds\n", Listed, Round);
}

START_TEST(InstallTraceGuids)
{
    TestInstallApplication();
    TestEnumerateTraceGuids();
}
