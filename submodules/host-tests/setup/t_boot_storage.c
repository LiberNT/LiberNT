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
#define _Out_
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
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_NOT_FOUND 1168
#define ERROR_NO_MORE_ITEMS 259
#define ERROR_LINE_NOT_FOUND 0xe0000102u
#define REG_SZ 1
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
#define ERROR_GEN_FAILURE 31
#define DIGCF_PRESENT 0x00000002
#define DIGCF_DEVICEINTERFACE 0x00000020
#define CM_DRP_SERVICE 0x00000005
#define CM_REGISTRY_SOFTWARE 0x00000001
#define CR_SUCCESS 0
#define CR_INVALID_DEVNODE 0x05
#define CR_NO_SUCH_DEVNODE 0x0d
#define CR_FAILURE 0x13
#define CR_NO_SUCH_VALUE 0x25
#define CR_ACCESS_DENIED 0x33
#define CR_INVALID_PROPERTY 0x35
#define KEY_QUERY_VALUE 1
#define RegDisposition_OpenExisting 1
#define FILE_DEVICE_DISK 7
#define OPEN_EXISTING 3
#define IOCTL_STORAGE_GET_DEVICE_NUMBER 0x00022000
#define ANYSIZE_ARRAY 1
#define INVALID_HANDLE_VALUE (-1)
#define DPRINT1(...) ((void)0)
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
typedef unsigned long ULONG;
typedef unsigned long long ULONG_PTR;
typedef long LONG;
typedef int BOOL;
typedef int HKEY, HANDLE, HINF, IO_STATUS_BLOCK, HDEVINFO;
typedef DWORD DEVINST, CONFIGRET;
typedef DEVINST *PDEVINST;
typedef struct { DWORD Data1; unsigned short Data2, Data3; unsigned char Data4[8]; } GUID;
typedef struct { DWORD cbSize; GUID InterfaceClassGuid; DWORD Flags; ULONG_PTR Reserved; } SP_DEVICE_INTERFACE_DATA, *PSP_DEVICE_INTERFACE_DATA;
typedef struct { DWORD cbSize; GUID ClassGuid; DWORD DevInst; ULONG_PTR Reserved; } SP_DEVINFO_DATA, *PSP_DEVINFO_DATA;
typedef struct { DWORD DeviceType; DWORD DeviceNumber; DWORD PartitionNumber; } STORAGE_DEVICE_NUMBER;
typedef struct { unsigned Line; } INFCONTEXT;
typedef unsigned char BYTE;
typedef int NTSTATUS;
typedef size_t SIZE_T;
typedef const wchar_t *PCWSTR;
typedef wchar_t *PWSTR;
typedef wchar_t WCHAR;
typedef struct { DWORD cbSize; WCHAR DevicePath[ANYSIZE_ARRAY]; } SP_DEVICE_INTERFACE_DETAIL_DATA_W, *PSP_DEVICE_INTERFACE_DETAIL_DATA_W;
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

static const GUID GUID_DEVINTERFACE_DISK = { 0x53f56307, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
static const WCHAR InterfacePath[] = L"\\\\?\\scsi#disk&vendor#0";
static const WCHAR OtherInterfacePath[] = L"\\\\?\\scsi#disk&vendor#1";

typedef struct { int Id; int Parent; PCWSTR Service; PCWSTR Inf; } DEV_NODE;
typedef struct { PCWSTR Name; DWORD Type; DWORD Start; BOOL Present; } SERVICE_INFO;
static DEV_NODE Nodes[4];
static unsigned NodeCount;
static PCWSTR CurrentLiveService, CurrentTargetService, CurrentDriverNodeInf;
static WCHAR LiveImageBuffer[MAX_PATH];
static const SERVICE_INFO Services[] =
{
    { L"vioscsi", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START, TRUE },
    { L"usbstor", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START, TRUE },
    { L"demandctrl", SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, TRUE },
    { L"USBXHCI", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START, TRUE },
    { L"storahci", SERVICE_KERNEL_DRIVER, SERVICE_BOOT_START, TRUE }
};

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

static NTSTATUS CloseHandle(HANDLE Handle)
{
    return NtClose(Handle);
}

static const SERVICE_INFO *FindServiceInfo(PCWSTR Name)
{
    for (SIZE_T Index = 0; Index < ARRAYSIZE(Services); Index++)
        if (!_wcsicmp(Name, Services[Index].Name))
            return &Services[Index];
    return NULL;
}

static const DEV_NODE *FindNode(int Id)
{
    for (unsigned Index = 0; Index < NodeCount; Index++)
        if (Nodes[Index].Id == Id)
            return &Nodes[Index];
    return NULL;
}

static void SetChain(const DEV_NODE *Chain, unsigned Count)
{
    NodeCount = Count;
    memcpy(Nodes, Chain, Count * sizeof(*Chain));
}

static void SetVirtioChain(void)
{
    static const DEV_NODE Chain[] = { { 10, 20, NULL, NULL }, { 20, 30, L"vioscsi", Inf },
                                      { 30, 0, L"pci", NULL } };
    SetChain(Chain, ARRAYSIZE(Chain));
}

static void SetUsbChain(void)
{
    static const DEV_NODE Chain[] = { { 10, 20, NULL, NULL }, { 20, 30, L"usbstor", L"usb.inf" },
                                      { 30, 0, L"USBXHCI", L"oem9.inf" } };
    SetChain(Chain, ARRAYSIZE(Chain));
}

static void SetAhciChain(void)
{
    static const DEV_NODE Chain[] = { { 10, 20, NULL, NULL }, { 20, 0, L"storahci", L"oem1.inf" } };
    SetChain(Chain, ARRAYSIZE(Chain));
}

static void SetDemandOnlyChain(void)
{
    static const DEV_NODE Chain[] = { { 10, 20, NULL, NULL }, { 20, 0, L"demandctrl", L"usb.inf" } };
    SetChain(Chain, ARRAYSIZE(Chain));
}

static void SetAhciNoInfChain(void)
{
    static const DEV_NODE Chain[] = { { 10, 20, NULL, NULL }, { 20, 0, L"storahci", NULL } };
    SetChain(Chain, ARRAYSIZE(Chain));
}

static void SetNoServiceChain(void)
{
    static const DEV_NODE Chain[] = { { 10, 20, NULL, NULL }, { 20, 0, NULL, NULL } };
    SetChain(Chain, ARRAYSIZE(Chain));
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
    assert(!wcsncmp(*Attributes, L"TargetVolume\\Windows\\system32\\drivers\\",
                    ARRAYSIZE(L"TargetVolume\\Windows\\system32\\drivers\\") - 1));
    assert(wcslen(*Attributes) > 4 && !wcscmp(*Attributes + wcslen(*Attributes) - 4, L".sys"));
    if (!TargetBinary)
        return -ERROR_FILE_NOT_FOUND;
    *File = Open(TargetFile);
    return ERROR_SUCCESS;
}

enum { Devices = 100, DiskHandle, DriverKey };
static DWORD EnumError, DetailSizeError, DetailError, OpenDiskError, IoctlError;
static DWORD InterfaceDiskNumber;
static BOOL UnreadableInterfaceFirst;
static CONFIGRET ParentError, ServiceError;

static HANDLE CreateFileW(PCWSTR Path, DWORD Access, DWORD Share, void *Security,
                          DWORD Creation, DWORD Flags, void *Template)
{
    (void)Access; (void)Share; (void)Security; (void)Flags; (void)Template;
    assert(Creation == OPEN_EXISTING);
    if (!wcscmp(Path, OtherInterfacePath))
    {
        LastError = ERROR_ACCESS_DENIED;
        return INVALID_HANDLE_VALUE;
    }
    assert(!wcscmp(Path, InterfacePath));
    if (OpenDiskError)
    {
        LastError = OpenDiskError;
        return INVALID_HANDLE_VALUE;
    }
    return Open(DiskHandle);
}

static BOOL DeviceIoControl(HANDLE Handle, DWORD Code, void *Input, DWORD InputLength,
                            void *Output, DWORD OutputLength, DWORD *Returned, void *Overlap)
{
    STORAGE_DEVICE_NUMBER *Number = Output;
    (void)Input; (void)InputLength; (void)Overlap;
    assert(Handle == DiskHandle && Code == IOCTL_STORAGE_GET_DEVICE_NUMBER &&
           OutputLength >= sizeof(*Number));
    if (IoctlError)
    {
        LastError = IoctlError;
        return FALSE;
    }
    Number->DeviceType = FILE_DEVICE_DISK;
    Number->DeviceNumber = InterfaceDiskNumber;
    Number->PartitionNumber = 0;
    if (Returned)
        *Returned = sizeof(*Number);
    return TRUE;
}

static HDEVINFO SetupDiGetClassDevsW(const GUID *ClassGuid, PCWSTR Enumerator, PCWSTR DevNode, DWORD Flags)
{
    assert(ClassGuid == &GUID_DEVINTERFACE_DISK && !Enumerator && !DevNode &&
           Flags == (DIGCF_PRESENT | DIGCF_DEVICEINTERFACE));
    return Open(Devices);
}

static BOOL SetupDiEnumDeviceInterfaces(HDEVINFO DevicesHandle, PSP_DEVINFO_DATA DeviceInfo,
                                        const GUID *ClassGuid, DWORD Index,
                                        PSP_DEVICE_INTERFACE_DATA Interface)
{
    assert(DevicesHandle == Devices && !DeviceInfo && ClassGuid == &GUID_DEVINTERFACE_DISK);
    if (EnumError || Index > (DWORD)UnreadableInterfaceFirst)
    {
        LastError = EnumError ? EnumError : ERROR_NO_MORE_ITEMS;
        return FALSE;
    }
    Interface->cbSize = sizeof(*Interface);
    Interface->InterfaceClassGuid = *ClassGuid;
    Interface->Reserved = Index;
    return TRUE;
}

static BOOL SetupDiGetDeviceInterfaceDetailW(HDEVINFO DevicesHandle, PSP_DEVICE_INTERFACE_DATA Interface,
                                             PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail, DWORD Size,
                                             DWORD *RequiredSize, PSP_DEVINFO_DATA Device)
{
    PCWSTR Path = UnreadableInterfaceFirst && !Interface->Reserved ? OtherInterfacePath : InterfacePath;
    DWORD Needed = sizeof(*Detail) + (wcslen(Path) + 1) * sizeof(WCHAR);

    assert(DevicesHandle == Devices && Interface->cbSize == sizeof(*Interface));
    if (!Detail)
    {
        assert(!Device);
        LastError = DetailSizeError ? DetailSizeError : ERROR_INSUFFICIENT_BUFFER;
        if (!DetailSizeError)
            *RequiredSize = Needed;
        return FALSE;
    }
    assert(Size >= Needed);
    assert(Detail->cbSize == sizeof(*Detail));
    if (DetailError)
    {
        LastError = DetailError;
        return FALSE;
    }
    wcscpy(Detail->DevicePath, Path);
    Device->cbSize = sizeof(*Device);
    Device->DevInst = 10;
    return TRUE;
}

static BOOL SetupDiDestroyDeviceInfoList(HDEVINFO DevicesHandle)
{
    assert(DevicesHandle == Devices);
    return NtClose(DevicesHandle) == ERROR_SUCCESS;
}

static CONFIGRET CM_Get_Parent(PDEVINST Parent, DEVINST Node, ULONG Flags)
{
    const DEV_NODE *Entry;
    (void)Flags;
    if (Node == 10 && ParentError)
        return ParentError;
    Entry = FindNode(Node);
    if (!Entry)
        return CR_INVALID_DEVNODE;
    if (!Entry->Parent)
        return CR_NO_SUCH_DEVNODE;
    *Parent = Entry->Parent;
    return CR_SUCCESS;
}

static CONFIGRET CM_Get_DevNode_Registry_PropertyW(DEVINST Node, ULONG Property, ULONG *Type,
                                                   PWSTR Buffer, ULONG *Size, ULONG Flags)
{
    const DEV_NODE *Entry;
    SIZE_T Length;
    (void)Flags;
    assert(Property == CM_DRP_SERVICE);
    if (Node == 20 && ServiceError)
        return ServiceError;
    Entry = FindNode(Node);
    if (!Entry)
        return CR_INVALID_DEVNODE;
    if (!Entry->Service)
        return CR_NO_SUCH_VALUE;
    Length = (wcslen(Entry->Service) + 1) * sizeof(WCHAR);
    assert(*Size >= Length);
    wcscpy(Buffer, Entry->Service);
    *Size = (ULONG)Length;
    *Type = REG_SZ;
    return CR_SUCCESS;
}

static DWORD CM_MapCrToWin32Err(CONFIGRET Result, DWORD Fallback)
{
    switch (Result)
    {
        case CR_SUCCESS: return ERROR_SUCCESS;
        case CR_NO_SUCH_DEVNODE:
        case CR_NO_SUCH_VALUE: return ERROR_NOT_FOUND;
        case CR_ACCESS_DENIED: return ERROR_ACCESS_DENIED;
        case CR_INVALID_DEVNODE:
        case CR_INVALID_PROPERTY: return ERROR_INVALID_DATA;
    }
    return Fallback;
}

static CONFIGRET CM_Open_DevNode_Key(DEVINST Node, DWORD Access, ULONG Profile, DWORD Disposition,
                                     HKEY *Key, ULONG Flags)
{
    const DEV_NODE *Entry;
    (void)Access; (void)Profile;
    assert(Disposition == RegDisposition_OpenExisting && Flags == CM_REGISTRY_SOFTWARE);
    Entry = FindNode(Node);
    if (!Entry || !Entry->Inf)
        return CR_FAILURE;
    CurrentDriverNodeInf = Entry->Inf;
    *Key = Open(DriverKey);
    return CR_SUCCESS;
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
    if (Parent == LiveSystem && !wcsncmp(Name, L"CurrentControlSet\\Services\\",
                                         ARRAYSIZE(L"CurrentControlSet\\Services\\") - 1))
    {
        const SERVICE_INFO *Info = FindServiceInfo(Name + ARRAYSIZE(L"CurrentControlSet\\Services\\") - 1);
        if (!Info || !Info->Present)
            return ERROR_FILE_NOT_FOUND;
        CurrentLiveService = Info->Name;
        *Key = Open(LiveService);
        return ERROR_SUCCESS;
    }
    if (Parent == TargetSystem && ServiceExists && CurrentTargetService)
    {
        WCHAR Expected[MAX_PATH + ARRAYSIZE(L"CurrentControlSet\\Services\\")];
        StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"CurrentControlSet\\Services\\%s",
                         CurrentTargetService);
        if (!wcscmp(Name, Expected))
        {
            *Key = Open(TargetService);
            return ERROR_SUCCESS;
        }
    }
    for (SIZE_T Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        if (Parent == Keys[Index].Parent && !wcscmp(Name, Keys[Index].Path))
        {
            *Key = Open(Keys[Index].Key);
            return ERROR_SUCCESS;
        }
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

    assert(!Type);
    if (Key == DriverKey && !Path)
    {
        assert(!wcscmp(Name, L"InfPath") && Flags == RRF_RT_REG_SZ && CurrentDriverNodeInf);
        Value = CurrentDriverNodeInf;
        Length = (DWORD)((wcslen(CurrentDriverNodeInf) + 1) * sizeof(WCHAR));
        assert(*Size >= Length);
        memcpy(Data, Value, Length);
        *Size = Length;
        return ERROR_SUCCESS;
    }
    if (!Path)
    {
        const SERVICE_INFO *Info;
        assert(Key == LiveService && CurrentLiveService);
        Info = FindServiceInfo(CurrentLiveService);
        assert(Info != NULL);
        Length = sizeof(DWORD);
        if (!wcscmp(Name, L"Type"))
        {
            Value = &Info->Type;
        }
        else if (!wcscmp(Name, L"Start"))
        {
            static DWORD StartValue;
            StartValue = !_wcsicmp(CurrentLiveService, L"vioscsi") ? LiveStart : Info->Start;
            Value = &StartValue;
        }
        else
        {
            assert(!wcscmp(Name, L"ImagePath"));
            assert(Flags == (RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND));
            assert(StringCchPrintfW(LiveImageBuffer, ARRAYSIZE(LiveImageBuffer),
                                    L"\\SystemRoot\\system32\\drivers\\%s.sys", CurrentLiveService) >= 0);
            Value = LiveImageBuffer;
            Length = (DWORD)((wcslen(LiveImageBuffer) + 1) * sizeof(WCHAR));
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
    if (Key == TargetSystem && !wcsncmp(Path, L"CurrentControlSet\\Services\\",
                                        ARRAYSIZE(L"CurrentControlSet\\Services\\") - 1))
    {
        assert(Access == KEY_ALL_ACCESS && !ServiceExists);
        CurrentTargetService = Path + ARRAYSIZE(L"CurrentControlSet\\Services\\") - 1;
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
        assert(Key == TargetSystem && !wcsncmp(Path, L"CurrentControlSet\\Services\\",
                                               ARRAYSIZE(L"CurrentControlSet\\Services\\") - 1));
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
    SetVirtioChain();
    EnumError = DetailSizeError = DetailError = OpenDiskError = IoctlError = ERROR_SUCCESS;
    ParentError = ServiceError = CR_SUCCESS;
    InterfaceDiskNumber = Disk.DiskNumber;
    UnreadableInterfaceFirst = FALSE;
    CurrentTargetService = L"vioscsi";
    CurrentLiveService = NULL;
    CurrentDriverNodeInf = NULL;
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
    static const struct
    {
        CONFIGRET ParentError, ServiceError;
        PCWSTR ServiceName;
        DWORD Error;
        const char *Message;
    } AncestorFailures[] =
    {
        { CR_ACCESS_DENIED, CR_SUCCESS, L"vioscsi", ERROR_ACCESS_DENIED,
          "fresh Setup swallowed a parent lookup error" },
        { CR_SUCCESS, CR_ACCESS_DENIED, L"vioscsi", ERROR_ACCESS_DENIED,
          "fresh Setup fell back to PCI after the controller service query failed" },
        { CR_NO_SUCH_VALUE, CR_SUCCESS, L"vioscsi", ERROR_NOT_FOUND,
          "fresh Setup treated a missing value as the end of the parent chain" },
        { CR_SUCCESS, CR_NO_SUCH_DEVNODE, L"vioscsi", ERROR_NOT_FOUND,
          "fresh Setup treated a missing node as an absent service property" },
        { CR_SUCCESS, CR_SUCCESS, L"vioscsi\\invalid", ERROR_INVALID_DATA,
          "fresh Setup treated a malformed controller service as an absent property" }
    };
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
    SetUsbChain();
    ServiceExists = TRUE;
    CurrentTargetService = L"usbstor";
    TargetStart = SERVICE_BOOT_START;
    wcscpy(TargetImage, L"existing-usbstor.sys");
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists && !InfCopied && !PackageCopied && !wcscmp(TargetImage, L"existing-usbstor.sys") &&
          Configured == 1,
          "USB disk inherited the VirtIO service from the SCSI port name");

    ResetTarget();
    SetAhciNoInfChain();
    ServiceExists = TRUE;
    CurrentTargetService = L"storahci";
    TargetStart = SERVICE_BOOT_START;
    wcscpy(TargetImage, L"existing-ahci.sys");
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists && !InfCopied && !PackageCopied && !wcscmp(TargetImage, L"existing-ahci.sys") &&
          Configured == 1,
          "fresh Setup read the INF for a built-in driver already present in the target");

    ResetTarget();
    SetAhciChain();
    ServiceExists = TRUE;
    CurrentTargetService = L"storahci";
    TargetStart = SERVICE_BOOT_START;
    wcscpy(TargetImage, L"existing-ahci.sys");
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists && !InfCopied && !PackageCopied && !wcscmp(TargetImage, L"existing-ahci.sys") &&
          Configured == 1,
          "fresh Setup changed a built-in AHCI driver already present in the target");

    ResetTarget();
    SetDemandOnlyChain();
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup accepted the only ancestor service when it was not boot-start");

    ResetTarget();
    SetNoServiceChain();
    Error = RunSetup(FALSE);
    Check(!Error && !ServiceExists && !PackageCopied && Configured == 1 && Secured == 1,
          "fresh Setup failed when no ancestor had a service");

    for (SIZE_T Index = 0; Index < ARRAYSIZE(AncestorFailures); Index++)
    {
        ResetTarget();
        ParentError = AncestorFailures[Index].ParentError;
        ServiceError = AncestorFailures[Index].ServiceError;
        Nodes[1].Service = AncestorFailures[Index].ServiceName;
        CurrentTargetService = L"pci";
        TargetStart = SERVICE_BOOT_START;
        wcscpy(TargetImage, L"existing-pci.sys");
        ServiceExists = TRUE;
        Error = RunSetup(FALSE);
        Check(Error == AncestorFailures[Index].Error && ServiceExists && !InfCopied && !PackageCopied &&
              !wcscmp(TargetImage, L"existing-pci.sys") && !Configured && !Secured,
              AncestorFailures[Index].Message);
    }

    ResetTarget();
    EnumError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup swallowed a disk-interface enumeration error");

    ResetTarget();
    DetailSizeError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup swallowed an interface detail size query error");

    ResetTarget();
    DetailError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup swallowed an interface detail read error");

    ResetTarget();
    OpenDiskError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup swallowed a disk interface open error");

    ResetTarget();
    IoctlError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup swallowed a disk number query error");

    ResetTarget();
    InterfaceDiskNumber++;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_FOUND && !ServiceExists && !PackageCopied && !Configured && !Secured,
          "fresh Setup succeeded without identifying the target disk");

    ResetTarget();
    UnreadableInterfaceFirst = TRUE;
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists && TargetStart == SERVICE_BOOT_START &&
          !wcscmp(TargetImage, Image) && InfCopied && PackageCopied && TargetMapping == LiveMapping &&
          Configured == 1 && Secured == 1,
          "fresh Setup did not register the target driver after an unrelated interface failed");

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
