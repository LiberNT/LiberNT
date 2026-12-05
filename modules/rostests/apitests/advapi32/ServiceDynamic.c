/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test QueryServiceDynamicInformation and GetServiceDirectory inside a running service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define TEST_SERVICE L"LiberNTServiceDynamicTest"

typedef BOOL (WINAPI *PFN_QUERY_DYNAMIC)(SERVICE_STATUS_HANDLE, DWORD, PVOID *);
typedef DWORD (WINAPI *PFN_GET_DIRECTORY)(SERVICE_STATUS_HANDLE, SERVICE_DIRECTORY_TYPE, PWCHAR, DWORD, DWORD *);

typedef struct _SERVICE_RESULTS
{
    DWORD Magic;
    DWORD Stage;
    BOOL QueryResult;
    DWORD QueryError;
    DWORD StartReason;
    BOOL BadLevelResult;
    DWORD BadLevelError;
    BOOL NullOutResult;
    DWORD NullOutError;
    BOOL BadHandleResult;
    DWORD BadHandleError;
    DWORD DirectorySizeError;
    DWORD DirectoryRequired;
    DWORD DirectoryShortError;
    DWORD DirectoryShortRequired;
    DWORD DirectoryError;
    DWORD DirectoryLength;
    DWORD DirectoryAttributes;
    DWORD DirectoryBadTypeError;
    DWORD DirectoryBadHandleError;
    DWORD DirectoryNullRequiredError;
    WCHAR Directory[MAX_PATH];
} SERVICE_RESULTS, *PSERVICE_RESULTS;

static SERVICE_STATUS_HANDLE StatusHandle;
static WCHAR ResultPath[MAX_PATH];
static PCWSTR ServiceResultPath;

static void
SaveResults(PSERVICE_RESULTS Results)
{
    HANDLE File;
    DWORD Written;

    Results->Stage++;
    if (!ServiceResultPath)
        return;
    File = CreateFileW(ServiceResultPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Results, sizeof(*Results), &Written, NULL);
        CloseHandle(File);
    }
}

static DWORD WINAPI
ServiceHandler(DWORD Control, DWORD EventType, PVOID EventData, PVOID Context)
{
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);
    return Control == SERVICE_CONTROL_INTERROGATE ? NO_ERROR : ERROR_CALL_NOT_IMPLEMENTED;
}

static void
SetState(DWORD State)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, State, 0, NO_ERROR, 0, 0, 0 };
    SetServiceStatus(StatusHandle, &Status);
}

static void
CollectResults(PSERVICE_RESULTS Results)
{
    HMODULE Sechost = LoadLibraryW(L"sechost.dll");
    PFN_QUERY_DYNAMIC Query = (PFN_QUERY_DYNAMIC)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "QueryServiceDynamicInformation");
    PFN_GET_DIRECTORY Directory = Sechost ? (PFN_GET_DIRECTORY)GetProcAddress(Sechost, "GetServiceDirectory") : NULL;
    PSERVICE_START_REASON Reason = NULL;
    PVOID Unused = NULL;
    WCHAR Short[4];
    DWORD Required;

    Results->Magic = 0x5d1;
    SaveResults(Results);
    if (Query)
    {
        SetLastError(0xdeadbeef);
        Results->QueryResult = Query(StatusHandle, SERVICE_DYNAMIC_INFORMATION_LEVEL_START_REASON, (PVOID *)&Reason);
        Results->QueryError = GetLastError();
        if (Results->QueryResult && Reason)
        {
            Results->StartReason = Reason->dwReason;
            LocalFree(Reason);
        }
        SaveResults(Results);
        SetLastError(0xdeadbeef);
        Results->BadLevelResult = Query(StatusHandle, 2, &Unused);
        Results->BadLevelError = GetLastError();
        SaveResults(Results);
        SetLastError(0xdeadbeef);
        Results->NullOutResult = Query(StatusHandle, SERVICE_DYNAMIC_INFORMATION_LEVEL_START_REASON, NULL);
        Results->NullOutError = GetLastError();
        SaveResults(Results);
        SetLastError(0xdeadbeef);
        Results->BadHandleResult = Query((SERVICE_STATUS_HANDLE)(ULONG_PTR)0x7777, SERVICE_DYNAMIC_INFORMATION_LEVEL_START_REASON, &Unused);
        Results->BadHandleError = GetLastError();
        SaveResults(Results);
    }
    if (Directory)
    {
        Results->DirectoryRequired = 0xdeadbeef;
        Results->DirectorySizeError = Directory(StatusHandle, ServiceDirectoryPersistentState, NULL, 0, &Results->DirectoryRequired);
        SaveResults(Results);
        Results->DirectoryShortRequired = 0xdeadbeef;
        Results->DirectoryShortError = Directory(StatusHandle, ServiceDirectoryPersistentState, Short, ARRAYSIZE(Short),
                                                 &Results->DirectoryShortRequired);
        SaveResults(Results);
        Required = 0;
        Results->DirectoryError = Directory(StatusHandle, ServiceDirectoryPersistentState, Results->Directory,
                                            ARRAYSIZE(Results->Directory), &Required);
        Results->DirectoryLength = Required;
        Results->DirectoryAttributes = GetFileAttributesW(Results->Directory);
        SaveResults(Results);
        Required = 0;
        Results->DirectoryBadTypeError = Directory(StatusHandle, ServiceDirectoryTypeMax, Short, ARRAYSIZE(Short), &Required);
        SaveResults(Results);
        Results->DirectoryBadHandleError = Directory((SERVICE_STATUS_HANDLE)(ULONG_PTR)0x7777, ServiceDirectoryPersistentState,
                                                     Short, ARRAYSIZE(Short), &Required);
        SaveResults(Results);
        Results->DirectoryNullRequiredError = Directory(StatusHandle, ServiceDirectoryPersistentState, Short, ARRAYSIZE(Short), NULL);
        SaveResults(Results);
    }
}

static void WINAPI
ServiceMain(DWORD Argc, PWSTR *Argv)
{
    SERVICE_RESULTS Results;

    StatusHandle = RegisterServiceCtrlHandlerExW(TEST_SERVICE, ServiceHandler, NULL);
    if (!StatusHandle)
        return;
    SetState(SERVICE_RUNNING);

    ZeroMemory(&Results, sizeof(Results));
    if (Argc >= 2)
        ServiceResultPath = Argv[1];
    CollectResults(&Results);
    SaveResults(&Results);
    SetState(SERVICE_STOPPED);
}

static void
RunService(void)
{
    SERVICE_TABLE_ENTRYW Table[] = { { (PWSTR)TEST_SERVICE, ServiceMain }, { NULL, NULL } };

    StartServiceCtrlDispatcherW(Table);
}

static BOOL
WaitStopped(SC_HANDLE Service)
{
    SERVICE_STATUS Status;
    DWORD Index;

    for (Index = 0; Index < 200; Index++)
    {
        if (!QueryServiceStatus(Service, &Status))
            return FALSE;
        if (Status.dwCurrentState == SERVICE_STOPPED)
            return TRUE;
        Sleep(50);
    }
    return FALSE;
}

static void
TestInService(void)
{
    WCHAR Module[MAX_PATH], Command[MAX_PATH * 2], Expected[MAX_PATH];
    PCWSTR Arguments[1];
    SERVICE_RESULTS Results;
    SC_HANDLE Manager, Service;
    HANDLE File;
    DWORD Read = 0, Length;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("creating a service needs administrator rights (%lu)\n", GetLastError());
        return;
    }
    Service = OpenServiceW(Manager, TEST_SERVICE, DELETE);
    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    lstrcpyW(Command, L"\"");
    lstrcatW(Command, Module);
    lstrcatW(Command, L"\" ServiceDynamic service");
    Service = CreateServiceW(Manager, TEST_SERVICE, TEST_SERVICE, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    if (!Service)
    {
        CloseServiceHandle(Manager);
        return;
    }

    GetTempPathW(ARRAYSIZE(ResultPath), ResultPath);
    lstrcatW(ResultPath, L"LiberNTServiceDynamic.bin");
    DeleteFileW(ResultPath);
    Arguments[0] = ResultPath;
    ok(StartServiceW(Service, 1, Arguments), "StartServiceW failed: %lu\n", GetLastError());
    ok(WaitStopped(Service), "the service did not stop\n");

    ZeroMemory(&Results, sizeof(Results));
    File = CreateFileW(ResultPath, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "the service wrote no results: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ReadFile(File, &Results, sizeof(Results), &Read, NULL);
        CloseHandle(File);
        DeleteFileW(ResultPath);
    }
    ok(Read == sizeof(Results) && Results.Magic == 0x5d1, "results %lu bytes, magic %lx\n", Read, Results.Magic);
    ok(Results.Stage == 12, "the service stopped at stage %lu\n", Results.Stage);

    if (Results.Magic == 0x5d1)
    {
        ok(Results.QueryResult, "QueryServiceDynamicInformation failed: %lu\n", Results.QueryError);
        ok(Results.StartReason == SERVICE_START_REASON_DEMAND, "start reason 0x%lx\n", Results.StartReason);
        ok(!Results.BadLevelResult && Results.BadLevelError == ERROR_INVALID_PARAMETER, "an unknown level: %d %lu\n",
           Results.BadLevelResult, Results.BadLevelError);
        ok(!Results.NullOutResult && Results.NullOutError == ERROR_INVALID_PARAMETER, "a NULL output: %d %lu\n",
           Results.NullOutResult, Results.NullOutError);
        ok(!Results.BadHandleResult && Results.BadHandleError == ERROR_SERVICE_NOT_IN_EXE, "a bogus status handle: %d %lu\n",
           Results.BadHandleResult, Results.BadHandleError);

        trace("service directory %ls, required %lu, attributes 0x%lx\n", Results.Directory, Results.DirectoryLength,
              Results.DirectoryAttributes);
        GetWindowsDirectoryW(Expected, ARRAYSIZE(Expected));
        lstrcatW(Expected, L"\\ServiceState\\" TEST_SERVICE L"\\Data");
        Length = lstrlenW(Expected);
        ok(Results.DirectoryError == ERROR_SUCCESS, "GetServiceDirectory: %lu\n", Results.DirectoryError);
        ok(Results.DirectoryAttributes != INVALID_FILE_ATTRIBUTES && (Results.DirectoryAttributes & FILE_ATTRIBUTE_DIRECTORY),
           "the service directory does not exist: 0x%lx\n", Results.DirectoryAttributes);
        ok(!lstrcmpiW(Results.Directory, Expected), "service directory %ls, expected %ls\n", Results.Directory, Expected);
        ok(Results.DirectoryLength == Length + 1, "required length %lu, expected %lu\n", Results.DirectoryLength, Length + 1);
        ok(Results.DirectorySizeError == ERROR_INSUFFICIENT_BUFFER && Results.DirectoryRequired == Length + 1,
           "size query: %lu, required %lu\n", Results.DirectorySizeError, Results.DirectoryRequired);
        ok(Results.DirectoryShortError == ERROR_INSUFFICIENT_BUFFER && Results.DirectoryShortRequired == Length + 1,
           "short buffer: %lu, required %lu\n", Results.DirectoryShortError, Results.DirectoryShortRequired);
        ok(Results.DirectoryBadTypeError == ERROR_INVALID_PARAMETER, "an unknown directory type: %lu\n", Results.DirectoryBadTypeError);
        ok(Results.DirectoryBadHandleError == ERROR_INVALID_HANDLE, "a bogus status handle: %lu\n", Results.DirectoryBadHandleError);
        ok(Results.DirectoryNullRequiredError == ERROR_INVALID_PARAMETER, "a NULL required length: %lu\n",
           Results.DirectoryNullRequiredError);
    }

    DeleteService(Service);
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}

START_TEST(ServiceDynamic)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);
    PFN_QUERY_DYNAMIC Query;

    if (argc >= 3 && !strcmp(argv[2], "service"))
    {
        RunService();
        return;
    }

    Query = (PFN_QUERY_DYNAMIC)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "QueryServiceDynamicInformation");
    ok(Query != NULL, "advapi32 does not export QueryServiceDynamicInformation\n");
    ok(GetProcAddress(LoadLibraryW(L"sechost.dll"), "GetServiceDirectory") != NULL, "sechost does not export GetServiceDirectory\n");
    ok(GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "GetServiceDirectory") == NULL, "advapi32 exports GetServiceDirectory by name\n");
    TestInService();
}
