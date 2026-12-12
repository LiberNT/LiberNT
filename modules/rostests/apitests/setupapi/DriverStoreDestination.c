/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Files a device package copies to DIRID 13 stay in its driver store folder
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <devguid.h>

#define DEVICE_HWID L"LNT_DRIVER_STORE_DESTINATION_TEST_DEVICE"

static const char StoreInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/04/2026,1.0.0.0\r\n"
    "CatalogFile=lntstore.cat\r\n"
    "\r\n"
    "[DestinationDirs]\r\n"
    "DefaultDestDir=13\r\n"
    "\r\n"
    "[SourceDisksNames]\r\n"
    "1=%Disk%\r\n"
    "\r\n"
    "[SourceDisksFiles]\r\n"
    "lntstore.bin=1\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_DRIVER_STORE_DESTINATION_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_DRIVER_STORE_DESTINATION_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_DRIVER_STORE_DESTINATION_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "CopyFiles=DevInstall.Files\r\n"
    "\r\n"
    "[DevInstall.Files]\r\n"
    "lntstore.bin\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Disk=\"LiberNT test disk\"\r\n"
    "Dev=\"LiberNT driver store destination test device\"\r\n";

static BOOL
WriteTestFile(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Result;
}

static VOID
CheckStoreDestination(HDEVINFO Set, PSP_DEVINFO_DATA Data)
{
    SP_DRVINFO_DATA_W Driver = { sizeof(Driver) };
    BYTE Buffer[2048];
    PSP_DRVINFO_DETAIL_DATA_W Detail = (PSP_DRVINFO_DETAIL_DATA_W)Buffer;
    WCHAR Store[MAX_PATH], Copied[MAX_PATH], Drivers[MAX_PATH];
    DWORD Size = 0;
    PWSTR Slash;

    Detail->cbSize = sizeof(*Detail);
    ok(SetupDiGetSelectedDriverW(Set, Data, &Driver) ||
       (SetupDiBuildDriverInfoList(Set, Data, SPDIT_COMPATDRIVER) &&
        SetupDiEnumDriverInfoW(Set, Data, SPDIT_COMPATDRIVER, 0, &Driver)),
       "no driver for the device: %lu\n", GetLastError());
    ok(SetupDiGetDriverInfoDetailW(Set, Data, &Driver, Detail, sizeof(Buffer), &Size),
       "SetupDiGetDriverInfoDetailW failed: %lu\n", GetLastError());
    trace("installed from %ls\n", Detail->InfFileName);

    ok(SetupGetInfDriverStoreLocationW(Detail->InfFileName, NULL, NULL, Store, ARRAYSIZE(Store), NULL),
       "SetupGetInfDriverStoreLocationW(%ls) failed: %lu\n", Detail->InfFileName, GetLastError());
    Slash = wcsrchr(Store, L'\\');
    if (!Slash)
        return;
    lstrcpynW(Copied, Store, (int)(Slash - Store + 2));
    lstrcatW(Copied, L"lntstore.bin");
    ok(GetFileAttributesW(Copied) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", Copied);

    GetSystemDirectoryW(Drivers, ARRAYSIZE(Drivers));
    lstrcatW(Drivers, L"\\drivers\\lntstore.bin");
    ok(GetFileAttributesW(Drivers) == INVALID_FILE_ATTRIBUTES, "%ls was copied\n", Drivers);
    DeleteFileW(Drivers);
}

START_TEST(DriverStoreDestination)
{
    static const char Payload[] = "LiberNT driver store payload";
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], File[MAX_PATH], Published[MAX_PATH] = L"";
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    BOOL Reboot = FALSE;
    PWSTR Name;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntstore");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Path, L"%s\\lntstore.inf", Dir);
    wsprintfW(File, L"%s\\lntstore.bin", Dir);
    ok(WriteTestFile(Path, StoreInf, (DWORD)strlen(StoreInf)), "Writing the package failed: %lu\n", GetLastError());
    ok(WriteTestFile(File, Payload, sizeof(Payload)), "Writing the payload failed: %lu\n", GetLastError());

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Data.cbSize = sizeof(Data);
    if (!SetupDiCreateDeviceInfoW(Set, L"LNTSTOREDEST", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) ||
        !SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                           sizeof(DEVICE_HWID L"\0")) ||
        !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
    {
        if (GetLastError() == ERROR_ACCESS_DENIED)
            skip("Creating a device needs an administrator\n");
        else
            ok(0, "Creating the device failed: %lu\n", GetLastError());
        SetupDiDestroyDeviceInfoList(Set);
        DeleteFileW(Path);
        DeleteFileW(File);
        RemoveDirectoryW(Dir);
        return;
    }

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, DEVICE_HWID, Path, INSTALLFLAG_FORCE, &Reboot),
       "Installing the package failed: 0x%lx\n", GetLastError());
    SetupDiDestroyDeviceInfoList(Set);
    Set = SetupDiGetClassDevsW(&GUID_DEVCLASS_SYSTEM, NULL, NULL, 0);
    if (Set != INVALID_HANDLE_VALUE)
    {
        WCHAR InstanceId[MAX_DEVICE_ID_LEN];
        DWORD Index;

        for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
        {
            if (SetupDiGetDeviceInstanceIdW(Set, &Data, InstanceId, ARRAYSIZE(InstanceId), NULL) &&
                _wcsnicmp(InstanceId, L"ROOT\\LNTSTOREDEST\\", 18) == 0)
            {
                CheckStoreDestination(Set, &Data);
                SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
                break;
            }
        }
        SetupDiDestroyDeviceInfoList(Set);
    }

    if (SetupCopyOEMInfW(Path, NULL, SPOST_NONE, SP_COPY_NOOVERWRITE, Published, ARRAYSIZE(Published), NULL, NULL) ||
        GetLastError() == ERROR_FILE_EXISTS)
    {
        if ((Name = wcsrchr(Published, L'\\')) != NULL)
            SetupUninstallOEMInfW(Name + 1, SUOI_FORCEDELETE, NULL);
    }
    DeleteFileW(Path);
    DeleteFileW(File);
    RemoveDirectoryW(Dir);
}
