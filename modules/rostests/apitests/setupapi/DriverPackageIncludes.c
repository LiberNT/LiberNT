/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a driver package records only the devices of its own INF, not those of the INFs it includes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>

static const char TestInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Provider%\r\n"
    "CatalogFile=lntinclude.cat\r\n"
    "DriverVer=12/16/2026,1.0.0.0\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Provider%=Models,NTamd64,NTx86,NTarm64\r\n"
    "\r\n"
    "[Models.NTamd64]\r\n"
    "%Device%=Install,ROOT\\LNTINCLUDE\r\n"
    "[Models.NTx86]\r\n"
    "%Device%=Install,ROOT\\LNTINCLUDE\r\n"
    "[Models.NTarm64]\r\n"
    "%Device%=Install,ROOT\\LNTINCLUDE\r\n"
    "\r\n"
    "[Install]\r\n"
    "\r\n"
    "[Install.HW]\r\n"
    "Include=machine.inf\r\n"
    "Needs=PciASPMOptOut.HW\r\n"
    "\r\n"
    "[Install.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Provider=\"LiberNT Include Test\"\r\n"
    "Device=\"LiberNT include test device\"\r\n";

/* The INF a DeviceIds entry names must list that device in its own models */
static BOOL
InfListsDevice(const WCHAR *InfName, const WCHAR *DeviceId)
{
    WCHAR Path[MAX_PATH], Line[1024], Lower[1024], Wanted[256];
    BOOL Found = FALSE;
    FILE *File;
    SIZE_T i;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    wcscat(Path, L"\\INF\\");
    wcscat(Path, InfName);
    File = _wfopen(Path, L"rt, ccs=UNICODE");
    if (!File)
        return FALSE;

    for (i = 0; DeviceId[i] && i + 1 < ARRAYSIZE(Wanted); i++)
        Wanted[i] = towlower(DeviceId[i]);
    Wanted[i] = UNICODE_NULL;

    while (!Found && fgetws(Line, ARRAYSIZE(Line), File))
    {
        for (i = 0; Line[i] && i + 1 < ARRAYSIZE(Lower); i++)
            Lower[i] = towlower(Line[i]);
        Lower[i] = UNICODE_NULL;
        if (Lower[0] != L';' && wcsstr(Lower, Wanted) && wcschr(Lower, L'='))
            Found = TRUE;
    }

    fclose(File);
    return Found;
}

static VOID
CheckDeviceIdEntries(const WCHAR *DeviceId)
{
    WCHAR Path[MAX_PATH], Name[MAX_PATH];
    DWORD Index, Length, Checked = 0;
    HKEY Key;

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"SYSTEM\\DriverDatabase\\DeviceIds\\%ls", DeviceId);
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key) != ERROR_SUCCESS)
    {
        skip("The driver database has no entry for %ls\n", DeviceId);
        return;
    }

    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(Name);
        if (RegEnumValueW(Key, Index, Name, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        ok(InfListsDevice(Name, DeviceId), "%ls is recorded for %ls, which its INF does not list\n", Name, DeviceId);
        Checked++;
    }

    RegCloseKey(Key);
    ok(Checked > 0, "no INF is recorded for %ls\n", DeviceId);
}

/* A directory that no other run uses: GetTempFileNameW creates a file of a new name, which makes room for it */
static BOOL
CreateOwnDirectory(PWSTR Directory)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length = GetTempPathW(ARRAYSIZE(Temp), Temp);

    if (Length == 0 || Length >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"lnt", 0, Directory) ||
        !DeleteFileW(Directory) || !CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "No directory for the test: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

static BOOL
ActivePackage(const WCHAR *PublishedName, WCHAR *Package, DWORD Chars)
{
    WCHAR Path[MAX_PATH];
    DWORD Size = (Chars - 1) * sizeof(WCHAR), Type;
    HKEY Key;
    LONG Error;

    ZeroMemory(Package, Chars * sizeof(WCHAR));
    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"SYSTEM\\DriverDatabase\\DriverInfFiles\\%ls", PublishedName);
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    Error = RegQueryValueExW(Key, L"Active", NULL, &Type, (BYTE *)Package, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS && Type == REG_SZ;
}

static BOOL
DeviceIdNames(const WCHAR *DeviceId, const WCHAR *PublishedName)
{
    WCHAR Path[MAX_PATH];
    HKEY Key;
    LONG Error;

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"SYSTEM\\DriverDatabase\\DeviceIds\\%ls", DeviceId);
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    Error = RegQueryValueExW(Key, PublishedName, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

static VOID
CheckPackageDescriptors(const WCHAR *Package)
{
    WCHAR Path[MAX_PATH], Name[MAX_PATH];
    DWORD Index, Length, Subkeys = 0;
    HKEY Key;
    LONG Error;

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"SYSTEM\\DriverDatabase\\DriverPackages\\%ls\\Descriptors", Package);
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "%ls has no descriptors (%ld)\n", Package, Error);
    if (Error != ERROR_SUCCESS)
        return;

    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Key, Index, Name, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        ok(!_wcsicmp(Name, L"ROOT"), "%ls describes %ls, a device of an included INF\n", Package, Name);
        Subkeys++;
    }

    RegCloseKey(Key);
    ok(Subkeys == 1, "%ls has %lu descriptor roots, expected 1\n", Package, Subkeys);
}

/* Windows 11 publishes no unsigned package, so this part runs where the package can be staged */
static VOID
CheckPublishedPackage(const WCHAR *GivenInf)
{
    WCHAR Directory[MAX_PATH], InfPath[MAX_PATH], Published[MAX_PATH], Package[256];
    PWSTR Name = NULL;
    DWORD Written, Error;
    HANDLE File;
    BOOL Copied;

    if (GivenInf)
    {
        SetLastError(0xdeadbeef);
        Copied = SetupCopyOEMInfW(GivenInf, NULL, SPOST_PATH, 0, Published, ARRAYSIZE(Published), NULL, &Name);
        Error = GetLastError();
        if (!Copied)
        {
            skip("%ls was not staged (0x%lx)\n", GivenInf, Error);
            return;
        }
        ok(!DeviceIdNames(L"*PNP0C02", Name), "*PNP0C02, a device of machine.inf, names %ls\n", Name);
        ok(!DeviceIdNames(L"PCI\\CC_0604", Name), "PCI\\CC_0604, a device of machine.inf, names %ls\n", Name);
        ok(SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL), "SetupUninstallOEMInfW failed with %lu\n", GetLastError());
        return;
    }

    if (!CreateOwnDirectory(Directory))
        return;
    _snwprintf(InfPath, ARRAYSIZE(InfPath) - 1, L"%ls\\lntinclude.inf", Directory);
    InfPath[ARRAYSIZE(InfPath) - 1] = UNICODE_NULL;

    File = CreateFileW(InfPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, TestInf, sizeof(TestInf) - 1, &Written, NULL);
    CloseHandle(File);

    SetLastError(0xdeadbeef);
    Copied = SetupCopyOEMInfW(InfPath, NULL, SPOST_PATH, 0, Published, ARRAYSIZE(Published), NULL, &Name);
    Error = GetLastError();
    if (!Copied)
    {
        skip("The unsigned test package was not staged (0x%lx)\n", Error);
    }
    else
    {
        ok(ActivePackage(Name, Package, ARRAYSIZE(Package)), "%ls has no active driver package\n", Name);
        CheckPackageDescriptors(Package);
        ok(DeviceIdNames(L"ROOT\\LNTINCLUDE", Name), "ROOT\\LNTINCLUDE does not name %ls\n", Name);
        ok(!DeviceIdNames(L"*PNP0C02", Name), "*PNP0C02, a device of machine.inf, names %ls\n", Name);
        ok(!DeviceIdNames(L"PCI\\CC_0604", Name), "PCI\\CC_0604, a device of machine.inf, names %ls\n", Name);
        ok(SetupUninstallOEMInfW(Name, SUOI_FORCEDELETE, NULL), "SetupUninstallOEMInfW failed with %lu\n", GetLastError());
    }
    DeleteFileW(InfPath);
    RemoveDirectoryW(Directory);
}

START_TEST(DriverPackageIncludes)
{
    WCHAR GivenInf[MAX_PATH];
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc >= 3)
        MultiByteToWideChar(CP_ACP, 0, argv[2], -1, GivenInf, ARRAYSIZE(GivenInf));
    CheckPublishedPackage(argc >= 3 ? GivenInf : NULL);
    CheckDeviceIdEntries(L"*PNP0C02");
    CheckDeviceIdEntries(L"PCI\\CC_0604");
}
