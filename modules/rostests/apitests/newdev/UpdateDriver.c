/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the UpdateDriverForPlugAndPlayDevicesW errors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <winreg.h>
#include <winuser.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <newdev.h>
#include <stdio.h>

static const char TestInf[] =
    "[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\nProvider=LiberNT\r\nDriverVer=01/01/2026,1.0.0.0\r\n"
    "[Manufacturer]\r\nLiberNT=Models,NTamd64,NTarm64,NTx86\r\n"
    "[Models.NTamd64]\r\nDevice=Install,ROOT\\LNTNEWDEV_MISSING\r\n"
    "[Models.NTarm64]\r\nDevice=Install,ROOT\\LNTNEWDEV_MISSING\r\n"
    "[Models.NTx86]\r\nDevice=Install,ROOT\\LNTNEWDEV_MISSING\r\n"
    "[Install.NT]\r\n[Install.NT.Services]\r\nAddService=,2\r\n";

static const char PresentInf[] =
    "[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\nProvider=LiberNT\r\nDriverVer=01/01/2026,1.0.0.0\r\n"
    "[Manufacturer]\r\nLiberNT=Models,NTamd64,NTarm64,NTx86\r\n"
    "[Models.NTamd64]\r\nDevice=Install,%ls\r\n"
    "[Models.NTarm64]\r\nDevice=Install,%ls\r\n"
    "[Models.NTx86]\r\nDevice=Install,%ls\r\n"
    "[Install.NT]\r\n[Install.NT.Services]\r\nAddService=,2\r\n";

static const GUID SystemClass = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

typedef struct _PRESENT_DEVICE
{
    HDEVINFO Set;
    SP_DEVINFO_DATA Data;
    WCHAR HardwareId[64];
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
} PRESENT_DEVICE, *PPRESENT_DEVICE;

static
BOOL
CreatePresentDevice(PPRESENT_DEVICE Device)
{
    WCHAR Ids[RTL_NUMBER_OF(Device->HardwareId) + 1];
    DWORD Error, Size;

    ZeroMemory(Device, sizeof(*Device));
    swprintf(Device->HardwareId, RTL_NUMBER_OF(Device->HardwareId), L"ROOT\\LNTNEWDEV_%08lX_%08lX",
             GetCurrentProcessId(), GetTickCount());
    wcscpy(Ids, Device->HardwareId);
    Size = (DWORD)wcslen(Ids) + 2;
    Ids[Size - 1] = UNICODE_NULL;

    Device->Data.cbSize = sizeof(Device->Data);
    Device->Set = SetupDiCreateDeviceInfoList(&SystemClass, NULL);
    if (Device->Set == INVALID_HANDLE_VALUE)
        return FALSE;
    if (SetupDiCreateDeviceInfoW(Device->Set, L"LNTNEWDEV_PRESENT", &SystemClass, NULL, NULL, DICD_GENERATE_ID, &Device->Data) &&
        SetupDiSetDeviceRegistryPropertyW(Device->Set, &Device->Data, SPDRP_HARDWAREID, (const BYTE *)Ids, Size * sizeof(WCHAR)) &&
        SetupDiGetDeviceInstanceIdW(Device->Set, &Device->Data, Device->InstanceId, RTL_NUMBER_OF(Device->InstanceId), NULL) &&
        SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Device->Set, &Device->Data))
    {
        return TRUE;
    }
    Error = GetLastError();
    SetupDiDestroyDeviceInfoList(Device->Set);
    SetLastError(Error);
    return FALSE;
}

static
VOID
RemovePresentDevice(PPRESENT_DEVICE Device)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;

    ok(SetupDiCallClassInstaller(DIF_REMOVE, Device->Set, &Device->Data), "%ls: not removed, error 0x%lx\n",
       Device->InstanceId, GetLastError());
    SetupDiDestroyDeviceInfoList(Device->Set);

    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed with 0x%lx\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    ok(!SetupDiOpenDeviceInfoW(Set, Device->InstanceId, NULL, 0, &Data), "%ls is still there\n", Device->InstanceId);
    SetupDiDestroyDeviceInfoList(Set);
}

/* Creates a file that did not exist, and leaves nothing behind when it cannot be written */
static
BOOL
CreateTestFile(LPCWSTR Path, const char *Text, DWORD Length)
{
    DWORD Written = 0, Error;
    HANDLE File;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
    Error = GetLastError();
    CloseHandle(File);
    if (!Ret)
        DeleteFileW(Path);
    SetLastError(Error);
    return Ret;
}

static
BOOL
FormatTestPath(LPWSTR Path, SIZE_T Size, LPCWSTR TempDir, LPCWSTR Name, LPCWSTR Suffix)
{
    int Length = _snwprintf(Path, Size, L"%ls%ls%ls.inf", TempDir, Name, Suffix);

    ok(Length > 0 && (SIZE_T)Length < Size, "the path of %ls%ls.inf is too long\n", Name, Suffix);
    return Length > 0 && (SIZE_T)Length < Size;
}

static
VOID
CheckPresentDevice(LPCWSTR HardwareId, LPCWSTR Inf, DWORD Expected, ULONG Line)
{
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareId, Inf, INSTALLFLAG_NONINTERACTIVE, NULL);
    ok_(__FILE__, Line)(!Ret, "a driver was installed\n");
    ok_(__FILE__, Line)(GetLastError() == Expected, "error 0x%lx, expected 0x%lx\n", GetLastError(), Expected);
}

static
VOID
TestPresentDevice(LPCWSTR TempDir, LPCWSTR OtherInf)
{
    static const char NoInf[] = "This is not an INF\r\n";
    WCHAR Inf[MAX_PATH], Damaged[MAX_PATH];
    PRESENT_DEVICE Device;
    CHAR Text[1024];
    LPCWSTR Name;
    int Length;
    BOOL Ret;

    if (!CreatePresentDevice(&Device))
    {
        skip("cannot create a root device (error 0x%lx)\n", GetLastError());
        return;
    }
    Name = Device.HardwareId + sizeof("ROOT");

    /* Nobody signed this driver, and nobody can be asked about it */
    Length = _snprintf(Text, sizeof(Text), PresentInf, Device.HardwareId, Device.HardwareId, Device.HardwareId);
    ok(Length > 0 && Length < (int)sizeof(Text), "the INF is too long\n");
    if (Length > 0 && Length < (int)sizeof(Text) && FormatTestPath(Inf, RTL_NUMBER_OF(Inf), TempDir, Name, L""))
    {
        Ret = CreateTestFile(Inf, Text, Length);
        ok(Ret, "could not create %ls, error %lu\n", Inf, GetLastError());
        if (Ret)
        {
            CheckPresentDevice(Device.HardwareId, Inf, ERROR_NO_CATALOG_FOR_OEM_INF, __LINE__);
            ok(DeleteFileW(Inf), "could not delete %ls, error %lu\n", Inf, GetLastError());
        }
    }

    /* A present device without a driver in the INF is not a missing device */
    CheckPresentDevice(Device.HardwareId, OtherInf, ERROR_NO_MORE_ITEMS, __LINE__);

    /* A search that fails selects no driver either, and only that is reported */
    if (FormatTestPath(Damaged, RTL_NUMBER_OF(Damaged), TempDir, Name, L"-damaged"))
    {
        Ret = CreateTestFile(Damaged, NoInf, sizeof(NoInf) - 1);
        ok(Ret, "could not create %ls, error %lu\n", Damaged, GetLastError());
        if (Ret)
        {
            CheckPresentDevice(Device.HardwareId, Damaged, ERROR_NO_MORE_ITEMS, __LINE__);
            ok(DeleteFileW(Damaged), "could not delete %ls, error %lu\n", Damaged, GetLastError());
        }
    }

    RemovePresentDevice(&Device);
}

static
VOID
CheckUpdate(LPCWSTR HardwareId, LPCWSTR Inf, DWORD Flags, DWORD Expected, BOOL ExpectedReboot, ULONG Line)
{
    BOOL Reboot = 7, Ret;

    SetLastError(0xdeadbeef);
    Ret = UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareId, Inf, Flags, &Reboot);
    ok_(__FILE__, Line)(!Ret, "UpdateDriverForPlugAndPlayDevicesW succeeded\n");
    ok_(__FILE__, Line)(GetLastError() == Expected, "error %lu, expected %lu\n", GetLastError(), Expected);
    ok_(__FILE__, Line)(Reboot == ExpectedReboot, "reboot %d, expected %d\n", Reboot, ExpectedReboot);
}

/* Every file of the test is in this directory, so nothing else can own or replace one of them */
static
BOOL
CreateTestDirectory(LPWSTR Directory)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length;

    Length = GetTempPathW(RTL_NUMBER_OF(Temp), Temp);
    return Length != 0 && Length < RTL_NUMBER_OF(Temp) && GetTempFileNameW(Temp, L"lnt", 0, Directory) != 0 &&
           DeleteFileW(Directory) && CreateDirectoryW(Directory, NULL);
}

static
VOID
TestUpdateErrors(LPCWSTR Directory)
{
    WCHAR Prefix[MAX_PATH], Inf[MAX_PATH], Missing[MAX_PATH];
    BOOL Wow64 = FALSE, Ret;

    if (_snwprintf(Prefix, RTL_NUMBER_OF(Prefix), L"%ls\\", Directory) < 0 ||
        !FormatTestPath(Inf, RTL_NUMBER_OF(Inf), Prefix, L"other", L"") ||
        !FormatTestPath(Missing, RTL_NUMBER_OF(Missing), Prefix, L"missing", L""))
    {
        return;
    }
    Ret = CreateTestFile(Inf, TestInf, sizeof(TestInf) - 1);
    ok(Ret, "could not create %ls, error %lu\n", Inf, GetLastError());
    if (!Ret)
        return;

    IsWow64Process(GetCurrentProcess(), &Wow64);
    if (Wow64)
    {
        SetLastError(0xdeadbeef);
        ok(!UpdateDriverForPlugAndPlayDevicesW(NULL, L"ROOT\\LNTNEWDEV_MISSING", Inf, 0, NULL), "succeeded in WoW64\n");
        ok_err(ERROR_IN_WOW64);
    }
    else
    {
        CheckUpdate(L"ROOT\\LNTNEWDEV_MISSING", Inf, 0, ERROR_NO_SUCH_DEVINST, FALSE, __LINE__);
        CheckUpdate(L"ROOT\\LNTNEWDEV_MISSING", Inf, INSTALLFLAG_NONINTERACTIVE, ERROR_NO_SUCH_DEVINST, FALSE, __LINE__);
        CheckUpdate(L"ROOT\\LNTNEWDEV_MISSING", Inf, INSTALLFLAG_FORCE, ERROR_NO_SUCH_DEVINST, FALSE, __LINE__);
        CheckUpdate(L"ROOT\\LNTNEWDEV_MISSING", Missing, 0, ERROR_FILE_NOT_FOUND, 7, __LINE__);
        CheckUpdate(L"ROOT\\LNTNEWDEV_MISSING", Inf, 0x8, ERROR_INVALID_FLAGS, 7, __LINE__);
        TestPresentDevice(Prefix, Inf);
    }

    ok(DeleteFileW(Inf), "could not delete %ls, error %lu\n", Inf, GetLastError());
}

START_TEST(UpdateDriver)
{
    WCHAR Directory[MAX_PATH];
    BOOL Ret;

    Ret = CreateTestDirectory(Directory);
    ok(Ret, "could not create a directory for the test, error %lu\n", GetLastError());
    if (!Ret)
        return;
    TestUpdateErrors(Directory);
    ok(RemoveDirectoryW(Directory), "could not remove %ls, error %lu\n", Directory, GetLastError());
}
