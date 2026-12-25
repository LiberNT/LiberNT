/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver key access and deletion order during forced INF removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#include <wctype.h>

#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winuser.h>
#include <setupapi.h>
#include <regstr.h>
#include <wine/unicode.h>

#define __SETUPAPI_PRIVATE_H
#define ARRAY_SIZE RTL_NUMBER_OF
#ifndef ASSERT
#define ASSERT assert
#endif
#include "dll/win32/setupapi/infusers.c"

static struct driver
{
    WCHAR Inf[MAX_PATH];
    BOOL DenyWrite;
    BOOL FailSet;
    BOOL Rebound;
    REGSAM Access;
    UINT WriteOpens;
} Drivers[2];

static DWORD LastError;
static int Lists, Keys, Checks, Failures;
static unsigned PackageDeletes, FileDeletes;
static BOOL HeldOpen, ReuseName;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %d: %s\n", __LINE__, #Condition); ++Failures; } } while (0)

DWORD WINAPI GetLastError(void)
{
    return LastError;
}

HDEVINFO WINAPI SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Parent, DWORD Flags)
{
    ++Lists;
    return (HDEVINFO)Drivers;
}

BOOL WINAPI SetupDiEnumDeviceInfo(HDEVINFO Set, DWORD Index, PSP_DEVINFO_DATA Data)
{
    if (Index >= ARRAY_SIZE(Drivers))
    {
        LastError = ERROR_NO_MORE_ITEMS;
        return FALSE;
    }
    Data->Reserved = (ULONG_PTR)&Drivers[Index];
    return TRUE;
}

BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO Set)
{
    --Lists;
    return TRUE;
}

HKEY WINAPI SetupDiOpenDevRegKey(HDEVINFO Set, PSP_DEVINFO_DATA Data, DWORD Scope, DWORD Profile, DWORD Type, REGSAM Access)
{
    struct driver *Driver = (struct driver *)Data->Reserved;

    if (Access & KEY_SET_VALUE)
    {
        ++Driver->WriteOpens;
        if (Driver->DenyWrite)
        {
            LastError = ERROR_ACCESS_DENIED;
            return INVALID_HANDLE_VALUE;
        }
        if (Driver->Rebound)
            wcscpy(Driver->Inf, L"oem9.inf");
    }
    Driver->Access = Access;
    ++Keys;
    return (HKEY)Driver;
}

LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    --Keys;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegQueryValueExW(HKEY Key, PCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    struct driver *Driver = (struct driver *)Key;
    DWORD Bytes = (wcslen(Driver->Inf) + 1) * sizeof(WCHAR);

    if (!(Driver->Access & KEY_QUERY_VALUE))
        return ERROR_ACCESS_DENIED;
    if (*Size < Bytes)
        return ERROR_MORE_DATA;
    *Size = Bytes;
    *Type = REG_SZ;
    memcpy(Data, Driver->Inf, Bytes);
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegSetValueExW(HKEY Key, PCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    struct driver *Driver = (struct driver *)Key;

    CHECK(PackageDeletes == 0);
    CHECK(FileDeletes == 0);
    if (!(Driver->Access & KEY_SET_VALUE))
        return ERROR_ACCESS_DENIED;
    if (Driver->FailSet)
        return ERROR_WRITE_FAULT;
    if (Size > sizeof(Driver->Inf) || Type != REG_SZ || _wcsicmp(Name, REGSTR_VAL_INFPATH) != 0)
        return ERROR_INVALID_DATA;
    memcpy(Driver->Inf, Data, Size);
    return ERROR_SUCCESS;
}

static const WCHAR Target[] = L"C:\\Windows\\inf\\oem1.inf";

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

UINT WINAPI GetWindowsDirectoryW(PWSTR Directory, UINT Capacity)
{
    static const WCHAR Root[] = L"C:\\Windows";

    CHECK(Capacity >= ARRAY_SIZE(Root));
    if (Capacity < ARRAY_SIZE(Root))
        return ARRAY_SIZE(Root);
    wcscpy(Directory, Root);
    return ARRAY_SIZE(Root) - 1;
}

DWORD WINAPI GetFileAttributesW(PCWSTR Path)
{
    CHECK(!wcscmp(Path, Target));
    return FILE_ATTRIBUTE_NORMAL;
}

VOID WINAPI GetNativeSystemInfo(LPSYSTEM_INFO Info)
{
    Info->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
}

static VOID SETUPAPI_DeleteDriverDatabasePackage(PCWSTR Name)
{
    CHECK(!wcscmp(Name, L"oem1.inf"));
    ++PackageDeletes;
}

static BOOL SETUPAPI_DeleteDriverStorePackage(PCWSTR Path)
{
    CHECK(!wcscmp(Path, Target));
    ++PackageDeletes;
    return TRUE;
}

BOOL WINAPI DeleteFileW(PCWSTR Path)
{
    CHECK(!wcscmp(Path, Target));
    CHECK(_wcsicmp(Drivers[0].Inf, L"oem1.inf") != 0);
    CHECK(_wcsicmp(Drivers[1].Inf, L"oem1.inf") != 0);
    ++FileDeletes;
    if (HeldOpen)
    {
        SetLastError(ERROR_SHARING_VIOLATION);
        return FALSE;
    }
    if (ReuseName)
        wcscpy(Drivers[1].Inf, L"oem1.inf");
    return TRUE;
}

#define TRACE(...)
#include "uninstall_oem.h"

static void ResetDrivers(PCWSTR Second)
{
    HeldOpen = FALSE;
    ReuseName = FALSE;
    ZeroMemory(Drivers, sizeof(Drivers));
    wcscpy(Drivers[0].Inf, L"OEM1.inf");
    wcscpy(Drivers[1].Inf, Second);
}

static void CheckRemoval(DWORD Expected, PCWSTR Second)
{
    BOOL Success;

    PackageDeletes = FileDeletes = 0;
    SetLastError(0xdeadbeef);
    Success = SetupUninstallOEMInfW(L"oem1.inf", SUOI_FORCEDELETE, NULL);
    CHECK(Success == (Expected == ERROR_SUCCESS));
    if (Expected != ERROR_SUCCESS)
        CHECK(GetLastError() == Expected);
    if (Expected == ERROR_SUCCESS || Expected == ERROR_SHARING_VIOLATION)
        CHECK(FileDeletes == 1);
    else
    {
        CHECK(PackageDeletes == 0);
        CHECK(FileDeletes == 0);
    }
    CHECK(!wcscmp(Drivers[0].Inf, L"oem1.---"));
    CHECK(!wcscmp(Drivers[1].Inf, Second));
    CHECK(Keys == 0);
    CHECK(Lists == 0);
}

int main(void)
{
    ResetDrivers(L"oem2.inf");
    Drivers[1].DenyWrite = TRUE;
    CheckRemoval(ERROR_SUCCESS, L"oem2.inf");
    CHECK(Drivers[1].WriteOpens == 0);

    ResetDrivers(L"oem1.inf");
    Drivers[1].DenyWrite = TRUE;
    CheckRemoval(ERROR_ACCESS_DENIED, L"oem1.inf");

    ResetDrivers(L"oem1.inf");
    Drivers[1].FailSet = TRUE;
    CheckRemoval(ERROR_WRITE_FAULT, L"oem1.inf");
    Drivers[1].FailSet = FALSE;
    CheckRemoval(ERROR_SUCCESS, L"oem1.---");
    CHECK(Drivers[0].WriteOpens == 1);

    ResetDrivers(L"oem1.inf");
    Drivers[1].Rebound = TRUE;
    CheckRemoval(ERROR_SUCCESS, L"oem9.inf");

    ResetDrivers(L"oem1.inf");
    HeldOpen = TRUE;
    CheckRemoval(ERROR_SHARING_VIOLATION, L"oem1.---");

    ResetDrivers(L"oem1.inf");
    ReuseName = TRUE;
    CheckRemoval(ERROR_SUCCESS, L"oem1.inf");
    CHECK(Drivers[1].WriteOpens == 1);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
