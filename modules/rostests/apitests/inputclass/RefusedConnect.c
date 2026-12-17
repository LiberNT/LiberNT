/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Add a keyboard and a mouse whose port driver refuses the connection of the class driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <ntddkbd.h>
#include <ntddmou.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

typedef HDEVINFO (WINAPI *PCREATELIST)(const GUID *, HWND);
typedef BOOL (WINAPI *PCREATEINFO)(HDEVINFO, PCWSTR, const GUID *, PCWSTR, HWND, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *PSETPROPERTY)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, const BYTE *, DWORD);
typedef BOOL (WINAPI *PCALLCLASS)(DI_FUNCTION, HDEVINFO, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *PDESTROYLIST)(HDEVINFO);
typedef DWORD (WINAPI *PSETUPNODE)(DWORD, ULONG);
typedef DWORD (WINAPI *PLOCATENODE)(PDWORD, PWSTR, ULONG);
typedef DWORD (WINAPI *PREENUMERATE)(DWORD, ULONG);
typedef DWORD (WINAPI *PGETSTATUS)(PULONG, PULONG, DWORD, ULONG);

static const GUID KeyboardClass = { 0x4D36E96B, 0xE325, 0x11CE, { 0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18 } };
static const GUID MouseClass = { 0x4D36E96F, 0xE325, 0x11CE, { 0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18 } };

static void Flush(void)
{
    fflush(stdout);
    FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
}

static ULONG ReadMap(PCWSTR Map, WCHAR Names[][64], ULONG Max)
{
    WCHAR Path[128];
    HKEY Key;
    DWORD Length;
    ULONG Count = 0;

    swprintf(Path, 128, L"HARDWARE\\DEVICEMAP\\%ls", Map);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key))
        return 0;
    for (;;)
    {
        if (Count == Max)
            break;
        Length = 64;
        if (RegEnumValueW(Key, Count, Names[Count], &Length, NULL, NULL, NULL, NULL))
            break;
        Count++;
    }
    RegCloseKey(Key);
    return Count;
}

static DWORD ReadCount(PCWSTR Path, PCWSTR Value)
{
    DWORD Count = 0, Size = sizeof(Count);
    HKEY Key;

    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key))
    {
        RegQueryValueExW(Key, Value, NULL, NULL, (BYTE *)&Count, &Size);
        RegCloseKey(Key);
    }
    return Count;
}

static void CheckClassDevice(PCSTR What, PCWSTR Device, ULONG Ioctl)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE File;
    UCHAR Buffer[64];
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Device);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok(Status == STATUS_SUCCESS, "%s: %ls opens with 0x%08lx\n", What, Device, Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = NtDeviceIoControlFile(File, NULL, NULL, NULL, &Io, Ioctl, NULL, 0, Buffer, sizeof(Buffer));
    ok(Status == STATUS_DEVICE_NOT_READY, "%s: the attribute query of %ls ends with 0x%08lx, not with the answer of its port\n",
       What, Device, Status);
    NtClose(File);
}

static void RunCase(PCSTR What, const GUID *Class, PCWSTR Name, PCWSTR Map, ULONG Ioctl)
{
    HMODULE SetupApi = LoadLibraryW(L"setupapi.dll"), CfgMgr = LoadLibraryW(L"cfgmgr32.dll");
    PCREATELIST CreateList = (PCREATELIST)GetProcAddress(SetupApi, "SetupDiCreateDeviceInfoList");
    PCREATEINFO CreateInfo = (PCREATEINFO)GetProcAddress(SetupApi, "SetupDiCreateDeviceInfoW");
    PSETPROPERTY SetProperty = (PSETPROPERTY)GetProcAddress(SetupApi, "SetupDiSetDeviceRegistryPropertyW");
    PCALLCLASS CallClass = (PCALLCLASS)GetProcAddress(SetupApi, "SetupDiCallClassInstaller");
    PDESTROYLIST DestroyList = (PDESTROYLIST)GetProcAddress(SetupApi, "SetupDiDestroyDeviceInfoList");
    PSETUPNODE SetupNode = (PSETUPNODE)GetProcAddress(CfgMgr ? CfgMgr : SetupApi, "CM_Setup_DevNode");
    PLOCATENODE LocateNode = (PLOCATENODE)GetProcAddress(CfgMgr ? CfgMgr : SetupApi, "CM_Locate_DevNodeW");
    PREENUMERATE Reenumerate = (PREENUMERATE)GetProcAddress(CfgMgr ? CfgMgr : SetupApi, "CM_Reenumerate_DevNode");
    PGETSTATUS GetStatus = (PGETSTATUS)GetProcAddress(CfgMgr ? CfgMgr : SetupApi, "CM_Get_DevNode_Status");
    static const WCHAR HardwareId[] = L"Root\\RefusePort\0";
    WCHAR Image[MAX_PATH], *Slash, Path[128], Before[16][64], After[16][64], Added[64];
    ULONG BeforeCount, AfterCount, Index, Other, Kept;
    SC_HANDLE Manager, Service;
    SP_DEVINFO_DATA Info;
    HDEVINFO Set;
    HKEY Key;
    DWORD Root, Refused = 0, Disconnects, Flags = 0, Error;
    ULONG Status = 0, Problem = 0;
    int Waited;

    if (!CreateList || !CreateInfo || !SetProperty || !CallClass || !DestroyList || !SetupNode || !LocateNode || !Reenumerate || !GetStatus)
    {
        skip("%s: setupapi or cfgmgr32 is missing\n", What);
        return;
    }

    GetModuleFileNameW(NULL, Image + 4, MAX_PATH - 4);
    memcpy(Image, L"\\??\\", 4 * sizeof(WCHAR));
    Slash = wcsrchr(Image, L'\\');
    swprintf(Slash + 1, MAX_PATH - (Slash + 1 - Image), L"%ls.sys", Name);
    swprintf(Path, 128, L"SYSTEM\\CurrentControlSet\\Services\\%ls", Name);
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    Service = CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Image, NULL, NULL, NULL, NULL, NULL);
    if (!Service && GetLastError() == ERROR_SERVICE_EXISTS)
        Service = OpenServiceW(Manager, Name, SERVICE_ALL_ACCESS);
    if (!Service)
    {
        skip("%s: no service for the port driver: %lu\n", What, GetLastError());
        return;
    }
    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_ALL_ACCESS, &Key))
    {
        RegDeleteValueW(Key, L"ConnectRequestsRefused");
        RegDeleteValueW(Key, L"DisconnectRequests");
        RegCloseKey(Key);
    }
    BeforeCount = ReadMap(Map, Before, 16);
    trace("%s: %lu class devices in the device map before the addition\n", What, BeforeCount);

    Set = CreateList(Class, NULL);
    Info.cbSize = sizeof(Info);
    if (Set == INVALID_HANDLE_VALUE ||
        !CreateInfo(Set, Name, Class, NULL, NULL, DICD_GENERATE_ID, &Info) ||
        !SetProperty(Set, &Info, SPDRP_HARDWAREID, (const BYTE *)HardwareId, sizeof(HardwareId)) ||
        !CallClass(DIF_REGISTERDEVICE, Set, &Info))
    {
        skip("%s: the root device was not registered: %lu\n", What, GetLastError());
        DeleteService(Service);
        return;
    }
    SetProperty(Set, &Info, SPDRP_SERVICE, (const BYTE *)Name, (DWORD)((wcslen(Name) + 1) * sizeof(WCHAR)));
    SetProperty(Set, &Info, SPDRP_CONFIGFLAGS, (const BYTE *)&Flags, sizeof(Flags));
    trace("%s: the device is registered, starting it\n", What);
    Flush();
    Error = SetupNode(Info.DevInst, 0);
    if (!LocateNode(&Root, NULL, 0))
        Reenumerate(Root, 0x1);
    for (Waited = 0; Waited < 10; Waited++)
    {
        Sleep(1000);
        Refused = ReadCount(Path, L"ConnectRequestsRefused");
        if (Refused)
            break;
    }
    Sleep(2000);
    GetStatus(&Status, &Problem, Info.DevInst, 0);
    AfterCount = ReadMap(Map, After, 16);
    Added[0] = 0;
    for (Other = 0; Other < AfterCount; Other++)
    {
        for (Index = 0; Index < BeforeCount; Index++)
        {
            if (!wcscmp(Before[Index], After[Other]))
                break;
        }
        if (Index == BeforeCount)
            wcscpy(Added, After[Other]);
    }
    for (Index = 0, Kept = 0; Index < BeforeCount; Index++)
    {
        for (Other = 0; Other < AfterCount; Other++)
        {
            if (!wcscmp(Before[Index], After[Other]))
                break;
        }
        if (Other < AfterCount)
            Kept++;
        else
            trace("%s: %ls left the device map\n", What, Before[Index]);
    }
    trace("%s: setup %lu, connections refused %lu, status 0x%08lx, problem %lu, started %d, class devices %lu after\n",
          What, Error, Refused, Status, Problem, !!(Status & 0x00000008), AfterCount);
    Flush();
    ok(Refused >= 1, "%s: the class driver never asked the port driver to connect\n", What);
    ok(Kept == BeforeCount, "%s: %lu of %lu class devices left the device map\n", What, BeforeCount - Kept, BeforeCount);
    ok(AfterCount == BeforeCount + 1, "%s: %lu class devices in the device map after the addition, %lu before\n",
       What, AfterCount, BeforeCount);
    if (Added[0])
        CheckClassDevice(What, Added, Ioctl);
    else
        skip("%s: the device map has no class device for the refused port\n", What);
    Flush();

    CallClass(DIF_REMOVE, Set, &Info);
    Sleep(2000);
    Disconnects = ReadCount(Path, L"DisconnectRequests");
    trace("%s: %lu class devices in the device map after the removal\n", What, ReadMap(Map, After, 16));
    ok(Disconnects == 0, "%s: the class driver sent %lu disconnect requests to the port that refused its connection\n",
       What, Disconnects);
    Flush();
    DestroyList(Set);
    DeleteService(Service);
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}

START_TEST(KbdclassRefusedConnect)
{
    RunCase("keyboard", &KeyboardClass, L"refusekbd", L"KeyboardClass", IOCTL_KEYBOARD_QUERY_ATTRIBUTES);
}

START_TEST(MouclassRefusedConnect)
{
    RunCase("mouse", &MouseClass, L"refusemou", L"PointerClass", IOCTL_MOUSE_QUERY_ATTRIBUTES);
}
