/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that fresh Setup registers the boot driver while the target hive is mounted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/setup/libernt/bootstorage.c"
#undef NDEBUG
#include "base/setup/libernt/libernt.c"
#include <hostwinreg.h>

#define INF L"oem3.inf"
#define PACKAGE L"vioscsi.inf_amd64_example"
#define PACKAGE_PATH L"DriverPackages\\" PACKAGE
#define ID_PATH L"DeviceIds\\PCI\\VEN_1AF4&DEV_1048"
#define LIVE_DATABASE L"SYSTEM\\DriverDatabase\\"
#define LIVE_SERVICES L"SYSTEM\\CurrentControlSet\\Services\\"
#define TARGET_DATABASE L"Target\\DriverDatabase\\"
#define TARGET_SERVICES L"Target\\CurrentControlSet\\Services\\"
#define DEVICES ((HDEVINFO)(ULONG_PTR)100)
#define DISK_FILE ((HANDLE)(ULONG_PTR)101)
#define DRIVER_FILE ((HANDLE)(ULONG_PTR)102)
#define LIVE_INF ((HINF)(ULONG_PTR)103)

typedef struct { DEVINST Id, Parent; PCWSTR Service, Inf; } DEV_NODE;

static const WCHAR InterfacePath[] = L"\\\\?\\scsi#disk&vendor#0";
static const WCHAR OtherInterfacePath[] = L"\\\\?\\scsi#disk&vendor#1";
static const WCHAR Inf[] = INF, Image[] = L"system32\\drivers\\vioscsi.sys";
static const DWORD LiveMapping = 0x00006101;
static DISKENTRY Disk;
static PARTENTRY Partition;
static VOLENTRY Volume;
static DEV_NODE Nodes[4];
static unsigned NodeCount, OpenHandles;
static int Mounted, Configured, Secured;
static PCWSTR TargetName;
static BOOL TargetBinary, FailServiceCopy, FailImageWrite, ExtraService, ExtraFilter, InfNeeds, InfInclude;
static BOOL UnreadableInterfaceFirst;
static DWORD EnumError, DetailSizeError, DetailError, OpenDiskError, IoctlError, InterfaceDiskNumber;
static CONFIGRET ParentError, ServiceError;

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...) { return 0; }

static DWORD LastError;

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

static HANDLE Open(HANDLE Handle)
{
    OpenHandles++;
    return Handle;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(OpenHandles != 0);
    OpenHandles--;
    return TRUE;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    if (Handle == DRIVER_FILE)
        CloseHandle(Handle);
    else
        RegCloseKey(Handle);
    return STATUS_SUCCESS;
}

NTSTATUS MountTargetRegistry(PUSETUP_DATA Setup)
{
    HOST_CHECK(!Mounted);
    Mounted = 1;
    return STATUS_SUCCESS;
}

VOID UnmountTargetRegistry(VOID)
{
    HOST_CHECK(Mounted);
    Mounted = 0;
}

/* setup.exe -target gets the settings through a pipe while the target hives are mounted */
UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Length) { wcscpy(Path, L"X:\\system32"); return 11; }

BOOL WINAPI
CreatePipe(PHANDLE Read, PHANDLE Write, LPSECURITY_ATTRIBUTES Security, DWORD Size)
{
    *Read = Open((HANDLE)(ULONG_PTR)104);
    *Write = Open((HANDLE)(ULONG_PTR)105);
    return TRUE;
}

BOOL WINAPI SetHandleInformation(HANDLE Handle, DWORD Mask, DWORD Flags) { return TRUE; }
BOOL WINAPI ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped) { return FALSE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { return WAIT_OBJECT_0; }
BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD Code) { *Code = ERROR_SUCCESS; return TRUE; }

BOOL WINAPI
WriteFile(HANDLE File, LPCVOID Buffer, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(wcsstr(Buffer, L"SystemVolume=TargetVolume\n") && wcsstr(Buffer, L"SystemRoot=C:\\Windows\n"));
    return TRUE;
}

BOOL WINAPI
CreateProcessW(LPCWSTR Name, LPWSTR CommandLine, LPSECURITY_ATTRIBUTES Process, LPSECURITY_ATTRIBUTES Thread, BOOL Inherit,
               DWORD Flags, LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup, LPPROCESS_INFORMATION Information)
{
    HOST_CHECK(Mounted && !wcscmp(CommandLine, L"\"X:\\system32\\setup.exe\" -target"));
    Information->hProcess = Open((HANDLE)(ULONG_PTR)106);
    Information->hThread = Open((HANDLE)(ULONG_PTR)107);
    Configured++;
    return TRUE;
}

ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status)
{
    HOST_CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND);
    return ERROR_FILE_NOT_FOUND;
}

NTSTATUS InstallApplyFileSecurity(PCWSTR Root, PCWSTR Directory, BOOLEAN Formatted)
{
    HOST_CHECK(!Mounted);
    Secured++;
    return STATUS_SUCCESS;
}

/* An upgrade gives the files it replaced their security */
NTSTATUS
EnumerateUpgradeTargets(PUSETUP_DATA Setup, PUPGRADE_TARGET_ROUTINE Callback, PVOID Context)
{
    HOST_CHECK(!Mounted);
    return STATUS_SUCCESS;
}

NTSTATUS
InstallApplyFileSecurityToItems(PCWSTR VolumeRoot, PCWSTR InstallationDirectory, ULONG Count, const FILESEC_ITEM *Items)
{
    HOST_CHECK(Count == 1 && !wcscmp(InstallationDirectory, L"\\Windows"));
    Secured++;
    return STATUS_SUCCESS;
}
static const DEV_NODE *FindNode(DEVINST Id)
{
    unsigned Index;

    for (Index = 0; Index < NodeCount; Index++)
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

NTSTATUS NTAPI
NtOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    HOST_CHECK(Mounted && !Configured && Access == (KEY_READ | KEY_WRITE));
    HOST_CHECK(!wcscmp(Attributes->ObjectName->Buffer, REGISTRY_SETUP_MACHINE L"SYSTEM"));
    HostRegOpen(HostRegWalk(HostRegHandle(HKEY_USERS)->Key, L"Target", TRUE), Access, (PHKEY)Key);
    return STATUS_SUCCESS;
}

NTSTATUS
CombinePaths(PWSTR Buffer, SIZE_T Size, ULONG Count, ...)
{
    PCWSTR Base, Path;
    va_list Args;

    va_start(Args, Count);
    Base = va_arg(Args, PCWSTR);
    Path = va_arg(Args, PCWSTR);
    va_end(Args);
    HOST_CHECK(Count == 2);
    return StringCchPrintfW(Buffer, Size, L"%s\\%s", Base, Path);
}

NTSTATUS NTAPI
NtOpenFile(PHANDLE File, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK IoStatus, ULONG Sharing,
           ULONG Options)
{
    WCHAR Expected[MAX_PATH];

    HOST_CHECK(Access == FILE_READ_ATTRIBUTES && Options == FILE_NON_DIRECTORY_FILE);
    HOST_CHECK(Sharing == (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE));
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"TargetVolume\\Windows\\system32\\drivers\\%s.sys", Nodes[1].Service);
    HOST_CHECK(!wcscmp(Attributes->ObjectName->Buffer, Expected));
    if (!TargetBinary)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *File = Open(DRIVER_FILE);
    return STATUS_SUCCESS;
}

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Creation, DWORD Flags, HANDLE Template)
{
    HOST_CHECK(Creation == OPEN_EXISTING);
    if (OpenDiskError || !wcscmp(Path, OtherInterfacePath))
    {
        SetLastError(OpenDiskError ? OpenDiskError : ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    HOST_CHECK(!wcscmp(Path, InterfacePath));
    return Open(DISK_FILE);
}

BOOL WINAPI
DeviceIoControl(HANDLE Handle, DWORD Code, LPVOID Input, DWORD InputLength, LPVOID Output, DWORD OutputLength,
                LPDWORD Returned, LPOVERLAPPED Overlapped)
{
    STORAGE_DEVICE_NUMBER Number = { FILE_DEVICE_DISK, InterfaceDiskNumber, 0 };

    HOST_CHECK(Handle == DISK_FILE && Code == IOCTL_STORAGE_GET_DEVICE_NUMBER && OutputLength >= sizeof(Number));
    if (IoctlError)
    {
        SetLastError(IoctlError);
        return FALSE;
    }
    memcpy(Output, &Number, sizeof(Number));
    *Returned = sizeof(Number);
    return TRUE;
}

HDEVINFO WINAPI
SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Window, DWORD Flags)
{
    HOST_CHECK(Class == &GUID_DEVINTERFACE_DISK && !Enumerator && !Window && Flags == (DIGCF_PRESENT | DIGCF_DEVICEINTERFACE));
    return Open(DEVICES);
}

BOOL WINAPI
SetupDiEnumDeviceInterfaces(HDEVINFO Devices, PSP_DEVINFO_DATA Device, const GUID *Class, DWORD Index,
                            PSP_DEVICE_INTERFACE_DATA Interface)
{
    HOST_CHECK(Devices == DEVICES && !Device && Class == &GUID_DEVINTERFACE_DISK && Interface->cbSize == sizeof(*Interface));
    if (EnumError || Index > (DWORD)UnreadableInterfaceFirst)
    {
        SetLastError(EnumError ? EnumError : ERROR_NO_MORE_ITEMS);
        return FALSE;
    }
    Interface->InterfaceClassGuid = *Class;
    Interface->Reserved = Index;
    return TRUE;
}

BOOL WINAPI
SetupDiGetDeviceInterfaceDetailW(HDEVINFO Devices, PSP_DEVICE_INTERFACE_DATA Interface,
                                 PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail, DWORD Size, PDWORD Required, PSP_DEVINFO_DATA Device)
{
    PCWSTR Path = UnreadableInterfaceFirst && !Interface->Reserved ? OtherInterfacePath : InterfacePath;
    DWORD Needed = FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath) + (wcslen(Path) + 1) * sizeof(WCHAR);

    HOST_CHECK(Devices == DEVICES && Interface->cbSize == sizeof(*Interface));
    if (!Detail)
    {
        HOST_CHECK(!Device);
        SetLastError(DetailSizeError ? DetailSizeError : ERROR_INSUFFICIENT_BUFFER);
        if (!DetailSizeError)
            *Required = Needed;
        return FALSE;
    }
    HOST_CHECK(Size >= Needed && Detail->cbSize == sizeof(*Detail) && Device->cbSize == sizeof(*Device));
    if (DetailError)
    {
        SetLastError(DetailError);
        return FALSE;
    }
    wcscpy(Detail->DevicePath, Path);
    Device->DevInst = 10;
    return TRUE;
}

BOOL WINAPI
SetupDiDestroyDeviceInfoList(HDEVINFO Devices)
{
    HOST_CHECK(Devices == DEVICES);
    return CloseHandle(Devices);
}

CONFIGRET WINAPI
CM_Get_Parent(PDEVINST Parent, DEVINST Node, ULONG Flags)
{
    const DEV_NODE *Entry = FindNode(Node);

    if (Node == 10 && ParentError)
        return ParentError;
    if (!Entry)
        return CR_INVALID_DEVNODE;
    if (!Entry->Parent)
        return CR_NO_SUCH_DEVNODE;
    *Parent = Entry->Parent;
    return CR_SUCCESS;
}

CONFIGRET WINAPI
CM_Get_DevNode_Registry_PropertyW(DEVINST Node, ULONG Property, PULONG Type, PVOID Buffer, PULONG Size, ULONG Flags)
{
    const DEV_NODE *Entry = FindNode(Node);
    ULONG Length;

    HOST_CHECK(Property == CM_DRP_SERVICE);
    if (Node == 20 && ServiceError)
        return ServiceError;
    if (!Entry)
        return CR_INVALID_DEVNODE;
    if (!Entry->Service)
        return CR_NO_SUCH_VALUE;
    Length = (ULONG)(wcslen(Entry->Service) + 1) * sizeof(WCHAR);
    HOST_CHECK(*Size >= Length);
    wcscpy(Buffer, Entry->Service);
    *Size = Length;
    *Type = REG_SZ;
    return CR_SUCCESS;
}

DWORD WINAPI
CM_MapCrToWin32Err(CONFIGRET Result, DWORD Default)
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
    return Default;
}

CONFIGRET WINAPI
CM_Open_DevNode_Key(DEVINST Node, REGSAM Access, ULONG Profile, REGDISPOSITION Disposition, PHKEY Key, ULONG Flags)
{
    const DEV_NODE *Entry = FindNode(Node);

    HOST_CHECK(Disposition == RegDisposition_OpenExisting && Flags == CM_REGISTRY_SOFTWARE);
    if (!Entry || !Entry->Inf)
        return CR_FAILURE;
    HostRegSetString(HKEY_USERS, L"Driver", L"InfPath", Entry->Inf);
    HostRegOpen(HostRegKey(HKEY_USERS, L"Driver"), Access, Key);
    return CR_SUCCESS;
}

HINF WINAPI
SetupOpenInfFileW(PCWSTR File, PCWSTR Class, DWORD Style, PUINT Line)
{
    HOST_CHECK(!wcscmp(File, Inf) && !Class && Style == INF_STYLE_WIN4 && !Line);
    return (HINF)Open((HANDLE)LIVE_INF);
}

VOID WINAPI
SetupCloseInfFile(HINF File)
{
    HOST_CHECK(File == LIVE_INF);
    CloseHandle((HANDLE)File);
}

BOOL WINAPI
SetupEnumInfSectionsW(HINF File, UINT Index, PWSTR Section, UINT Size, UINT *Needed)
{
    static const PCWSTR Sections[] = { L"scsi_inst", L"scsi_inst.Services", L"scsi_inst.Filters" };

    HOST_CHECK(File == LIVE_INF && !Needed && Index <= ARRAYSIZE(Sections));
    if (Index == ARRAYSIZE(Sections))
    {
        SetLastError(ERROR_NO_MORE_ITEMS);
        return FALSE;
    }
    HOST_CHECK(Size > wcslen(Sections[Index]));
    wcscpy(Section, Sections[Index]);
    return TRUE;
}

BOOL WINAPI
SetupFindFirstLineW(HINF File, PCWSTR Section, PCWSTR Key, PINFCONTEXT Line)
{
    BOOL Services = !wcscmp(Section, L"scsi_inst.Services");

    HOST_CHECK(File == LIVE_INF);
    Line->Line = 0;
    if ((Services && (!wcscmp(Key, L"AddService") || (InfNeeds && !wcscmp(Key, L"Needs")) ||
                      (InfInclude && !wcscmp(Key, L"Include")))) ||
        (ExtraFilter && !wcscmp(Key, L"AddFilter") && !wcscmp(Section, L"scsi_inst.Filters")))
    {
        return TRUE;
    }
    SetLastError(ERROR_LINE_NOT_FOUND);
    return FALSE;
}

BOOL WINAPI
SetupFindNextMatchLineW(PINFCONTEXT Previous, PCWSTR Key, PINFCONTEXT Line)
{
    HOST_CHECK(!wcscmp(Key, L"AddService"));
    if (!Previous->Line && ExtraService)
    {
        Line->Line = 1;
        return TRUE;
    }
    SetLastError(ERROR_LINE_NOT_FOUND);
    return FALSE;
}

BOOL WINAPI
SetupGetStringFieldW(PINFCONTEXT Line, DWORD Field, PWSTR Buffer, DWORD Size, PDWORD Needed)
{
    HOST_CHECK(Field == 1 && !Needed);
    return SUCCEEDED(StringCchCopyW(Buffer, Size, Line->Line ? L"BootFilter" : L"VIOSCSI"));
}

/* The copy that fails has already written a part of the service */
static LONG
RefuseWrites(PCSTR Call, HOST_REG_KEY *Key, PCWSTR Name)
{
    static const DWORD Start = SERVICE_BOOT_START;

    if (FailServiceCopy && !strcmp(Call, "copy") && !wcscmp(Key->Name, L"vioscsi"))
    {
        HostRegStore(Key, L"Start", REG_DWORD, &Start, sizeof(Start));
        HostRegWalk(Key, L"Enum", TRUE);
        return ERROR_ACCESS_DENIED;
    }
    return FailImageWrite && !strcmp(Call, "set") && !wcscmp(Name, L"ImagePath") ? ERROR_ACCESS_DENIED : ERROR_SUCCESS;
}

static void
SetNumber(PCWSTR Path, PCWSTR Name, DWORD Value)
{
    HostRegSet(HKEY_LOCAL_MACHINE, Path, Name, REG_DWORD, &Value, sizeof(Value));
}

static void
AddTargetService(PCWSTR Name, PCWSTR Binary)
{
    static const DWORD Start = SERVICE_BOOT_START;
    WCHAR Path[MAX_PATH];

    TargetName = Name;
    StringCchPrintfW(Path, ARRAYSIZE(Path), TARGET_SERVICES L"%s", Name);
    HostRegSet(HKEY_USERS, Path, L"Start", REG_DWORD, &Start, sizeof(Start));
    HostRegSetString(HKEY_USERS, Path, L"ImagePath", Binary);
}

static HOST_REG_KEY *
TargetServiceKey(void)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, ARRAYSIZE(Path), TARGET_SERVICES L"%s", TargetName);
    return HostRegKey(HKEY_USERS, Path);
}

static BOOL ServiceExists(void) { return TargetServiceKey() != NULL; }
static BOOL ServiceEnum(void) { return HostRegWalk(TargetServiceKey(), L"Enum", FALSE) != NULL; }

static DWORD
ServiceStart(void)
{
    HOST_REG_VALUE *Value = ServiceExists() ? *HostRegValue(TargetServiceKey(), L"Start") : NULL;

    return Value ? *(DWORD *)Value->Data : SERVICE_DISABLED;
}

static BOOL
ServiceImage(PCWSTR Expected)
{
    HOST_REG_VALUE *Value = ServiceExists() ? *HostRegValue(TargetServiceKey(), L"ImagePath") : NULL;

    return Value && !wcscmp((PCWSTR)Value->Data, Expected);
}

static BOOL
InfCopied(void)
{
    HOST_REG_VALUE *Value = HostRegGet(HKEY_USERS, TARGET_DATABASE L"DriverInfFiles\\" INF, L"Active");

    return Value && !wcscmp((PCWSTR)Value->Data, PACKAGE);
}

static BOOL
PackageCopied(void)
{
    return HostRegGet(HKEY_USERS, TARGET_DATABASE PACKAGE_PATH L"\\Descriptors\\PCI\\VEN_1AF4&DEV_1048", L"Configuration") != NULL;
}

static BOOL
MappingCopied(void)
{
    HOST_REG_VALUE *Value = HostRegGet(HKEY_USERS, TARGET_DATABASE ID_PATH, INF);

    return Value && Value->Type == REG_BINARY && Value->Size == sizeof(LiveMapping) &&
           !memcmp(Value->Data, &LiveMapping, sizeof(LiveMapping));
}

static void
Check(BOOL Passed, const char *Message)
{
    HOST_CHECK_MSG(Passed && !OpenHandles && !HostRegHandles && !Mounted, "%s", Message);
}

static DWORD
RunSetup(BOOL Upgrade)
{
    static SETUPDATA Setup;

    memset(&Setup, 0, sizeof(Setup));
    Configured = Secured = 0;
    Setup.bUpgrade = Upgrade;
    wcscpy(Setup.USetupData.InstallationDirectory, L"\\Windows");
    RtlInitUnicodeString(&Setup.USetupData.DestinationPath, L"TargetVolume\\Windows");
    RtlInitUnicodeString(&Setup.USetupData.DestinationRootPath, L"TargetVolume\\");
    return ConfigureInstalledSystem(&Setup);
}

static void
ResetTarget(void)
{
    static const struct { PCWSTR Name; DWORD Start; } Services[] =
    {
        { L"vioscsi", SERVICE_BOOT_START }, { L"usbstor", SERVICE_BOOT_START }, { L"demandctrl", SERVICE_DEMAND_START },
        { L"USBXHCI", SERVICE_BOOT_START }, { L"storahci", SERVICE_BOOT_START }
    };
    WCHAR Path[MAX_PATH], Binary[MAX_PATH];
    unsigned Index;

    SetVirtioChain();
    EnumError = DetailSizeError = DetailError = OpenDiskError = IoctlError = ERROR_SUCCESS;
    ParentError = ServiceError = CR_SUCCESS;
    InterfaceDiskNumber = Disk.DiskNumber;
    UnreadableInterfaceFirst = FALSE;
    TargetBinary = TRUE;
    TargetName = L"vioscsi";
    FailServiceCopy = FailImageWrite = ExtraService = ExtraFilter = InfNeeds = InfInclude = FALSE;
    HostRegHook = RefuseWrites;

    HostRegClear();
    for (Index = 0; Index < ARRAYSIZE(Services); Index++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), LIVE_SERVICES L"%s", Services[Index].Name);
        StringCchPrintfW(Binary, ARRAYSIZE(Binary), L"\\SystemRoot\\system32\\drivers\\%s.sys", Services[Index].Name);
        SetNumber(Path, L"Type", SERVICE_KERNEL_DRIVER);
        SetNumber(Path, L"Start", Services[Index].Start);
        HostRegSetString(HKEY_LOCAL_MACHINE, Path, L"ImagePath", Binary);
    }
    SetNumber(LIVE_SERVICES L"vioscsi\\Enum", L"Count", 1);
    HostRegSetString(HKEY_LOCAL_MACHINE, LIVE_DATABASE L"DriverInfFiles\\" INF, L"Active", PACKAGE);
    HostRegSetString(HKEY_LOCAL_MACHINE, LIVE_DATABASE PACKAGE_PATH L"\\Descriptors\\PCI\\VEN_1AF4&DEV_1048", L"Configuration",
                     L"scsi_inst");
    HostRegWalk(HostRegHandle(HKEY_LOCAL_MACHINE)->Key, LIVE_DATABASE PACKAGE_PATH L"\\Configurations\\scsi_inst", TRUE);
    HostRegSet(HKEY_LOCAL_MACHINE, LIVE_DATABASE ID_PATH, INF, REG_BINARY, &LiveMapping, sizeof(LiveMapping));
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

    InstallPartition = &Partition;
    Partition.DiskEntry = &Disk;
    Partition.Volume = &Volume;
    Disk.DiskNumber = 4;
    wcscpy(Volume.Info.DeviceName, L"TargetVolume");

    ResetTarget();
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists() && ServiceStart() == SERVICE_BOOT_START && !ServiceEnum() &&
          ServiceImage(Image) && Configured == 1 && Secured == 1,
          "fresh Setup did not register the boot-start service before completing");
    Check(InfCopied() && PackageCopied() && MappingCopied(),
          "fresh Setup did not copy the package and its nested PCI ID mapping");

    ResetTarget();
    TargetBinary = FALSE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_FILE_NOT_FOUND && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup accepted a missing target driver binary");

    ResetTarget();
    AddTargetService(L"vioscsi", L"existing.sys");
    TargetBinary = FALSE;
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists() && ServiceStart() == SERVICE_BOOT_START &&
          ServiceImage(L"existing.sys") && !PackageCopied() && Configured == 1,
          "fresh Setup changed an existing target service");

    ResetTarget();
    FailServiceCopy = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists() && !Configured && !Secured,
          "fresh Setup left a partial service after the registry copy failed");

    ResetTarget();
    FailImageWrite = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists() && !Configured && !Secured,
          "fresh Setup left a partial service after the ImagePath write failed");

    ResetTarget();
    HostRegRemove(HostRegKey(HKEY_LOCAL_MACHINE, LIVE_DATABASE ID_PATH), TRUE);
    Error = RunSetup(FALSE);
    Check(Error == ERROR_FILE_NOT_FOUND && !ServiceExists() && !MappingCopied() && !Configured && !Secured,
          "fresh Setup accepted a missing PCI ID mapping");
    ResetTarget();
    TargetBinary = FALSE;
    Error = RunSetup(TRUE);
    Check(!Error && !ServiceExists() && !PackageCopied() && Configured == 1 && Secured == 1,
          "upgrade did not retain its existing driver configuration");

    ResetTarget();
    SetNumber(LIVE_SERVICES L"vioscsi", L"Start", SERVICE_DEMAND_START);
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup accepted a missing service that is not boot-start");

    ResetTarget();
    SetUsbChain();
    AddTargetService(L"usbstor", L"existing-usbstor.sys");
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists() && !InfCopied() && !PackageCopied() && ServiceImage(L"existing-usbstor.sys") &&
          Configured == 1,
          "USB disk inherited the VirtIO service from the SCSI port name");

    ResetTarget();
    SetAhciNoInfChain();
    AddTargetService(L"storahci", L"existing-ahci.sys");
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists() && !InfCopied() && !PackageCopied() && ServiceImage(L"existing-ahci.sys") &&
          Configured == 1,
          "fresh Setup read the INF for a built-in driver already present in the target");

    ResetTarget();
    SetAhciChain();
    AddTargetService(L"storahci", L"existing-ahci.sys");
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists() && !InfCopied() && !PackageCopied() && ServiceImage(L"existing-ahci.sys") &&
          Configured == 1,
          "fresh Setup changed a built-in AHCI driver already present in the target");

    ResetTarget();
    SetDemandOnlyChain();
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup accepted the only ancestor service when it was not boot-start");

    ResetTarget();
    SetNoServiceChain();
    Error = RunSetup(FALSE);
    Check(!Error && !ServiceExists() && !PackageCopied() && Configured == 1 && Secured == 1,
          "fresh Setup failed when no ancestor had a service");

    for (SIZE_T Index = 0; Index < ARRAYSIZE(AncestorFailures); Index++)
    {
        ResetTarget();
        ParentError = AncestorFailures[Index].ParentError;
        ServiceError = AncestorFailures[Index].ServiceError;
        Nodes[1].Service = AncestorFailures[Index].ServiceName;
        AddTargetService(L"pci", L"existing-pci.sys");
        Error = RunSetup(FALSE);
        Check(Error == AncestorFailures[Index].Error && ServiceExists() && !InfCopied() && !PackageCopied() &&
              ServiceImage(L"existing-pci.sys") && !Configured && !Secured,
              AncestorFailures[Index].Message);
    }

    ResetTarget();
    EnumError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup swallowed a disk-interface enumeration error");

    ResetTarget();
    DetailSizeError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup swallowed an interface detail size query error");

    ResetTarget();
    DetailError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup swallowed an interface detail read error");

    ResetTarget();
    OpenDiskError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup swallowed a disk interface open error");

    ResetTarget();
    IoctlError = ERROR_ACCESS_DENIED;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_ACCESS_DENIED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup swallowed a disk number query error");

    ResetTarget();
    InterfaceDiskNumber++;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_FOUND && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup succeeded without identifying the target disk");

    ResetTarget();
    UnreadableInterfaceFirst = TRUE;
    Error = RunSetup(FALSE);
    Check(!Error && ServiceExists() && ServiceStart() == SERVICE_BOOT_START &&
          ServiceImage(Image) && InfCopied() && PackageCopied() && MappingCopied() &&
          Configured == 1 && Secured == 1,
          "fresh Setup did not register the target driver after an unrelated interface failed");

    ResetTarget();
    ExtraService = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup accepted an additional AddService without Driver Database settings");

    ResetTarget();
    ExtraFilter = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup accepted an INF filter without an AddService entry");

    ResetTarget();
    HostRegWalk(HostRegHandle(HKEY_LOCAL_MACHINE)->Key, LIVE_DATABASE PACKAGE_PATH L"\\Configurations\\scsi_inst\\Filters", TRUE);
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup copied a package with recorded PnP filters");

    ResetTarget();
    InfNeeds = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup accepted unresolved INF Needs directives");

    ResetTarget();
    InfInclude = TRUE;
    Error = RunSetup(FALSE);
    Check(Error == ERROR_NOT_SUPPORTED && !ServiceExists() && !PackageCopied() && !Configured && !Secured,
          "fresh Setup accepted an unexamined included INF");

    return HOST_CHECK_DONE();
}
