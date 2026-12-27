/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which ACPI IDs of tpm2.inf UpdateDriverForPlugAndPlayDevices matches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <stdio.h>

#define TPM_HWID  L"ACPI\\INTC6001"
#define MSFT_HWID L"ACPI\\MSFT0101"
#define FIX_PREFIX L"ROOT\\LNTNEWDEVTM"
#define TEST_MAX_ID_LEN 200 /* MAX_DEVICE_ID_LEN of the Windows SDK setupapi.h */

/* Both embedded copies declare the same catalog, so the tested ID is the only
 * text difference; the directive is what lets a third-party copy of the INF
 * enter the driver store (SetupCopyOEMInfW, ERROR_NO_CATALOG_FOR_OEM_INF). */
#define CATALOG_LINE "CatalogFile = lnntpm.cat\r\n"

/* SecurityDevices: the class tpm2.inf declares, the class Windows 11 puts the
 * host's ACPI\INTC6001 TPM in, and the class image/data/hivesys.inf registers
 * into the LiberNT class store. */
static const GUID SecurityDevicesClass = { 0xd94ee5d8, 0xd189, 0x4994, { 0x83, 0xd2, 0xf6, 0x8d, 0x7d, 0x41, 0xb0, 0xe6 } };

static const char OriginalInf[] =
    "[Version]\r\n"
    CATALOG_LINE
    "Signature = \"$Windows NT$\"\r\n"
    "Class = SecurityDevices\r\n"
    "ClassGUID = {D94EE5D8-D189-4994-83D2-F68D7D41B0E6}\r\n"
    "Provider = %LiberNT%\r\n"
    "DriverVer = 08/04/2026,1.0.0.0\r\n"
    "\r\n"
    "[ClassInstall32.NT]\r\n"
    "AddReg = SecurityDevicesClass.NT.AddReg\r\n"
    "\r\n"
    "[SecurityDevicesClass.NT.AddReg]\r\n"
    "; TODO: the class icon Windows 11 shows for security devices\r\n"
    "HKR, , , 0, %SecurityDevicesClassName%\r\n"
    "\r\n"
    "[ControlFlags]\r\n"
    "ExcludeFromSelect = *\r\n"
    "\r\n"
    "[DestinationDirs]\r\n"
    "DefaultDestDir = 12\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%LiberNT% = LiberNT\r\n"
    "\r\n"
    "[LiberNT]\r\n"
    "%Tpm2.DeviceDesc% = Tpm2_Inst,ACPI\\MSFT0101\r\n"
    "\r\n"
    "[Tpm2_Inst.NT]\r\n"
    "CopyFiles = Tpm2_CopyFiles\r\n"
    "\r\n"
    "[Tpm2_CopyFiles]\r\n"
    "tpm2.sys\r\n"
    "\r\n"
    "[Tpm2_Inst.NT.Services]\r\n"
    "AddService = TPM2,0x00000002,Tpm2_Service\r\n"
    "\r\n"
    "[Tpm2_Service]\r\n"
    "DisplayName = %Tpm2.ServiceDesc%\r\n"
    "ServiceType = 1\r\n"
    "StartType = 3\r\n"
    "ErrorControl = 1\r\n"
    "ServiceBinary = %12%\\tpm2.sys\r\n"
    "LoadOrderGroup = Extended Base\r\n"
    "\r\n"
    "[Strings]\r\n"
    "LiberNT = \"LiberNT Project\"\r\n"
    "Tpm2.DeviceDesc = \"Trusted Platform Module 2.0\"\r\n"
    "Tpm2.ServiceDesc = \"LiberNT TPM 2.0 Driver\"\r\n"
    "SecurityDevicesClassName = \"Security devices\"\r\n";

static const char UpdatedInf[] =
    "[Version]\r\n"
    CATALOG_LINE
    "Signature = \"$Windows NT$\"\r\n"
    "Class = SecurityDevices\r\n"
    "ClassGUID = {D94EE5D8-D189-4994-83D2-F68D7D41B0E6}\r\n"
    "Provider = %LiberNT%\r\n"
    "DriverVer = 08/04/2026,1.0.0.0\r\n"
    "\r\n"
    "[ClassInstall32.NT]\r\n"
    "AddReg = SecurityDevicesClass.NT.AddReg\r\n"
    "\r\n"
    "[SecurityDevicesClass.NT.AddReg]\r\n"
    "; TODO: the class icon Windows 11 shows for security devices\r\n"
    "HKR, , , 0, %SecurityDevicesClassName%\r\n"
    "\r\n"
    "[ControlFlags]\r\n"
    "ExcludeFromSelect = *\r\n"
    "\r\n"
    "[DestinationDirs]\r\n"
    "DefaultDestDir = 12\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%LiberNT% = LiberNT\r\n"
    "\r\n"
    "[LiberNT]\r\n"
    "%Tpm2.DeviceDesc% = Tpm2_Inst,ACPI\\MSFT0101,ACPI\\INTC6001\r\n"
    "\r\n"
    "[Tpm2_Inst.NT]\r\n"
    "CopyFiles = Tpm2_CopyFiles\r\n"
    "\r\n"
    "[Tpm2_CopyFiles]\r\n"
    "tpm2.sys\r\n"
    "\r\n"
    "[Tpm2_Inst.NT.Services]\r\n"
    "AddService = TPM2,0x00000002,Tpm2_Service\r\n"
    "\r\n"
    "[Tpm2_Service]\r\n"
    "DisplayName = %Tpm2.ServiceDesc%\r\n"
    "ServiceType = 1\r\n"
    "StartType = 3\r\n"
    "ErrorControl = 1\r\n"
    "ServiceBinary = %12%\\tpm2.sys\r\n"
    "LoadOrderGroup = Extended Base\r\n"
    "\r\n"
    "[Strings]\r\n"
    "LiberNT = \"LiberNT Project\"\r\n"
    "Tpm2.DeviceDesc = \"Trusted Platform Module 2.0\"\r\n"
    "Tpm2.ServiceDesc = \"LiberNT TPM 2.0 Driver\"\r\n"
    "SecurityDevicesClassName = \"Security devices\"\r\n";

static BOOL
WriteTestFile(PCWSTR Path, const char *Content, DWORD Length)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Content, Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    return Result;
}

static BOOL
MultiSzHasId(PCWSTR List, DWORD Bytes, PCWSTR Hwid)
{
    PCWSTR P = List;
    DWORD Used;

    while (Bytes >= sizeof(WCHAR) && *P)
    {
        if (!_wcsicmp(P, Hwid))
            return TRUE;
        Used = (lstrlenW(P) + 1) * sizeof(WCHAR);
        P = (PCWSTR)((PBYTE)P + Used);
        Bytes -= Used;
    }
    return FALSE;
}

/* Search Hwid in a REG_MULTI_SZ device property. An absent property is not an
 * error; a read that fails for another reason, or one whose data the buffer
 * cannot hold and the retry cannot complete, makes the scan incomplete so the
 * caller stops before changing any device. */
/* What made the last scan incomplete: operation, device and error, reported
 * in the skip line so a refusal to run can be diagnosed from the log. */
static PCWSTR ScanFaultName = L"nothing";
static PCWSTR ScanFaultDevice = L"none";
static WCHAR ScanFaultId[TEST_MAX_ID_LEN + 1];
static DWORD ScanFaultError = 0;

static VOID
SetScanFault(PCWSTR Name, DWORD Error)
{
    ScanFaultName = Name;
    ScanFaultError = Error;
}

static BOOL
MultiSzPropHasId(HDEVINFO Set, PSP_DEVINFO_DATA Data, DWORD Prop, PCWSTR Name, PCWSTR Hwid, BOOL *ScanOk)
{
    WCHAR Buffer[512];
    PWSTR Big = NULL;
    DWORD Size = 0;
    BOOL Found = FALSE;

    if (SetupDiGetDeviceRegistryPropertyW(Set, Data, Prop, NULL, (BYTE *)Buffer, sizeof(Buffer), &Size))
    {
        Found = MultiSzHasId(Buffer, Size, Hwid);
    }
    else
    {
        DWORD Error = GetLastError();
        if (Error == ERROR_INSUFFICIENT_BUFFER)
        {
            Big = (PWSTR)LocalAlloc(LPTR, Size);
            if (Big &&
                SetupDiGetDeviceRegistryPropertyW(Set, Data, Prop, NULL, (BYTE *)Big, Size, &Size))
            {
                Found = MultiSzHasId(Big, Size, Hwid);
            }
            else
            {
                *ScanOk = FALSE;
                SetScanFault(Name, GetLastError());
            }
            if (Big)
                LocalFree(Big);
        }
        else if (Error != ERROR_NOT_FOUND && Error != ERROR_INVALID_DATA)
        {
            /* Absent (ERROR_NOT_FOUND) or present-but-unusable content
             * (ERROR_INVALID_DATA, seen on Windows 11 for e.g.
             * ACPI\INTC1046\SEN1 compatible ids) are definitive answers: the
             * device yields no candidate, like Setup API's own matching, and
             * the scan stays complete. Anything else is a query failure and
             * stops the test before it changes a device. */
            *ScanOk = FALSE;
            SetScanFault(Name, Error);
        }
    }
    return Found;
}

/* TRUE when the device is one of this test's own fixture instances. A read
 * failure marks the scan incomplete instead of guessing. */
static BOOL
IsFixtureInstance(HDEVINFO Set, PSP_DEVINFO_DATA Data, BOOL *ScanOk)
{
    WCHAR Id[TEST_MAX_ID_LEN + 1];

    if (!SetupDiGetDeviceInstanceIdW(Set, Data, Id, ARRAYSIZE(Id), NULL))
    {
        *ScanOk = FALSE;
        SetScanFault(L"instance id read", GetLastError());
        return FALSE;
    }
    lstrcpynW(ScanFaultId, Id, ARRAYSIZE(ScanFaultId));
    ScanFaultDevice = ScanFaultId;
    return _wcsnicmp(Id, FIX_PREFIX, ARRAYSIZE(FIX_PREFIX) - 1) == 0;
}

typedef enum
{
    SCAN_ABSENT,
    SCAN_PRESENT,
    SCAN_FAILED
} SCAN_STATUS;

static SCAN_STATUS
ScanForId(PCWSTR Hwid)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    DWORD Index;
    BOOL ScanOk = TRUE;
    BOOL Found = FALSE;

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (Set == INVALID_HANDLE_VALUE)
        return SCAN_FAILED;
    for (Index = 0;; Index++)
    {
        if (!SetupDiEnumDeviceInfo(Set, Index, &Data))
        {
            /* Only the documented end of the list completes the scan. */
            if (GetLastError() != ERROR_NO_MORE_ITEMS)
                ScanOk = FALSE;
            break;
        }
        if (IsFixtureInstance(Set, &Data, &ScanOk))
            continue;
        if (!ScanOk)
            break;
        if (MultiSzPropHasId(Set, &Data, SPDRP_HARDWAREID, L"hardware id read", Hwid, &ScanOk) ||
            (ScanOk && MultiSzPropHasId(Set, &Data, SPDRP_COMPATIBLEIDS, L"compatible id read", Hwid, &ScanOk)))
        {
            Found = TRUE;
            break;
        }
        if (!ScanOk)
            break;
    }
    SetupDiDestroyDeviceInfoList(Set);
    if (!ScanOk)
        return SCAN_FAILED;
    return Found ? SCAN_PRESENT : SCAN_ABSENT;
}

/* Registers one ROOT fixture device and reports its full instance ID, so the
 * cleanup can remove exactly what this run created. */
static BOOL
RegisterTpmDevice(PCWSTR DevInstId, PCWSTR Hwid, PWSTR CreatedId, DWORD CreatedChars)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR HwidList[64];
    HDEVINFO Set;
    DWORD Length, Error;
    BOOL Registered;

    Length = lstrlenW(Hwid);
    if (Length >= ARRAYSIZE(HwidList) - 2)
        return FALSE;
    lstrcpynW(HwidList, Hwid, Length + 1);
    HwidList[Length + 1] = UNICODE_NULL;

    CreatedId[0] = UNICODE_NULL;
    Set = SetupDiCreateDeviceInfoList(&SecurityDevicesClass, NULL);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    Registered = SetupDiCreateDeviceInfoW(Set, DevInstId, &SecurityDevicesClass, NULL, NULL, DICD_GENERATE_ID, &Data) &&
                 SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)HwidList,
                                                   (Length + 2) * sizeof(WCHAR)) &&
                 SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
    if (Registered)
        Registered = SetupDiGetDeviceInstanceIdW(Set, &Data, CreatedId, CreatedChars, NULL);
    Error = GetLastError();
    SetupDiDestroyDeviceInfoList(Set);
    SetLastError(Error);
    if (!Registered)
        CreatedId[0] = UNICODE_NULL;
    return Registered;
}

static BOOL
FindTpmDevice(PCWSTR Prefix, HDEVINFO *Set, SP_DEVINFO_DATA *Data)
{
    WCHAR InstanceId[TEST_MAX_ID_LEN + 1];
    DWORD Index, PrefixLen = lstrlenW(Prefix);

    *Set = SetupDiGetClassDevsW(&SecurityDevicesClass, NULL, NULL, 0);
    if (*Set == INVALID_HANDLE_VALUE)
        return FALSE;
    Data->cbSize = sizeof(*Data);
    for (Index = 0; SetupDiEnumDeviceInfo(*Set, Index, Data); Index++)
    {
        if (SetupDiGetDeviceInstanceIdW(*Set, Data, InstanceId, ARRAYSIZE(InstanceId), NULL) &&
            _wcsnicmp(InstanceId, Prefix, PrefixLen) == 0)
        {
            return TRUE;
        }
    }
    SetupDiDestroyDeviceInfoList(*Set);
    *Set = INVALID_HANDLE_VALUE;
    return FALSE;
}

static BOOL
RemoveDeviceById(PCWSTR InstanceId)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    WCHAR Id[TEST_MAX_ID_LEN + 1];
    DWORD Index;
    BOOL Removed = FALSE;

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        if (SetupDiGetDeviceInstanceIdW(Set, &Data, Id, ARRAYSIZE(Id), NULL) &&
            !_wcsicmp(Id, InstanceId))
        {
            Removed = SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
            break;
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    if (!Removed && GetLastError() == ERROR_NO_MORE_ITEMS)
        SetLastError(ERROR_NOT_FOUND);
    return Removed;
}

/* Bounded sweep of fixture-prefixed devices: a failed removal stops the loop
 * instead of spinning, and the end state is checked. */
static VOID
SweepFixtureDevices(PCWSTR Prefix)
{
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    int Attempt;

    for (Attempt = 0; Attempt < 8; Attempt++)
    {
        if (!FindTpmDevice(Prefix, &Set, &Data))
            return;
        if (!SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data))
        {
            ok(0, "removing a leftover device under %ls failed: %lu\n", Prefix, GetLastError());
            SetupDiDestroyDeviceInfoList(Set);
            break;
        }
        SetupDiDestroyDeviceInfoList(Set);
    }
    if (!FindTpmDevice(Prefix, &Set, &Data))
        return;
    SetupDiDestroyDeviceInfoList(Set);
    ok(0, "devices under %ls remain after %d bounded removal attempts\n", Prefix, Attempt);
}

static VOID
GetDeviceService(PCWSTR Prefix, PWSTR Service, DWORD Count)
{
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    DWORD Type;

    Service[0] = UNICODE_NULL;
    if (!FindTpmDevice(Prefix, &Set, &Data))
        return;
    SetupDiGetDeviceRegistryPropertyW(Set, &Data, SPDRP_SERVICE, &Type, (BYTE *)Service,
                                      (Count - 1) * sizeof(WCHAR), NULL);
    Service[Count - 1] = UNICODE_NULL;
    SetupDiDestroyDeviceInfoList(Set);
}

static BOOL
CheckMatch(PCWSTR InfPath, PCWSTR Hwid, PCWSTR Prefix, BOOL Expected, PCWSTR ExpectedService, int Line)
{
    WCHAR Service[64];
    BOOL Reboot = FALSE, Ret;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Ret = UpdateDriverForPlugAndPlayDevicesW(NULL, Hwid, InfPath, INSTALLFLAG_FORCE, &Reboot);
    Error = GetLastError();
    ok_(__FILE__, Line)(Ret == Expected, "UpdateDriverForPlugAndPlayDevicesW(%ls, %ls) returned %d (error %lu), expected %d\n",
                        Hwid, InfPath, Ret, Error, Expected);
    if (!Expected)
        ok_(__FILE__, Line)(Error == ERROR_NO_MORE_ITEMS, "error %lu, expected %lu\n", Error,
                            (DWORD)ERROR_NO_MORE_ITEMS);
    GetDeviceService(Prefix, Service, ARRAYSIZE(Service));
    ok_(__FILE__, Line)(!wcscmp(Service, ExpectedService), "service '%ls', expected '%ls'\n", Service, ExpectedService);
    return Ret && Expected;
}

#define MAX_PUBLISHED 256

typedef struct _OEM_SNAPSHOT
{
    WCHAR Names[MAX_PUBLISHED][64];
    DWORD Count;
    DWORD FirstError;
    DWORD NextError;
    BOOL Complete;
} OEM_SNAPSHOT, *POEM_SNAPSHOT;

/* Lists %windir%\INF\oem*.inf, the names of the driver packages published on
 * the machine. Complete stays FALSE when the listing stopped early or the
 * directory holds more entries than the snapshot can hold. */
static VOID
SnapshotPublishedInfs(PCWSTR InfDir, POEM_SNAPSHOT Snapshot)
{
    WIN32_FIND_DATAW Find;
    WCHAR Pattern[MAX_PATH];
    HANDLE Search;

    Snapshot->Count = 0;
    Snapshot->Complete = FALSE;
    Snapshot->FirstError = 0;
    Snapshot->NextError = 0;
    if (lstrlenW(InfDir) + 10 >= ARRAYSIZE(Pattern))
        return;
    wsprintfW(Pattern, L"%s\\oem*.inf", InfDir);
    Search = FindFirstFileW(Pattern, &Find);
    if (Search == INVALID_HANDLE_VALUE)
    {
        /* An empty listing is complete: a wildcard with no match ends the
         * first query with ERROR_FILE_NOT_FOUND (measured on Windows 11,
         * NTFS, existing directory; LiberNT kernel32 agrees) and
         * ERROR_NO_MORE_FILES is the documented end-of-search code. Only an
         * unreachable path (ERROR_PATH_NOT_FOUND) or anything else means the
         * snapshot cannot be trusted to diff. */
        Snapshot->FirstError = GetLastError();
        Snapshot->Complete = Snapshot->FirstError == ERROR_FILE_NOT_FOUND ||
                             Snapshot->FirstError == ERROR_NO_MORE_FILES;
        return;
    }
    do
    {
        if (Snapshot->Count >= ARRAYSIZE(Snapshot->Names))
        {
            FindClose(Search);
            return;
        }
        lstrcpynW(Snapshot->Names[Snapshot->Count], Find.cFileName,
                  ARRAYSIZE(Snapshot->Names[0]));
        Snapshot->Count++;
    } while (FindNextFileW(Search, &Find));
    Snapshot->NextError = GetLastError();
    Snapshot->Complete = Snapshot->NextError == ERROR_NO_MORE_FILES;
    FindClose(Search);
}

/* Identifies this test's published copies by the unique catalog name both
 * embedded INFs declare, so cleanup never uninstalls an unrelated package. */
static BOOL
InfDeclaresOurPackage(PCWSTR Path)
{
    static char Text[65536];
    DWORD Read = 0;
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!ReadFile(File, Text, sizeof(Text) - 1, &Read, NULL))
        Read = 0;
    CloseHandle(File);
    Text[Read] = 0;
    return strstr(Text, "lnntpm.cat") != NULL && strstr(Text, "ACPI\\MSFT0101") != NULL;
}

/* Uninstalls the packages the install added, found by snapshotting the driver
 * store's INF directory before the test and diffing after it: cleanup publishes
 * nothing itself (SetupCopyOEMInfW would create a second package just to delete
 * one). Installed says a positive match installed one of our INFs, so not
 * identifying it is a visible failure instead of a silent leak. */
static VOID
UninstallNewPackages(PCWSTR InfDir, POEM_SNAPSHOT Before, BOOL Installed)
{
    OEM_SNAPSHOT After;
    DWORD New = 0, Identified = 0;
    DWORD I, J;

    SnapshotPublishedInfs(InfDir, &After);
    if (!Before->Complete || !After.Complete)
    {
        ok(0, "the %ls\\oem*.inf snapshot did not complete (before %d, after %d; first error %lu/%lu, next error %lu/%lu), not uninstalling anything\n",
           InfDir, Before->Complete, After.Complete, Before->FirstError, After.FirstError,
           Before->NextError, After.NextError);
        return;
    }
    for (I = 0; I < After.Count; I++)
    {
        BOOL Seen = FALSE;
        WCHAR Full[MAX_PATH];

        for (J = 0; J < Before->Count; J++)
        {
            if (!_wcsicmp(Before->Names[J], After.Names[I]))
            {
                Seen = TRUE;
                break;
            }
        }
        if (Seen)
            continue;
        New++;
        wsprintfW(Full, L"%s\\%s", InfDir, After.Names[I]);
        if (!InfDeclaresOurPackage(Full))
            continue;
        Identified++;
        ok(SetupUninstallOEMInfW(After.Names[I], SUOI_FORCEDELETE, NULL),
           "SetupUninstallOEMInfW(%ls) failed: %lu\n", After.Names[I], GetLastError());
    }
    if (Installed && Identified == 0)
        ok(0, "the test installed a package but no new oem*.inf declares it (%lu new files)\n", New);
}

/* Every line of the updated copy that the original text lacks carries the
 * tested ID: the binding rule is the only difference between the two INFs. */
static BOOL
OnlyTestedLinesDiffer(void)
{
    static char Line[256];
    const char *P = UpdatedInf, *Q;
    DWORD Len;

    while (*P)
    {
        Q = strstr(P, "\r\n");
        Len = Q ? (DWORD)(Q - P) : (DWORD)strlen(P);
        if (Len != 0 && Len < sizeof(Line))
        {
            memcpy(Line, P, Len);
            Line[Len] = 0;
            if (!strstr(OriginalInf, Line) && !strstr(Line, "ACPI\\INTC6001"))
                return FALSE;
        }
        P = Q ? Q + 2 : P + Len;
    }
    return TRUE;
}

/* And no line of the original copy is gone from the updated one: the change
 * adds the tested ID without dropping or rewriting a master rule. */
static BOOL
NoOriginalLineIsLost(void)
{
    static char Line[256];
    const char *P = OriginalInf, *Q;
    DWORD Len;

    while (*P)
    {
        Q = strstr(P, "\r\n");
        Len = Q ? (DWORD)(Q - P) : (DWORD)strlen(P);
        if (Len != 0 && Len < sizeof(Line))
        {
            memcpy(Line, P, Len);
            Line[Len] = 0;
            if (!strstr(UpdatedInf, Line))
                return FALSE;
        }
        P = Q ? Q + 2 : P + Len;
    }
    return TRUE;
}

START_TEST(TpmIntelIdMatching)
{
    WCHAR Dir[MAX_PATH], Orig[MAX_PATH], Upd[MAX_PATH], Sys[MAX_PATH], SysFile[MAX_PATH], TpmSys[MAX_PATH];
    WCHAR Win[MAX_PATH], InfDir[MAX_PATH], TempBase[MAX_PATH], Cand[MAX_PATH];
    WCHAR ServiceA[64], ServiceB[64];
    WCHAR Created[2][TEST_MAX_ID_LEN + 1];
    OEM_SNAPSHOT Before;
    SCAN_STATUS Tested, Existing;
    DWORD Length, BaseLen, Index, Pid;
    BOOL HaveInfDir = FALSE, Installed = FALSE, InstalledA, InstalledOrigMsft, InstalledUpdMsft;
    BOOL RegisteredA, RegisteredB;
    int Attempt;

    Created[0][0] = Created[1][0] = UNICODE_NULL;

    /* The two embedded INFs differ exactly in the tested ID: the catalog
     * declaration, which the driver store requires of any third-party copy,
     * is identical in both, so it cannot decide anything the test measures. */
    ok(!strstr(OriginalInf, "INTC6001"), "the original INF unexpectedly binds INTC6001\n");
    ok(strstr(UpdatedInf, "ACPI\\INTC6001") != NULL, "the updated INF lacks the INTC6001 binding\n");
    ok(strstr(UpdatedInf, "Tpm2_Inst,ACPI\\MSFT0101,ACPI\\INTC6001") != NULL, "the updated INF does not carry the exact binding line of the change\n");
    ok(strstr(OriginalInf, "ACPI\\MSFT0101") != NULL, "the original INF lacks the MSFT0101 binding\n");
    ok(strstr(UpdatedInf, "ACPI\\MSFT0101") != NULL, "the updated INF dropped the MSFT0101 binding\n");
    ok(strstr(OriginalInf, CATALOG_LINE) != NULL, "the original INF lacks the shared catalog declaration\n");
    ok(strstr(UpdatedInf, CATALOG_LINE) != NULL, "the updated INF lacks the shared catalog declaration\n");
    ok(strstr(UpdatedInf, "AddService = TPM2,") != NULL, "the updated INF does not declare the TPM2 service\n");
    ok(OnlyTestedLinesDiffer(), "the two INF copies differ in more than the tested ID\n");
    ok(NoOriginalLineIsLost(), "the updated INF drops or rewrites a line of the original\n");

    /* Guard first, before anything changes a device: a scan that did not
     * complete stops the test, and fixture instances of an earlier aborted
     * run never trip it (the scan skips the fixture prefix), so the sweep
     * below can only run after the machine was seen whole. */
    Tested = ScanForId(TPM_HWID);
    Existing = ScanForId(MSFT_HWID);
    if (Tested == SCAN_FAILED || Existing == SCAN_FAILED)
    {
        skip("the device scan did not complete (%ls on %ls, error %lu), the test must not change devices\n",
             ScanFaultName, ScanFaultDevice, ScanFaultError);
        return;
    }
    if (Tested == SCAN_PRESENT || Existing == SCAN_PRESENT)
    {
        skip("A TPM 2.0 device with one of the tested ACPI IDs is present, the test must not touch it\n");
        return;
    }
    SweepFixtureDevices(FIX_PREFIX);

    Length = GetSystemDirectoryW(Sys, ARRAYSIZE(Sys));
    ok(Length != 0, "GetSystemDirectoryW failed: %lu\n", GetLastError());
    if (!Length)
        return;
    wsprintfW(SysFile, L"%s\\drivers\\tpm2.sys", Sys);

    /* A unique, length-checked directory: the name carries the process id and
     * a random suffix retried on collision, and the paths that go into the
     * Setup APIs are kept inside MAX_PATH. */
    if (!GetTempPathW(ARRAYSIZE(TempBase), TempBase))
    {
        skip("GetTempPathW failed: %lu\n", GetLastError());
        return;
    }
    BaseLen = lstrlenW(TempBase);
    if (BaseLen + 48 >= ARRAYSIZE(TempBase))
    {
        skip("the temp path leaves no room for a unique test directory\n");
        return;
    }
    Pid = GetCurrentProcessId();
    srand(GetTickCount() ^ Pid);
    Dir[0] = UNICODE_NULL;
    for (Attempt = 0; Attempt < 8; Attempt++)
    {
        DWORD Error;

        wsprintfW(Cand, L"%slntnewdevtm-%lu-%lu", TempBase, Pid, (DWORD)rand());
        if (lstrlenW(Cand) + 14 >= ARRAYSIZE(Cand)) /* longest file: lnttpmorig.inf */
            continue;
        if (CreateDirectoryW(Cand, NULL))
        {
            lstrcpynW(Dir, Cand, ARRAYSIZE(Dir));
            break;
        }
        Error = GetLastError();
        if (Error != ERROR_ALREADY_EXISTS)
        {
            ok(0, "creating the test directory %ls failed: %lu\n", Cand, Error);
            return;
        }
    }
    if (!Dir[0])
    {
        ok(0, "every candidate test directory name already existed\n");
        return;
    }

    wsprintfW(TpmSys, L"%s\\tpm2.sys", Dir);
    if (!CopyFileW(SysFile, TpmSys, FALSE))
    {
        skip("No tpm2.sys in %ls (error %lu)\n", SysFile, GetLastError());
        RemoveDirectoryW(Dir);
        return;
    }
    wsprintfW(Orig, L"%s\\lnttpmorig.inf", Dir);
    wsprintfW(Upd, L"%s\\lnttpmupd.inf", Dir);
    ok(WriteTestFile(Orig, OriginalInf, sizeof(OriginalInf) - 1), "Writing the original INF failed: %lu\n", GetLastError());
    ok(WriteTestFile(Upd, UpdatedInf, sizeof(UpdatedInf) - 1), "Writing the updated INF failed: %lu\n", GetLastError());

    /* Snapshot the published packages so cleanup can uninstall exactly what
     * the install below adds, without publishing anything itself. */
    Length = GetWindowsDirectoryW(Win, ARRAYSIZE(Win));
    if (Length && lstrlenW(Win) + 5 < ARRAYSIZE(InfDir))
    {
        wsprintfW(InfDir, L"%s\\INF", Win);
        SnapshotPublishedInfs(InfDir, &Before);
        HaveInfDir = TRUE;
    }
    else if (!HaveInfDir)
    {
        ok(0, "cannot locate the Windows INF directory to snapshot the driver store: %lu\n", GetLastError());
    }

    RegisteredA = RegisterTpmDevice(L"LNTNEWDEVTMA", TPM_HWID, Created[0], ARRAYSIZE(Created[0]));
    RegisteredB = RegisterTpmDevice(L"LNTNEWDEVTMB", MSFT_HWID, Created[1], ARRAYSIZE(Created[1]));
    if (!RegisteredA || !RegisteredB)
    {
        if (GetLastError() == ERROR_ACCESS_DENIED)
            skip("Creating devices needs an administrator\n");
        else
            ok(0, "Creating the test devices failed: %lu\n", GetLastError());
    }
    else
    {
        /* Devices the installer may have bound on registration keep whatever they had */
        GetDeviceService(L"ROOT\\LNTNEWDEVTMA", ServiceA, ARRAYSIZE(ServiceA));
        GetDeviceService(L"ROOT\\LNTNEWDEVTMB", ServiceB, ARRAYSIZE(ServiceB));

        /* Before, on an untouched fixture: the master text does not match the
         * Intel TPM and keeps its own service state. Then the bindings: the
         * branch text binds ACPI\INTC6001 to the TPM2 service, the master
         * text still binds ACPI\MSFT0101 to it, and the branch text keeps
         * that rule too. */
        CheckMatch(Orig, TPM_HWID, L"ROOT\\LNTNEWDEVTMA", FALSE, ServiceA, __LINE__);
        InstalledA = CheckMatch(Upd, TPM_HWID, L"ROOT\\LNTNEWDEVTMA", TRUE, L"TPM2", __LINE__);
        InstalledOrigMsft = CheckMatch(Orig, MSFT_HWID, L"ROOT\\LNTNEWDEVTMB", TRUE, L"TPM2", __LINE__);
        InstalledUpdMsft = CheckMatch(Upd, MSFT_HWID, L"ROOT\\LNTNEWDEVTMB", TRUE, L"TPM2", __LINE__);
        Installed = InstalledA || InstalledOrigMsft || InstalledUpdMsft;
    }

    /* Cleanup: the tracked instances, then the package diff, then a verified
     * bounded sweep as the net for anything untracked. */
    for (Index = 0; Index < ARRAYSIZE(Created); Index++)
    {
        if (!Created[Index][0])
            continue;
        ok(RemoveDeviceById(Created[Index]), "removing the tracked device %ls failed: %lu\n",
           Created[Index], GetLastError());
    }
    if (HaveInfDir)
        UninstallNewPackages(InfDir, &Before, Installed);
    SweepFixtureDevices(FIX_PREFIX);
    DeleteFileW(Orig);
    DeleteFileW(Upd);
    DeleteFileW(TpmSys);
    ok(RemoveDirectoryW(Dir), "removing the test directory %ls failed: %lu\n", Dir, GetLastError());
}
