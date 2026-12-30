/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A device security string naming the local administrator account is applied to the device and
 *              recorded in the driver database as the device's security property
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <devguid.h>
#include <sddl.h>
#include <initguid.h>
#include <devpkey.h>

#define DEVICE_HWID L"LNT_DEVICE_SECURITY_ALIAS_TEST_DEVICE"
#define DEVPROP_SECURITY_KEY L"Properties\\{a45c254e-df1c-4efd-8020-67d146a850e0}\\0019"
#define REG_DEVPROP_SECURITY_DESCRIPTOR 0xFFFF0013

static const char SecurityInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/04/2026,1.0.0.0\r\n"
    "CatalogFile=lntdevsec.cat\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_DEVICE_SECURITY_ALIAS_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_DEVICE_SECURITY_ALIAS_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_DEVICE_SECURITY_ALIAS_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "\r\n"
    "[DevInstall.NT.HW]\r\n"
    "AddReg=DevInstall.Security\r\n"
    "\r\n"
    "[DevInstall.Security]\r\n"
    "HKR,,Security,,\"D:P(A;;GA;;;SY)(A;;GA;;;LA)\"\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Dev=\"LiberNT device security alias test device\"\r\n";

static BOOL
WriteInf(PCWSTR Path)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, SecurityInf, (DWORD)strlen(SecurityInf), &Written, NULL) && Written == strlen(SecurityInf);
    CloseHandle(File);
    return Result;
}

static BOOL
IsLocalAdministrator(PSID Sid)
{
    PSID_IDENTIFIER_AUTHORITY Authority = GetSidIdentifierAuthority(Sid);
    static const SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    UCHAR Count = *GetSidSubAuthorityCount(Sid);

    return memcmp(Authority, &NtAuthority, sizeof(NtAuthority)) == 0 && Count == 5 &&
           *GetSidSubAuthority(Sid, 0) == SECURITY_NT_NON_UNIQUE && *GetSidSubAuthority(Sid, 4) == DOMAIN_USER_RID_ADMIN;
}

static VOID
CheckDescriptor(PSECURITY_DESCRIPTOR Descriptor, PCSTR Where)
{
    BOOL Present = FALSE, Defaulted = FALSE, System = FALSE, Admin = FALSE;
    PACL Dacl = NULL;
    ACCESS_ALLOWED_ACE *Ace;
    DWORD Index;

    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted) && Present && Dacl,
       "%s: no DACL\n", Where);
    if (!Present || !Dacl)
        return;
    ok(Dacl->AceCount == 2, "%s: the DACL has %u entries\n", Where, Dacl->AceCount);
    for (Index = 0; Index < Dacl->AceCount; Index++)
    {
        if (!GetAce(Dacl, Index, (PVOID *)&Ace) || Ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE)
            continue;
        if (IsWellKnownSid((PSID)&Ace->SidStart, WinLocalSystemSid))
            System = TRUE;
        else if (IsLocalAdministrator((PSID)&Ace->SidStart))
            Admin = TRUE;
    }
    ok(System, "%s: the DACL does not grant the local system\n", Where);
    ok(Admin, "%s: the DACL does not grant the local administrator account\n", Where);
}

static HKEY
OpenConfiguration(HDEVINFO Set, PSP_DEVINFO_DATA Data)
{
    SP_DRVINFO_DATA_W Driver = { sizeof(Driver) };
    BYTE Buffer[2048];
    PSP_DRVINFO_DETAIL_DATA_W Detail = (PSP_DRVINFO_DETAIL_DATA_W)Buffer;
    WCHAR Store[MAX_PATH], Path[MAX_PATH + 128];
    DWORD Size = 0;
    PWSTR Slash;
    HKEY Key = NULL;
    LONG Error;

    Detail->cbSize = sizeof(*Detail);
    if (!SetupDiBuildDriverInfoList(Set, Data, SPDIT_COMPATDRIVER) ||
        !SetupDiEnumDriverInfoW(Set, Data, SPDIT_COMPATDRIVER, 0, &Driver) ||
        !SetupDiGetDriverInfoDetailW(Set, Data, &Driver, Detail, sizeof(Buffer), &Size) ||
        !SetupGetInfDriverStoreLocationW(Detail->InfFileName, NULL, NULL, Store, ARRAYSIZE(Store), NULL))
    {
        ok(0, "the published package was not found: %lu\n", GetLastError());
        return NULL;
    }
    Slash = wcsrchr(Store, L'\\');
    if (Slash)
    {
        *Slash = UNICODE_NULL;
        Slash = wcsrchr(Store, L'\\');
    }
    if (!Slash)
    {
        ok(0, "unexpected store location %ls\n", Store);
        return NULL;
    }
    wsprintfW(Path, L"DRIVERS\\DriverDatabase\\DriverPackages\\%s\\Configurations\\DevInstall.NT", Slash + 1);
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
    {
        wsprintfW(Path, L"SYSTEM\\DriverDatabase\\DriverPackages\\%s\\Configurations\\DevInstall.NT", Slash + 1);
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key);
    }
    if (Error == ERROR_ACCESS_DENIED)
        skip("Reading the driver database needs an administrator\n");
    else
        ok(Error == ERROR_SUCCESS, "opening %ls: %ld\n", Path, Error);
    return Error == ERROR_SUCCESS ? Key : NULL;
}

static VOID
CheckDatabaseSecurity(HDEVINFO Set, PSP_DEVINFO_DATA Data)
{
    BYTE Buffer[512];
    DWORD Type = 0, Size = sizeof(Buffer);
    HKEY Configuration, Key;
    LONG Error;

    Configuration = OpenConfiguration(Set, Data);
    if (!Configuration)
        return;

    if (RegOpenKeyExW(Configuration, L"Device", 0, KEY_READ, &Key) == ERROR_SUCCESS)
    {
        Error = RegQueryValueExW(Key, L"Security", NULL, NULL, NULL, NULL);
        ok(Error == ERROR_FILE_NOT_FOUND, "the device registry of the configuration holds Security: %ld\n", Error);
        RegCloseKey(Key);
    }

    Error = RegOpenKeyExW(Configuration, DEVPROP_SECURITY_KEY, 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "the configuration has no security property: %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegQueryValueExW(Key, NULL, NULL, &Type, Buffer, &Size);
        ok(Error == ERROR_SUCCESS, "reading the security property: %ld\n", Error);
        ok(Type == REG_DEVPROP_SECURITY_DESCRIPTOR, "security property type 0x%lx\n", Type);
        if (Error == ERROR_SUCCESS && Type == REG_DEVPROP_SECURITY_DESCRIPTOR &&
            IsValidSecurityDescriptor((PSECURITY_DESCRIPTOR)Buffer))
        {
            ok(GetSecurityDescriptorLength((PSECURITY_DESCRIPTOR)Buffer) == Size,
               "security property: %lu bytes for a %lu-byte descriptor\n", Size,
               GetSecurityDescriptorLength((PSECURITY_DESCRIPTOR)Buffer));
            CheckDescriptor((PSECURITY_DESCRIPTOR)Buffer, "database security property");
        }
        else if (Error == ERROR_SUCCESS)
        {
            ok(0, "the security property is not a security descriptor (%lu bytes)\n", Size);
        }
        RegCloseKey(Key);
    }
    RegCloseKey(Configuration);
}

static VOID
CheckDeviceSecurity(HDEVINFO Set, PSP_DEVINFO_DATA Data)
{
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    ULONG Status = 0, Problem = 0;
    BYTE Buffer[512];
    DWORD Type = 0, Size = 0;
    DEVINST DevInst;

    ok(SetupDiGetDeviceInstanceIdW(Set, Data, InstanceId, ARRAYSIZE(InstanceId), NULL),
       "SetupDiGetDeviceInstanceId failed: %lu\n", GetLastError());
    ok_int(CM_Locate_DevNodeW(&DevInst, InstanceId, CM_LOCATE_DEVNODE_NORMAL), CR_SUCCESS);
    ok_int(CM_Get_DevNode_Status(&Status, &Problem, DevInst, 0), CR_SUCCESS);
    ok(!(Status & DN_HAS_PROBLEM) || Problem != CM_PROB_REGISTRY,
       "the device security was rejected: status 0x%lx problem %lu\n", Status, Problem);

    ok(SetupDiGetDeviceRegistryPropertyW(Set, Data, SPDRP_SECURITY, &Type, Buffer, sizeof(Buffer), &Size),
       "SPDRP_SECURITY: %lu\n", GetLastError());
    ok(Type == REG_BINARY, "SPDRP_SECURITY type %lu\n", Type);
    if (Type != REG_BINARY || !IsValidSecurityDescriptor((PSECURITY_DESCRIPTOR)Buffer))
    {
        ok(0, "SPDRP_SECURITY is not a security descriptor (%lu bytes)\n", Size);
        return;
    }
    CheckDescriptor((PSECURITY_DESCRIPTOR)Buffer, "device security");
}

START_TEST(DeviceSecurityAlias)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Published[MAX_PATH] = L"";
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    BOOL Reboot = FALSE;
    PWSTR Name;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntdevsec");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Path, L"%s\\lntdevsec.inf", Dir);
    ok(WriteInf(Path), "Writing the package failed: %lu\n", GetLastError());

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Data.cbSize = sizeof(Data);
    if (!SetupDiCreateDeviceInfoW(Set, L"LNTDEVSECALIAS", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) ||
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
        RemoveDirectoryW(Dir);
        return;
    }

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, DEVICE_HWID, Path, INSTALLFLAG_FORCE, &Reboot),
       "Installing the package failed: 0x%lx\n", GetLastError());
    CheckDeviceSecurity(Set, &Data);
    CheckDatabaseSecurity(Set, &Data);

    SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
    SetupDiDestroyDeviceInfoList(Set);
    if (SetupCopyOEMInfW(Path, NULL, SPOST_NONE, SP_COPY_NOOVERWRITE, Published, ARRAYSIZE(Published), NULL, NULL) ||
        GetLastError() == ERROR_FILE_EXISTS)
    {
        if ((Name = wcsrchr(Published, L'\\')) != NULL)
            SetupUninstallOEMInfW(Name + 1, SUOI_FORCEDELETE, NULL);
    }
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}

START_TEST(DeviceSecurityString)
{
    static const WCHAR Expected[] = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)";
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    PSECURITY_DESCRIPTOR Descriptor;
    HDEVINFO Set;
    DWORD Bytes;
    DEVPROPTYPE Type;
    CONFIGRET Cr;
    WCHAR Text[256];

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "Create list failed %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    if (SetupDiCreateDeviceInfoW(Set, L"LNTSECURITYSTRING", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) &&
        SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
    {
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(Expected, SDDL_REVISION_1, &Descriptor, &Bytes))
        {
            ok(SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_SECURITY, Descriptor, Bytes),
               "Setting security failed %lu\n", GetLastError());
            LocalFree(Descriptor);
            Bytes = sizeof(Text);
            Cr = CM_Get_DevNode_PropertyW(Data.DevInst, &DEVPKEY_Device_SecuritySDS, &Type, (BYTE *)Text, &Bytes, 0);
            ok(Cr == CR_SUCCESS && Type == DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING && Bytes == sizeof(Expected) &&
               !memcmp(Text, Expected, sizeof(Expected)), "SecuritySDS returned %lu, size %lu\n", Cr, Bytes);
        }
        else
            ok(0, "Invalid descriptor %lu\n", GetLastError());
        ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data), "Remove failed %lu\n", GetLastError());
    }
    else
        ok(0, "Registration failed %lu\n", GetLastError());
    SetupDiDestroyDeviceInfoList(Set);
}
