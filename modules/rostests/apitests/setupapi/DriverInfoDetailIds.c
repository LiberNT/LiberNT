/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver details of a model that names only compatible IDs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>

static const GUID NoClass;

static const char ModelsInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "ClassGuid={6a55b5a4-3f65-11db-b704-0011955c2bdb}\r\n"
    "Provider=LiberNT\r\n"
    "DriverVer=01/01/2020,1.0.0.0\r\n"
    "[Manufacturer]\r\n"
    "LiberNT=Models,NTamd64,NTx86,NTarm64\r\n"
    "[Models.NTamd64]\r\n"
    "CompatOnly=CompatOnly_Inst,,lnt_compat_only_id\r\n"
    "[Models.NTx86]\r\n"
    "CompatOnly=CompatOnly_Inst,,lnt_compat_only_id\r\n"
    "[Models.NTarm64]\r\n"
    "CompatOnly=CompatOnly_Inst,,lnt_compat_only_id\r\n"
    "[CompatOnly_Inst]\r\n";

static const WCHAR HardwareIdW[] = L"lnt_unmatched_hardware_id\0";
static const WCHAR CompatibleIdW[] = L"lnt_compat_only_id\0";
static const WCHAR ExpectedIdsW[] = L"\0lnt_compat_only_id\0";

static BOOL
WriteInf(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Result;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, ModelsInf, sizeof(ModelsInf) - 1, &Written, NULL) && Written == sizeof(ModelsInf) - 1;
    CloseHandle(File);
    return Result;
}

static VOID
CheckDetailW(HDEVINFO Set, SP_DEVINFO_DATA *Device, SP_DRVINFO_DATA_W *Driver)
{
    BYTE Buffer[2048];
    SP_DRVINFO_DETAIL_DATA_W *Detail = (SP_DRVINFO_DETAIL_DATA_W *)Buffer;
    DWORD Expected = FIELD_OFFSET(SP_DRVINFO_DETAIL_DATA_W, HardwareID[ARRAYSIZE(ExpectedIdsW)]);
    DWORD Size = 0;
    BOOL Result;

    Result = SetupDiGetDriverInfoDetailW(Set, Device, Driver, NULL, 0, &Size);
    ok(Result || GetLastError() == ERROR_INSUFFICIENT_BUFFER || GetLastError() == ERROR_INVALID_USER_BUFFER, "size query failed, error %lu\n", GetLastError());
    ok(Size == Expected, "size %lu, expected %lu\n", Size, Expected);

    memset(Buffer, 0xcc, sizeof(Buffer));
    Detail->cbSize = sizeof(*Detail);
    Size = 0;
    Result = SetupDiGetDriverInfoDetailW(Set, Device, Driver, Detail, sizeof(Buffer), &Size);
    ok(Result, "SetupDiGetDriverInfoDetailW failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    ok(Size == Expected, "size %lu, expected %lu\n", Size, Expected);
    ok(!wcscmp(Detail->SectionName, L"CompatOnly_Inst"), "section %ls\n", Detail->SectionName);
    ok(Detail->CompatIDsOffset == 1, "CompatIDsOffset %lu\n", Detail->CompatIDsOffset);
    ok(Detail->CompatIDsLength == ARRAYSIZE(ExpectedIdsW) - 1, "CompatIDsLength %lu\n", Detail->CompatIDsLength);
    ok(!memcmp(Detail->HardwareID, ExpectedIdsW, sizeof(ExpectedIdsW)), "ID list '%ls' + '%ls'\n",
       Detail->HardwareID, Detail->HardwareID + 1);
}

static VOID
CheckDetailA(HDEVINFO Set, SP_DEVINFO_DATA *Device)
{
    BYTE Buffer[2048];
    SP_DRVINFO_DETAIL_DATA_A *Detail = (SP_DRVINFO_DETAIL_DATA_A *)Buffer;
    SP_DRVINFO_DATA_A Driver = { sizeof(Driver) };
    DWORD Expected = FIELD_OFFSET(SP_DRVINFO_DETAIL_DATA_A, HardwareID[sizeof("\0lnt_compat_only_id\0")]);
    DWORD Size = 0;
    BOOL Result;

    Result = SetupDiEnumDriverInfoA(Set, Device, SPDIT_COMPATDRIVER, 0, &Driver);
    ok(Result, "SetupDiEnumDriverInfoA failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    Result = SetupDiGetDriverInfoDetailA(Set, Device, &Driver, NULL, 0, &Size);
    ok(Result || GetLastError() == ERROR_INSUFFICIENT_BUFFER || GetLastError() == ERROR_INVALID_USER_BUFFER, "size query failed, error %lu\n", GetLastError());
    ok(Size == Expected, "ANSI size %lu, expected %lu\n", Size, Expected);

    memset(Buffer, 0xcc, sizeof(Buffer));
    Detail->cbSize = sizeof(*Detail);
    Result = SetupDiGetDriverInfoDetailA(Set, Device, &Driver, Detail, sizeof(Buffer), NULL);
    ok(Result, "SetupDiGetDriverInfoDetailA failed, error %lu\n", GetLastError());
    if (!Result)
        return;
    ok(Detail->CompatIDsOffset == 0, "ANSI CompatIDsOffset %lu\n", Detail->CompatIDsOffset);
    ok(Detail->CompatIDsLength == 0, "ANSI CompatIDsLength %lu\n", Detail->CompatIDsLength);
    ok(Detail->HardwareID[0] == '\0', "ANSI ID list '%s'\n", Detail->HardwareID);
}

START_TEST(DriverInfoDetailIds)
{
    WCHAR Path[MAX_PATH];
    HDEVINFO Set;
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    SP_DEVINSTALL_PARAMS_W Params = { sizeof(Params) };
    SP_DRVINFO_DATA_W Driver = { sizeof(Driver) };
    BOOL Result;

    if (!GetTempPathW(ARRAYSIZE(Path), Path) || wcslen(Path) + 32 >= ARRAYSIZE(Path))
    {
        skip("no temporary folder\n");
        return;
    }
    wcscat(Path, L"lnt_detail_ids.inf");
    if (!WriteInf(Path))
    {
        skip("cannot write %ls, error %lu\n", Path, GetLastError());
        return;
    }

    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed, error %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return;
    }
    Result = SetupDiCreateDeviceInfoW(Set, L"Root\\LNT_DETAIL_IDS\\0000", &NoClass, NULL, NULL, 0, &Device);
    ok(Result, "SetupDiCreateDeviceInfoW failed, error %lu\n", GetLastError());
    Result = Result && SetupDiSetDeviceRegistryPropertyW(Set, &Device, SPDRP_HARDWAREID, (const BYTE *)HardwareIdW,
                                                         sizeof(HardwareIdW));
    Result = Result && SetupDiSetDeviceRegistryPropertyW(Set, &Device, SPDRP_COMPATIBLEIDS,
                                                         (const BYTE *)CompatibleIdW, sizeof(CompatibleIdW));
    Result = Result && SetupDiGetDeviceInstallParamsW(Set, &Device, &Params);
    if (Result)
    {
        Params.Flags |= DI_ENUMSINGLEINF;
        wcscpy(Params.DriverPath, Path);
        Result = SetupDiSetDeviceInstallParamsW(Set, &Device, &Params);
    }
    ok(Result, "device setup failed, error %lu\n", GetLastError());
    Result = Result && SetupDiBuildDriverInfoList(Set, &Device, SPDIT_COMPATDRIVER);
    ok(Result, "SetupDiBuildDriverInfoList failed, error %lu\n", GetLastError());
    Result = Result && SetupDiEnumDriverInfoW(Set, &Device, SPDIT_COMPATDRIVER, 0, &Driver);
    ok(Result, "SetupDiEnumDriverInfoW failed, error %lu\n", GetLastError());
    if (Result)
    {
        ok(!wcscmp(Driver.Description, L"CompatOnly"), "description %ls\n", Driver.Description);
        CheckDetailW(Set, &Device, &Driver);
        CheckDetailA(Set, &Device);
    }

    SetupDiDestroyDeviceInfoList(Set);
    ok(DeleteFileW(Path), "DeleteFileW failed, error %lu\n", GetLastError());
}
