/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check which AddInterface lines of a driver are installed and which are refused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
#include <strsafe.h>

#define DEVICE_HWID L"LNT_IFACE_LINES_TEST_DEVICE"
#define FIRST "{8f2c1d64-7a35-4b0e-9d18-3c5e6f708192}"
#define SECOND "{8f2c1d65-7a35-4b0e-9d18-3c5e6f708192}"

static const GUID FirstGuid = {0x8f2c1d64, 0x7a35, 0x4b0e, {0x9d, 0x18, 0x3c, 0x5e, 0x6f, 0x70, 0x81, 0x92}};
static const GUID SecondGuid = {0x8f2c1d65, 0x7a35, 0x4b0e, {0x9d, 0x18, 0x3c, 0x5e, 0x6f, 0x70, 0x81, 0x92}};

static const char Header[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/06/2026,1.0.0.0\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Lnt%=DevInstall,LNT_IFACE_LINES_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Lnt%=DevInstall,LNT_IFACE_LINES_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Lnt%=DevInstall,LNT_IFACE_LINES_TEST_DEVICE\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "[DevInstall.NT]\r\n"
    "[DevInstall.NT.Interfaces]\r\n";

static BOOL
WriteAll(
    _In_ HANDLE File,
    _In_ PCSTR Text)
{
    const DWORD Length = (DWORD)strlen(Text);
    DWORD Written = 0;

    return WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
}

/* A file that was there before is left alone */
static BOOL
CreateInf(
    _Out_writes_(Length) PWSTR Path,
    _In_ DWORD Length,
    _In_ PCSTR Lines)
{
    const DWORD First = GetTickCount();
    HANDLE File = INVALID_HANDLE_VALUE;
    WCHAR Folder[MAX_PATH];
    DWORD Size, Error;
    ULONG Try;
    BOOL Result;

    Size = GetTempPathW(ARRAYSIZE(Folder), Folder);
    if (Size == 0 || Size >= ARRAYSIZE(Folder))
        return FALSE;
    for (Try = 0; Try < 100 && File == INVALID_HANDLE_VALUE; Try++)
    {
        if (FAILED(StringCchPrintfW(Path, Length, L"%lslnt%08lx.inf", Folder, First + Try)))
            return FALSE;
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            return FALSE;
    }
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    Result = WriteAll(File, Header) && WriteAll(File, Lines);
    Error = GetLastError();
    CloseHandle(File);
    if (!Result)
        DeleteFileW(Path);
    SetLastError(Error);
    return Result;
}

static UINT
CountInterfaces(
    _In_ HDEVINFO Set,
    _In_ PSP_DEVINFO_DATA Data,
    _In_ const GUID *Class)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    UINT Count = 0;

    while (SetupDiEnumDeviceInterfaces(Set, Data, Class, Count, &Interface))
        Count++;
    return Count;
}

static VOID
InstallLines(
    _In_ PCSTR Name,
    _In_ PCWSTR Path,
    _In_ DWORD Expected,
    _In_ UINT FirstCount,
    _In_ UINT SecondCount)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    SP_DEVINSTALL_PARAMS_W Params = { sizeof(Params) };
    SP_DRVINFO_DATA_W Driver = { sizeof(Driver) };
    HDEVINFO Set;
    DWORD Error;
    BOOL Result;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "%s: SetupDiCreateDeviceInfoList failed: %lu\n", Name, GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    if (!SetupDiCreateDeviceInfoW(Set, L"LNTLINESTEST", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) ||
        !SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                           sizeof(DEVICE_HWID L"\0")) ||
        !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
    {
        skip("%s: cannot create a device: 0x%lx\n", Name, GetLastError());
        SetupDiDestroyDeviceInfoList(Set);
        return;
    }

    SetupDiGetDeviceInstallParamsW(Set, &Data, &Params);
    Params.Flags |= DI_ENUMSINGLEINF;
    Params.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
    StringCchCopyW(Params.DriverPath, ARRAYSIZE(Params.DriverPath), Path);
    if (!SetupDiSetDeviceInstallParamsW(Set, &Data, &Params) ||
        !SetupDiBuildDriverInfoList(Set, &Data, SPDIT_COMPATDRIVER) ||
        !SetupDiEnumDriverInfoW(Set, &Data, SPDIT_COMPATDRIVER, 0, &Driver) ||
        !SetupDiSetSelectedDriverW(Set, &Data, &Driver))
    {
        ok(0, "%s: cannot select the driver: 0x%lx\n", Name, GetLastError());
    }
    else
    {
        SetLastError(0xdeadbeef);
        Result = SetupDiInstallDeviceInterfaces(Set, &Data);
        Error = GetLastError();
        ok(Result == (Expected == NO_ERROR), "%s: returned %d\n", Name, Result);
        ok(Error == Expected, "%s: error 0x%lx\n", Name, Error);
        ok_int(CountInterfaces(Set, &Data, &FirstGuid), FirstCount);
        ok_int(CountInterfaces(Set, &Data, &SecondGuid), SecondCount);
    }

    SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
    SetupDiDestroyDeviceInfoList(Set);
}

static VOID
TestLines(
    _In_ PCSTR Name,
    _In_ PCSTR Lines,
    _In_ DWORD Expected,
    _In_ UINT FirstCount,
    _In_ UINT SecondCount)
{
    WCHAR Path[MAX_PATH];
    BOOL Written = CreateInf(Path, ARRAYSIZE(Path), Lines);

    ok(Written, "%s: cannot write the INF file: %lu\n", Name, GetLastError());
    if (!Written)
        return;
    InstallLines(Name, Path, Expected, FirstCount, SecondCount);
    ok(DeleteFileW(Path), "%s: cannot delete the INF file: %lu\n", Name, GetLastError());
}

START_TEST(InterfaceInfLines)
{
    TestLines("class only", "AddInterface=" FIRST "\r\n", NO_ERROR, 1, 0);
    TestLines("class and reference", "AddInterface=" FIRST ",one\r\nAddInterface=" FIRST ",two\r\n"
              "AddInterface=" SECOND ",one\r\n", NO_ERROR, 2, 1);
    TestLines("flags", "AddInterface=" FIRST ",one,,1\r\n", ERROR_INVALID_FLAGS, 0, 0);
    /* The classes are checked before any interface is installed, the flags only when it is the turn of the line */
    TestLines("flags of the second line", "AddInterface=" FIRST ",one\r\nAddInterface=" SECOND ",one,,1\r\n", ERROR_INVALID_FLAGS, 1, 0);
    TestLines("no flags", "AddInterface=" FIRST ",one,,0\r\nAddInterface=" SECOND ",one,,0\r\n", NO_ERROR, 1, 1);
    TestLines("no class", "AddInterface=" FIRST ",one\r\nAddInterface=wave,one\r\n", ERROR_BAD_INTERFACE_INSTALLSECT, 0, 0);
}
