/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Open, query and close a registered minifilter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winsvc.h>
#include <fltuser.h>
#include <strsafe.h>

static void TestMissing(PCWSTR Name)
{
    HFILTER Filter = NULL;
    HRESULT hr = FilterCreate(Name, &Filter);

    ok_hex(hr, ERROR_FLT_FILTER_NOT_FOUND);
    ok_ptr(Filter, INVALID_HANDLE_VALUE);
    if (SUCCEEDED(hr))
        FilterClose(Filter);
}

static void TestRegistered(PCWSTR Name)
{
    WCHAR Lower[FILTER_NAME_MAX_CHARS + 1];
    union
    {
        FILTER_FULL_INFORMATION Info;
        BYTE Data[sizeof(FILTER_FULL_INFORMATION) + FILTER_NAME_MAX_BYTES];
    } Buffer;
    DWORD NameBytes = lstrlenW(Name) * sizeof(WCHAR);
    DWORD Size = FIELD_OFFSET(FILTER_FULL_INFORMATION, FilterNameBuffer) + NameBytes;
    DWORD Bytes;
    HFILTER First = INVALID_HANDLE_VALUE, Second = INVALID_HANDLE_VALUE;
    HRESULT hr;

    lstrcpyW(Lower, Name);
    _wcslwr(Lower);
    hr = FilterCreate(Lower, &First);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ok(First != NULL && First != INVALID_HANDLE_VALUE, "Invalid filter handle %p\n", First);
    hr = FilterCreate(Name, &Second);
    ok_hex(hr, S_OK);
    ok_hex(FilterClose(First), S_OK);
    if (FAILED(hr))
        return;

    Bytes = 0;
    hr = FilterGetInformation(Second, FilterFullInformation, NULL, 0, &Bytes);
    ok_hex(hr, HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
    ok_long(Bytes, Size);

    Bytes = 0;
    memset(&Buffer, 0xcc, sizeof(Buffer));
    hr = FilterGetInformation(Second, FilterFullInformation, &Buffer, Size - 1, &Bytes);
    ok_hex(hr, HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
    ok_long(Bytes, Size);

    hr = FilterGetInformation(Second, (FILTER_INFORMATION_CLASS)-1, &Buffer, sizeof(Buffer), &Bytes);
    ok_hex(hr, E_INVALIDARG);
    ok_long(Bytes, 0);

    hr = FilterGetInformation(Second, FilterFullInformation, &Buffer, Size, &Bytes);
    ok_hex(hr, S_OK);
    ok_long(Bytes, Size);
    ok_long(Buffer.Info.NextEntryOffset, 0);
    ok_long(Buffer.Info.FilterNameLength, NameBytes);
    ok(!memcmp(Buffer.Info.FilterNameBuffer, Name, NameBytes), "Wrong registered name\n");
    ok_int(Buffer.Data[Size], 0xcc);
    ok_hex(FilterClose(Second), S_OK);
}

START_TEST(FilterCreate)
{
    static const WCHAR TestName[] = L"FltApiTest";
    WCHAR Path[MAX_PATH];
    SERVICE_STATUS Status;
    SC_HANDLE Manager, Service;
    UINT Length;

    TestMissing(L"LntMissingFilter");
    TestMissing(L"");

    Length = GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    if (!Length || Length >= ARRAYSIZE(Path) ||
        FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\bin\\fltstabshim_drv.sys")) ||
        GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        TestRegistered(L"FileInfo");
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("Creating the test minifilter requires elevation, error %lu\n", GetLastError());
        return;
    }
    Service = CreateServiceW(Manager, TestName, NULL, SERVICE_START | SERVICE_STOP | DELETE,
                             SERVICE_FILE_SYSTEM_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                             Path, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateService failed, error %lu\n", GetLastError());
    if (Service)
    {
        if (StartServiceW(Service, 0, NULL))
        {
            TestRegistered(TestName);
            ok(ControlService(Service, SERVICE_CONTROL_STOP, &Status), "Stop failed, error %lu\n", GetLastError());
            TestMissing(TestName);
        }
        else
            ok(0, "StartService failed, error %lu\n", GetLastError());
        ok(DeleteService(Service), "DeleteService failed, error %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}

const struct test winetest_testlist[] =
{
    { "FilterCreate", func_FilterCreate },
    { 0, 0 }
};
