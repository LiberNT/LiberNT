/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test that esent calls made without an instance or a session return a result
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <pseh/pseh2.h>

typedef LONG JET_ERR;
typedef ULONG_PTR JET_API_PTR;

#define JET_errSuccess 0
#define JET_errFeatureNotAvailable (-1001)
#define JET_paramDatabasePageSize 64

static HMODULE Esent;

static FARPROC
Find(PCSTR Name)
{
    FARPROC Function = GetProcAddress(Esent, Name);

    ok(Function != NULL, "%s is not exported\n", Name);
    return Function;
}

static VOID
CheckResult(PCSTR Name, DWORD Exception, JET_ERR Error)
{
    ok(Exception == 0, "%s raised exception %lx\n", Name, Exception);
    if (!Exception)
        ok(Error == JET_errSuccess || Error == JET_errFeatureNotAvailable, "%s returned %ld\n", Name, Error);
}

static VOID
TestCreate(PCSTR Name, BOOL Second, LPCVOID InstanceName)
{
    JET_ERR (WINAPI *Create)(JET_API_PTR *, LPCVOID) = (PVOID)Find(Name);
    JET_ERR (WINAPI *Create2)(JET_API_PTR *, LPCVOID, LPCVOID, ULONG) = (PVOID)Create;
    JET_ERR (WINAPI *Term)(JET_API_PTR) = (PVOID)Find("JetTerm");
    JET_API_PTR Instance = 0;
    JET_ERR Error = 1;
    DWORD Exception = 0;

    if (!Create || !Term)
        return;
    _SEH2_TRY
    {
        Error = Second ? Create2(&Instance, InstanceName, InstanceName, 0) : Create(&Instance, InstanceName);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CheckResult(Name, Exception, Error);
    if (!Exception && Error == JET_errSuccess)
        Term(Instance);
}

static VOID
TestGetParameter(PCSTR Name)
{
    JET_ERR (WINAPI *Get)(JET_API_PTR, JET_API_PTR, ULONG, JET_API_PTR *, PVOID, ULONG) = (PVOID)Find(Name);
    JET_API_PTR Value = 0;
    JET_ERR Error = 1;
    DWORD Exception = 0;

    if (!Get)
        return;
    _SEH2_TRY
    {
        Error = Get(0, 0, JET_paramDatabasePageSize, &Value, NULL, 0);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CheckResult(Name, Exception, Error);
}

static VOID
TestSetParameter(PCSTR Name)
{
    JET_ERR (WINAPI *Set)(JET_API_PTR *, JET_API_PTR, ULONG, JET_API_PTR, LPCVOID) = (PVOID)Find(Name);
    JET_ERR Error = 1;
    DWORD Exception = 0;

    if (!Set)
        return;
    _SEH2_TRY
    {
        Error = Set(NULL, 0, JET_paramDatabasePageSize, 8192, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CheckResult(Name, Exception, Error);
}

static VOID
TestInstanceInfo(PCSTR Name)
{
    JET_ERR (WINAPI *Info)(ULONG *, PVOID *) = (PVOID)Find(Name);
    JET_ERR (WINAPI *Free)(PVOID) = (PVOID)GetProcAddress(Esent, "JetFreeBuffer");
    ULONG Count = 0;
    PVOID Buffer = NULL;
    JET_ERR Error = 1;
    DWORD Exception = 0;

    if (!Info)
        return;
    _SEH2_TRY
    {
        Error = Info(&Count, &Buffer);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CheckResult(Name, Exception, Error);
    if (!Exception && Error == JET_errSuccess && Buffer && Free)
        Free(Buffer);
}

static VOID
TestNoSession(PCSTR Name, ULONG_PTR Second, ULONG_PTR Third, ULONG_PTR Fourth, ULONG_PTR Fifth, ULONG Count)
{
    FARPROC Function = Find(Name);
    JET_ERR Error = 1;
    DWORD Exception = 0;

    if (!Function)
        return;
    _SEH2_TRY
    {
        switch (Count)
        {
            case 1:
                Error = ((JET_ERR (WINAPI *)(ULONG_PTR))(PVOID)Function)(0);
                break;
            case 2:
                Error = ((JET_ERR (WINAPI *)(ULONG_PTR, ULONG_PTR))(PVOID)Function)(0, Second);
                break;
            case 3:
                Error = ((JET_ERR (WINAPI *)(ULONG_PTR, ULONG_PTR, ULONG_PTR))(PVOID)Function)(0, Second, Third);
                break;
            case 4:
                Error = ((JET_ERR (WINAPI *)(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR))(PVOID)Function)
                            (0, Second, Third, Fourth);
                break;
            case 5:
                Error = ((JET_ERR (WINAPI *)(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR))(PVOID)Function)
                            (0, Second, Third, Fourth, Fifth);
                break;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Exception == 0, "%s raised exception %lx\n", Name, Exception);
    if (!Exception)
        ok(Error < 0, "%s returned %ld\n", Name, Error);
    if (winetest_debug > 1)
        trace("%s: exception %lx error %ld\n", Name, Exception, Error);
}

START_TEST(InstanceCalls)
{
    ULONG_PTR Session = 0;
    ULONG Output = 0;

    Esent = LoadLibraryW(L"esent.dll");
    if (!Esent)
    {
        skip("esent.dll is not available: %lu\n", GetLastError());
        return;
    }

    TestGetParameter("JetGetSystemParameter");
    TestGetParameter("JetGetSystemParameterA");
    TestGetParameter("JetGetSystemParameterW");
    TestSetParameter("JetSetSystemParameter");
    TestSetParameter("JetSetSystemParameterA");
    TestSetParameter("JetSetSystemParameterW");
    TestInstanceInfo("JetGetInstanceInfo");
    TestInstanceInfo("JetGetInstanceInfoA");
    TestInstanceInfo("JetGetInstanceInfoW");
    TestCreate("JetCreateInstance", FALSE, "one");
    TestCreate("JetCreateInstanceA", FALSE, "two");
    TestCreate("JetCreateInstanceW", FALSE, L"three");
    TestCreate("JetCreateInstance2", TRUE, "four");
    TestCreate("JetCreateInstance2A", TRUE, "five");
    TestCreate("JetCreateInstance2W", TRUE, L"six");

    TestNoSession("JetBeginSession", (ULONG_PTR)&Session, 0, 0, 0, 4);
    TestNoSession("JetBeginSessionA", (ULONG_PTR)&Session, 0, 0, 0, 4);
    TestNoSession("JetBeginSessionW", (ULONG_PTR)&Session, 0, 0, 0, 4);
    TestNoSession("JetEndSession", 0, 0, 0, 0, 2);
    TestNoSession("JetBeginTransaction", 0, 0, 0, 0, 1);
    TestNoSession("JetBeginTransaction2", 0, 0, 0, 0, 2);
    TestNoSession("JetCommitTransaction", 0, 0, 0, 0, 2);
    TestNoSession("JetRollback", 0, 0, 0, 0, 2);
    TestNoSession("JetCloseDatabase", 0, 0, 0, 0, 3);
    TestNoSession("JetCloseTable", 0, 0, 0, 0, 2);
    TestNoSession("JetDetachDatabase", 0, 0, 0, 0, 2);
    TestNoSession("JetDetachDatabaseA", 0, 0, 0, 0, 2);
    TestNoSession("JetDetachDatabaseW", 0, 0, 0, 0, 2);
    TestNoSession("JetAttachDatabase", (ULONG_PTR)"none.edb", 0, 0, 0, 3);
    TestNoSession("JetAttachDatabaseA", (ULONG_PTR)"none.edb", 0, 0, 0, 3);
    TestNoSession("JetAttachDatabaseW", (ULONG_PTR)L"none.edb", 0, 0, 0, 3);
    TestNoSession("JetOpenDatabase", (ULONG_PTR)"none.edb", 0, (ULONG_PTR)&Output, 0, 5);
    TestNoSession("JetOpenDatabaseA", (ULONG_PTR)"none.edb", 0, (ULONG_PTR)&Output, 0, 5);
    TestNoSession("JetOpenDatabaseW", (ULONG_PTR)L"none.edb", 0, (ULONG_PTR)&Output, 0, 5);
    TestNoSession("JetCreateDatabase", (ULONG_PTR)"none.edb", 0, (ULONG_PTR)&Output, 0, 5);
    TestNoSession("JetCreateDatabaseA", (ULONG_PTR)"none.edb", 0, (ULONG_PTR)&Output, 0, 5);
    TestNoSession("JetCreateDatabaseW", (ULONG_PTR)L"none.edb", 0, (ULONG_PTR)&Output, 0, 5);
    TestNoSession("JetGetVersion", (ULONG_PTR)&Output, 0, 0, 0, 2);
    TestNoSession("JetIdle", 0, 0, 0, 0, 2);
    TestNoSession("JetMove", 0, 0, 0, 0, 4);
    TestNoSession("JetPrepareUpdate", 0, 0, 0, 0, 3);
    TestNoSession("JetDelete", 0, 0, 0, 0, 2);
    TestNoSession("JetTerm", 0, 0, 0, 0, 1);
    TestNoSession("JetTerm2", 0, 0, 0, 0, 2);
    FreeLibrary(Esent);
}
