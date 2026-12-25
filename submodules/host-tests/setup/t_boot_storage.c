/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that fresh Setup registers the boot driver while the target hive is mounted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#undef NULL
#define NULL 0
#define _In_
#define _Inout_
#define _Out_writes_(size)
#define _Out_writes_bytes_(size)
#define _Inout_updates_(size)
#define MAX_PATH 260
#define MAX_DEVICE_ID_LEN 200
#define MAX_INF_SECTION_NAME_LENGTH 255
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define UNICODE_NULL L'\0'
#define NT_SUCCESS(s) ((s) >= 0)
#define FAILED(s) ((s) < 0)
#define ERROR_SUCCESS 0
#define ERROR_ACCESS_DENIED 5
#define ERROR_NOT_SUPPORTED 50
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_BUFFER_OVERFLOW 111
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_INVALID_DATA 13
#define ERROR_NOT_FOUND 1168
#define ERROR_NO_MORE_ITEMS 259
#define ERROR_LINE_NOT_FOUND 0xe0000102u
#define REG_BINARY 3
#define REG_EXPAND_SZ 2
#define RRF_RT_REG_BINARY 8
#define RRF_RT_REG_SZ 2
#define RRF_RT_REG_EXPAND_SZ 4
#define RRF_RT_REG_DWORD 16
#define RRF_NOEXPAND 0x10000000
#define KEY_READ 1
#define KEY_SET_VALUE 2
#define KEY_WRITE 4
#define KEY_ALL_ACCESS 7
#define SERVICE_KERNEL_DRIVER 1
#define SERVICE_BOOT_START 0
#define SERVICE_DEMAND_START 3
#define OBJ_CASE_INSENSITIVE 0x40
#define FILE_READ_ATTRIBUTES 0x80
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SHARE_DELETE 4
#define FILE_NON_DIRECTORY_FILE 0x40
#define INF_STYLE_WIN4 2
#define INVALID_HANDLE_VALUE (-1)
#define TRUE 1
#define FALSE 0
#define VOID void
#define HEAP_ZERO_MEMORY 8
#define REGISTRY_SETUP_MACHINE L"Machine\\"
#define REGISTRY_SETUP_USER L"User\\"
#define SecureZeroMemory(p, n) memset(p, 0, n)
#define HeapAlloc(heap, flags, size) calloc(1, size)
#define HeapFree(heap, flags, p) free(p)
#define RTL_CONSTANT_STRING(s) { s, sizeof(s) - sizeof(WCHAR) }
#define InitializeObjectAttributes(a, n, f, r, s) (*(a) = (n)->Buffer)

typedef uint32_t DWORD;
typedef unsigned int UINT;
typedef long LONG;
typedef int BOOL;
typedef int HKEY, HANDLE, HINF, IO_STATUS_BLOCK;
typedef struct { unsigned Line; } INFCONTEXT;
typedef unsigned char BYTE;
typedef int NTSTATUS;
typedef size_t SIZE_T;
typedef const wchar_t *PCWSTR;
typedef wchar_t *PWSTR;
typedef wchar_t WCHAR;
typedef PCWSTR OBJECT_ATTRIBUTES;
typedef struct { PWSTR Buffer; size_t Length; } UNICODE_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct
{
    PCWSTR InstallationDirectory;
    UNICODE_STRING DestinationPath;
    UNICODE_STRING DestinationRootPath;
} USETUP_DATA;
typedef struct
{
    USETUP_DATA USetupData;
    int bUpgrade;
    int bUnattend;
    WCHAR ComputerName[16], UserName[16], Password[16];
    unsigned long TimeZoneIndex;
    unsigned AutoDaylight;
} SETUPDATA, *PSETUPDATA;
typedef struct { unsigned DiskNumber; UNICODE_STRING DriverName; } DISKENTRY;
typedef struct { DISKENTRY *DiskEntry; } PARTENTRY;
typedef struct { struct { PCWSTR DeviceName; } Info; } VOLENTRY;

static DISKENTRY Disk = { 4, RTL_CONSTANT_STRING(L"vioscsi") };
static PARTENTRY Part = { &Disk }, *InstallPartition = &Part;
static VOLENTRY Volume = { { L"TargetVolume" } }, *InstallVolume = &Volume;
static int InstallVolumeFormatted, Mounted, Configured, Secured;

static int StringCchCopyNW(PWSTR Buffer, SIZE_T Size, PCWSTR Source, SIZE_T Length)
{
    if (Length >= Size)
        return -1;
    wcsncpy(Buffer, Source, Length);
    Buffer[Length] = 0;
    return 0;
}

static int StringCchCopyW(PWSTR Buffer, SIZE_T Size, PCWSTR Source)
{
    return StringCchCopyNW(Buffer, Size, Source, wcslen(Source));
}

static int StringCchCatW(PWSTR Buffer, SIZE_T Size, PCWSTR Source)
{
    SIZE_T Used = wcslen(Buffer);
    return StringCchCopyW(Buffer + Used, Size - Used, Source);
}

static int StringCchPrintfW(PWSTR Buffer, SIZE_T Size, PCWSTR Format, ...)
{
    WCHAR NativeFormat[512];
    SIZE_T Out = 0;
    va_list Args;
    int Result;

    for (SIZE_T In = 0; Format[In]; In++)
    {
        assert(Out + 2 < ARRAYSIZE(NativeFormat));
        if (Format[In] == L's' &&
            ((In && Format[In - 1] == L'%') || (In >= 3 && !wcsncmp(&Format[In - 3], L"%.*", 3))))
            NativeFormat[Out++] = L'l';
        NativeFormat[Out++] = Format[In];
    }
    NativeFormat[Out] = 0;
    va_start(Args, Format);
    Result = vswprintf(Buffer, Size, NativeFormat, Args);
    va_end(Args);
    return Result;
}

static int _wcsnicmp(PCWSTR Left, PCWSTR Right, SIZE_T Count)
{
    for (SIZE_T Index = 0; Index < Count; Index++)
    {
        if (towlower(Left[Index]) != towlower(Right[Index]))
            return 1;
        if (!Left[Index])
            break;
    }
    return 0;
}

static int _wcsicmp(PCWSTR Left, PCWSTR Right)
{
    return _wcsnicmp(Left, Right, wcslen(Right) + 1);
}

static NTSTATUS MountTargetRegistry(USETUP_DATA *Setup)
{
    (void)Setup;
    assert(!Mounted);
    Mounted = 1;
    return 0;
}

static VOID UnmountTargetRegistry(VOID)
{
    assert(Mounted);
    Mounted = 0;
}

static DWORD RunTargetConfiguration(PCWSTR Settings)
{
    (void)Settings;
    assert(Mounted);
    Configured++;
    return ERROR_SUCCESS;
}

static DWORD RtlNtStatusToDosError(NTSTATUS Status) { return (DWORD)-Status; }

static NTSTATUS InstallApplyFileSecurity(PCWSTR VolumeRoot, PCWSTR Directory, int Formatted)
{
    (void)VolumeRoot;
    (void)Directory;
    (void)Formatted;
    assert(!Mounted);
    Secured++;
    return 0;
}

static NTSTATUS ApplyUpgradeFileSecurity(USETUP_DATA *Setup)
{
    (void)Setup;
    assert(!Mounted);
    Secured++;
    return 0;
}

enum
{
    HKEY_LOCAL_MACHINE = 1, LiveSystem, TargetSystem, LiveService, TargetService,
    LiveDatabase, TargetDatabase, LiveInf, TargetInf, LivePackage, TargetPackage,
    Descriptors, Bus, Model, TargetId, TargetFile, Configurations, Filters
};
static const WCHAR Inf[] = L"oem3.inf";
static const WCHAR InfPath[] = L"DriverInfFiles\\oem3.inf";
static const WCHAR Package[] = L"vioscsi.inf_amd64_example";
static const WCHAR PackagePath[] = L"DriverPackages\\vioscsi.inf_amd64_example";
static const WCHAR ServicePath[] = L"CurrentControlSet\\Services\\vioscsi";
static const WCHAR IdPath[] = L"DeviceIds\\PCI\\VEN_1AF4&DEV_1048";
static const WCHAR Image[] = L"system32\\drivers\\vioscsi.sys";
static const DWORD LiveMapping = 0x00006101;
static DWORD TargetMapping, LiveStart, LastError;
static BOOL MappingExists, TargetBinary, ServiceExists, ServiceEnum, InfCopied, PackageCopied;
static BOOL FailServiceCopy, FailImageWrite, ExtraService, ExtraFilter, RecordedFilter, InfNeeds, InfInclude;
static DWORD TargetStart;
static WCHAR TargetImage[MAX_PATH];
static unsigned OpenHandles;

static HANDLE Open(HANDLE Handle)
{
    OpenHandles++;
    return Handle;
}

static NTSTATUS NtClose(HANDLE Handle)
{
    assert(Handle > HKEY_LOCAL_MACHINE && OpenHandles);
    OpenHandles--;
    return ERROR_SUCCESS;
}

static NTSTATUS NtOpenKey(HANDLE *Key, DWORD Access, const OBJECT_ATTRIBUTES *Attributes)
{
    assert(Mounted && !Configured && Access == (KEY_READ | KEY_WRITE));
    assert(!wcscmp(*Attributes, REGISTRY_SETUP_MACHINE L"SYSTEM"));
    *Key = Open(TargetSystem);
    return ERROR_SUCCESS;
}

static void RtlInitUnicodeString(UNICODE_STRING *Name, PWSTR Buffer)
{
    Name->Buffer = Buffer;
    Name->Length = wcslen(Buffer) * sizeof(WCHAR);
}

static NTSTATUS CombinePaths(PWSTR Buffer, SIZE_T Size, unsigned Count, PCWSTR Base, PCWSTR Path)
{
    assert(Count == 2);
    return StringCchPrintfW(Buffer, Size, L"%s\\%s", Base, Path);
}

static NTSTATUS NtOpenFile(HANDLE *File, DWORD Access, const OBJECT_ATTRIBUTES *Attributes,
                           IO_STATUS_BLOCK *IoStatus, DWORD Sharing, DWORD Options)
{
    (void)IoStatus;
    assert(Access == FILE_READ_ATTRIBUTES && Options == FILE_NON_DIRECTORY_FILE);
    assert(Sharing == (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE));
    assert(!wcscmp(*Attributes, L"TargetVolume\\Windows\\system32\\drivers\\vioscsi.sys"));
    if (!TargetBinary)
        return -ERROR_FILE_NOT_FOUND;
    *File = Open(TargetFile);
    return ERROR_SUCCESS;
}

static DWORD FindBootDriverInf(unsigned DiskNumber, PCWSTR Name, PWSTR File, DWORD Size)
{
    assert(DiskNumber == Disk.DiskNumber && !_wcsicmp(Name, L"vioscsi"));
    assert(Size >= sizeof(Inf));
    wcscpy(File, Inf);
    return ERROR_SUCCESS;
}

static DWORD GetLastError(void)
{
    return LastError;
}

static HINF SetupOpenInfFileW(PCWSTR File, PCWSTR Class, DWORD Style, UINT *ErrorLine)
{
    assert(!wcscmp(File, Inf) && !Class && Style == INF_STYLE_WIN4 && !ErrorLine);
    return Open(LiveInf);
}

static void SetupCloseInfFile(HINF File)
{
    assert(File == LiveInf);
    NtClose(File);
}

static BOOL SetupEnumInfSectionsW(HINF File, UINT Index, PWSTR Section, UINT Size, UINT *Needed)
{
    static const PCWSTR Sections[] = { L"scsi_inst", L"scsi_inst.Services", L"scsi_inst.Filters" };
    assert(File == LiveInf && !Needed);
    if (Index == ARRAYSIZE(Sections))
    {
        LastError = ERROR_NO_MORE_ITEMS;
        return FALSE;
    }
    assert(Index < ARRAYSIZE(Sections) && Size > wcslen(Sections[Index]));
    wcscpy(Section, Sections[Index]);
    return TRUE;
}

static BOOL SetupFindFirstLineW(HINF File, PCWSTR Section, PCWSTR Key, INFCONTEXT *Line)
{
    assert(File == LiveInf);
    Line->Line = 0;
    if (!wcscmp(Key, L"AddService") && !wcscmp(Section, L"scsi_inst.Services"))
        return TRUE;
    if (!wcscmp(Key, L"Needs") && !wcscmp(Section, L"scsi_inst.Services") && InfNeeds)
        return TRUE;
    if (!wcscmp(Key, L"Include") && !wcscmp(Section, L"scsi_inst.Services") && InfInclude)
        return TRUE;
    if (!wcscmp(Key, L"AddFilter") && !wcscmp(Section, L"scsi_inst.Filters") && ExtraFilter)
        return TRUE;
    LastError = ERROR_LINE_NOT_FOUND;
    return FALSE;
}

static BOOL SetupFindNextMatchLineW(INFCONTEXT *Previous, PCWSTR Key, INFCONTEXT *Line)
{
    assert(!wcscmp(Key, L"AddService"));
    if (!Previous->Line && ExtraService)
    {
        Line->Line = 1;
        return TRUE;
    }
    LastError = ERROR_LINE_NOT_FOUND;
    return FALSE;
}

static BOOL SetupGetStringFieldW(INFCONTEXT *Line, DWORD Field, PWSTR Buffer, DWORD Size, DWORD *Needed)
{
    assert(Field == 1 && !Needed);
    return !StringCchCopyW(Buffer, Size, Line->Line ? L"BootFilter" : L"VIOSCSI");
}

static LONG RegEnumKeyExW(HKEY Key, DWORD Index, PWSTR Name, DWORD *Size,
                         void *Reserved, PWSTR Class, DWORD *ClassSize, void *Time)
{
    PCWSTR ChildName;
    (void)Reserved;
    (void)Class;
    (void)ClassSize;
    (void)Time;
    assert(Key == Descriptors || Key == Bus || Key == Model || Key == Configurations);
    if (Index || Key == Model)
        return ERROR_NO_MORE_ITEMS;
    if (Key == Configurations)
        ChildName = L"scsi_inst";
    else
        ChildName = Key == Descriptors ? L"PCI" : L"VEN_1AF4&DEV_1048";
    assert(*Size > wcslen(ChildName));
    wcscpy(Name, ChildName);
    *Size = (DWORD)wcslen(Name);
    return ERROR_SUCCESS;
}

static LONG RegOpenKeyExW(HKEY Parent, PCWSTR Name, DWORD Options, DWORD Access, HKEY *Key)
{
    static const struct { HKEY Parent, Key; PCWSTR Path; } Keys[] =
    {
        { HKEY_LOCAL_MACHINE, LiveSystem, L"SYSTEM" },
        { LiveSystem, LiveService, ServicePath },
        { LiveSystem, LiveDatabase, L"DriverDatabase" },
        { LiveDatabase, LiveInf, InfPath },
        { LiveDatabase, LivePackage, PackagePath },
        { LiveDatabase, Descriptors, L"DriverPackages\\vioscsi.inf_amd64_example\\Descriptors" },
        { LiveDatabase, Configurations, L"DriverPackages\\vioscsi.inf_amd64_example\\Configurations" },
        { Descriptors, Bus, L"PCI" },
        { Bus, Model, L"VEN_1AF4&DEV_1048" }
    };
    assert(!Options && Access == KEY_READ);
    for (SIZE_T Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        if (Parent == Keys[Index].Parent && !wcscmp(Name, Keys[Index].Path))
        {
            *Key = Open(Keys[Index].Key);
            return ERROR_SUCCESS;
        }
    }
    if (Parent == TargetSystem && ServiceExists && !wcscmp(Name, ServicePath))
    {
        *Key = Open(TargetService);
        return ERROR_SUCCESS;
    }
    if (Parent == Configurations && RecordedFilter && !wcscmp(Name, L"scsi_inst\\Filters"))
    {
        *Key = Open(Filters);
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

static LONG RegQueryValueExW(HKEY Key, PCWSTR Name, void *Reserved, DWORD *Type, BYTE *Data, DWORD *Size)
{
    assert(!Reserved && !Type && !Data && !Size && !wcscmp(Name, L"Configuration"));
    return Key == Model ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

static LONG RegGetValueW(HKEY Key, PCWSTR Path, PCWSTR Name, DWORD Flags, DWORD *Type, void *Data, DWORD *Size)
{
    const void *Value;
    DWORD Length;
    static const DWORD DriverType = SERVICE_KERNEL_DRIVER;
    static const WCHAR LiveImage[] = L"\\SystemRoot\\system32\\drivers\\vioscsi.sys";

    assert(!Type);
    if (!Path)
    {
        assert(Key == LiveService);
        Length = sizeof(DWORD);
        if (!wcscmp(Name, L"Type"))
            Value = &DriverType;
        else if (!wcscmp(Name, L"Start"))
            Value = &LiveStart;
        else
        {
            assert(!wcscmp(Name, L"ImagePath"));
            assert(Flags == (RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND));
            Value = LiveImage;
            Length = sizeof(LiveImage);
        }
    }
    else if (!wcscmp(Name, L"Active"))
    {
        assert(Key == LiveDatabase && !wcscmp(Path, InfPath) && Flags == RRF_RT_REG_SZ);
        Value = Package;
        Length = sizeof(Package);
    }
    else
    {
        assert(Key == LiveDatabase && Flags == RRF_RT_REG_BINARY);
        assert(!wcscmp(Path, IdPath) && !wcscmp(Name, Inf));
        if (!MappingExists)
            return ERROR_FILE_NOT_FOUND;
        Value = &LiveMapping;
        Length = sizeof(LiveMapping);
    }
    assert(*Size >= Length);
    memcpy(Data, Value, Length);
    *Size = Length;
    return ERROR_SUCCESS;
}

static LONG RegCreateKeyExW(HKEY Key, PCWSTR Path, DWORD Reserved, PWSTR Class, DWORD Options,
                            DWORD Access, void *Security, HKEY *Created, DWORD *Disposition)
{
    assert(!Reserved && !Class && !Options && !Security);
    if (Key == TargetSystem && !wcscmp(Path, ServicePath))
    {
        assert(Access == KEY_ALL_ACCESS && !ServiceExists);
        ServiceExists = TRUE;
        *Created = Open(TargetService);
        if (Disposition)
            *Disposition = 1;
    }
    else if (Key == TargetSystem && !wcscmp(Path, L"DriverDatabase"))
        *Created = Open(TargetDatabase);
    else
    {
        assert(Key == TargetDatabase);
        if (!wcscmp(Path, InfPath))
            *Created = Open(TargetInf);
        else if (!wcscmp(Path, PackagePath))
            *Created = Open(TargetPackage);
        else
        {
            assert(!wcscmp(Path, IdPath) && Access == KEY_SET_VALUE);
            *Created = Open(TargetId);
        }
    }
    return ERROR_SUCCESS;
}

static LONG RegSetValueExW(HKEY Key, PCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    assert(!Reserved);
    if (Key == TargetService)
    {
        assert(!wcscmp(Name, L"ImagePath") && Type == REG_EXPAND_SZ && Size <= sizeof(TargetImage));
        if (FailImageWrite)
            return ERROR_ACCESS_DENIED;
        memcpy(TargetImage, Data, Size);
    }
    else
    {
        assert(Key == TargetId && !wcscmp(Name, Inf) && Type == REG_BINARY && Size == sizeof(TargetMapping));
        memcpy(&TargetMapping, Data, Size);
    }
    return ERROR_SUCCESS;
}

static LONG RegCopyTreeW(HKEY From, PCWSTR Path, HKEY To)
{
    assert(!Path);
    if (From == LiveService)
    {
        assert(To == TargetService && ServiceExists);
        TargetStart = LiveStart;
        ServiceEnum = TRUE;
        return FailServiceCopy ? ERROR_ACCESS_DENIED : ERROR_SUCCESS;
    }
    if (From == LiveInf)
    {
        assert(To == TargetInf);
        InfCopied = TRUE;
    }
    else
    {
        assert(From == LivePackage && To == TargetPackage);
        PackageCopied = TRUE;
    }
    return ERROR_SUCCESS;
}

static LONG RegDeleteTreeW(HKEY Key, PCWSTR Path)
{
    assert(ServiceExists);
    if (Key == TargetService)
        assert(!wcscmp(Path, L"Enum"));
    else
    {
        assert(Key == TargetSystem && !wcscmp(Path, ServicePath));
        ServiceExists = FALSE;
        TargetStart = SERVICE_DEMAND_START;
        TargetImage[0] = 0;
    }
    ServiceEnum = FALSE;
    return ERROR_SUCCESS;
}

static LONG RegCloseKey(HKEY Key)
{
    return NtClose(Key);
}

#include "boot_storage.h"
#include "configure_installed_system.h"

static unsigned Checks, Failures;

static void Check(BOOL Passed, const char *Message)
{
    Checks++;
    if (!Passed || OpenHandles || Mounted)
    {
        puts(Message);
        Failures++;
    }
}

static DWORD RunSetup(BOOL Upgrade)
{
    SETUPDATA Setup = { 0 };
    Configured = Secured = 0;
    Setup.bUpgrade = Upgrade;
    Setup.USetupData.InstallationDirectory = L"\\Windows";
    Setup.USetupData.DestinationPath.Buffer = L"TargetVolume\\Windows";
    Setup.USetupData.DestinationRootPath.Buffer = L"TargetVolume\\";
    return ConfigureInstalledSystem(&Setup);
}

static void ResetTarget(void)
{
    ServiceExists = ServiceEnum = InfCopied = PackageCopied = FALSE;
    TargetStart = SERVICE_DEMAND_START;
    TargetImage[0] = 0;
    TargetMapping = 0;
    TargetBinary = TRUE;
    LiveStart = SERVICE_BOOT_START;
    MappingExists = TRUE;
    FailServiceCopy = FailImageWrite = ExtraService = ExtraFilter = RecordedFilter = InfNeeds = InfInclude = FALSE;
}

int main(void)
{
    DWORD Error;

    ResetTarget();
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists && TargetStart == SERVICE_BOOT_START && !ServiceEnum &&
          !wcscmp(TargetImage, Image) && Configured == 1 && Secured == 1,
          "fresh Setup did not register the boot-start service before completing");
    Check(InfCopied && PackageCopied && TargetMapping == LiveMapping,
          "fresh Setup did not copy the package and its nested PCI ID mapping");

    ResetTarget();
    TargetBinary = FALSE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_FILE_NOT_FOUND && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup accepted a missing target driver binary");

    ResetTarget();
    ServiceExists = TRUE;
    TargetStart = SERVICE_BOOT_START;
    wcscpy(TargetImage, L"existing.sys");
    TargetBinary = FALSE;
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists && TargetStart == SERVICE_BOOT_START &&
          !wcscmp(TargetImage, L"existing.sys") && !PackageCopied && Configured == 1,
          "fresh Setup changed an existing target service");

    ResetTarget();
    FailServiceCopy = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists && !ServiceEnum && !TargetImage[0] &&
          TargetStart == SERVICE_DEMAND_START && !Configured && !Secured,
          "fresh Setup left a partial service after the registry copy failed");

    ResetTarget();
    FailImageWrite = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists && !ServiceEnum && !Configured && !Secured,
          "fresh Setup left a partial service after the ImagePath write failed");

    ResetTarget();
    MappingExists = FALSE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_FILE_NOT_FOUND && !ServiceExists && !TargetMapping && !Configured && !Secured,
          "fresh Setup accepted a missing PCI ID mapping");
    ResetTarget();
    TargetBinary = FALSE;
    Error = RunSetup(TRUE);
    Check(!Error && !ServiceExists && !PackageCopied && Configured == 1 && Secured == 1,
          "upgrade did not retain its existing driver configuration");

    ResetTarget();
    LiveStart = SERVICE_DEMAND_START;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup accepted a missing service that is not boot-start");

    ResetTarget();
    ExtraService = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup accepted an additional AddService without Driver Database settings");

    ResetTarget();
    ExtraFilter = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup accepted an INF filter without an AddService entry");

    ResetTarget();
    RecordedFilter = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup copied a package with recorded PnP filters");

    ResetTarget();
    InfNeeds = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup accepted unresolved INF Needs directives");

    ResetTarget();
    InfInclude = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup accepted an unexamined included INF");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
