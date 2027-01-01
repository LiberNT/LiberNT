/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a bus relations request held pending by one device does not hold back the start of its sibling
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <swdevice.h>

#define IOCTL_ASYNCENUM_RELEASE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_NEITHER, FILE_ANY_ACCESS)

static const GUID TestClass = {0x4d36e97d, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR PendIds[] = L"ROOT\\KMTESTASYNCENUM\0";
static const WCHAR BlockIds[] = L"ROOT\\KMTESTASYNCENUMBLOCK\0";
static const WCHAR PendKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestAsyncEnum\\Results";
static const WCHAR BlockKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestAsyncEnum\\ResultsBlock";
static PCWSTR BusIds;
static DWORD BusIdsSize;
static PCWSTR ResultsKey;

typedef struct _INSTALL_CONTEXT
{
    WCHAR InfPath[MAX_PATH];
    BOOL Success;
    DWORD Error;
} INSTALL_CONTEXT, *PINSTALL_CONTEXT;

static DWORD ReadValue(PCWSTR Name)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value), Type = 0;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ResultsKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return MAXDWORD;
    if (RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)&Value, &Size) != ERROR_SUCCESS || Type != REG_DWORD)
        Value = MAXDWORD;
    RegCloseKey(Key);
    return Value;
}

static DWORD WINAPI InstallThread(PVOID Parameter)
{
    PINSTALL_CONTEXT Context = Parameter;
    BOOL Reboot = FALSE;

    Context->Success = UpdateDriverForPlugAndPlayDevicesW(NULL, BusIds, Context->InfPath,
                                                          INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
    Context->Error = GetLastError();
    return 0;
}

static VOID ReleaseHeldRelations(VOID)
{
    HANDLE Control;
    DWORD Returned;
    BOOL Success;

    Control = CreateFileW(L"\\\\.\\GLOBALROOT\\Device\\KmtestAsyncEnum", 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, 0, NULL);
    ok(Control != INVALID_HANDLE_VALUE, "Opening the fixture control device failed: %lu\n", GetLastError());
    if (Control == INVALID_HANDLE_VALUE)
        return;
    Success = DeviceIoControl(Control, IOCTL_ASYNCENUM_RELEASE, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Success, "Releasing the held relations failed: %lu\n", GetLastError());
    CloseHandle(Control);
}

static BOOL ReadQueries(PDWORD First, PDWORD Second)
{
    *First = ReadValue(L"Child0Queries");
    *Second = ReadValue(L"Child1Queries");
    ok(*First != MAXDWORD, "No count of the queries of child 0\n");
    ok(*Second != MAXDWORD, "No count of the queries of child 1\n");
    return *First != MAXDWORD && *Second != MAXDWORD;
}

/* CM_Reenumerate_DevNode documents that it enumerates the devices of the device and of all of its children */
static VOID CheckRescan(DEVINST Device, PCWSTR Name, BOOL AsksFirst, BOOL AsksSecond)
{
    DWORD First, Second, FirstNow, SecondNow;
    CONFIGRET Cr;
    BOOL Counted;

    Counted = ReadQueries(&First, &Second);
    Cr = CM_Reenumerate_DevNode(Device, CM_REENUMERATE_SYNCHRONOUS);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (!ReadQueries(&FirstNow, &SecondNow) || !Counted)
        return;
    trace("Rescan of %ls: child 0 %lu -> %lu, child 1 %lu -> %lu\n", Name, First, FirstNow, Second, SecondNow);
    ok((FirstNow > First) == AsksFirst, "Rescan of %ls: child 0 asked %lu times\n", Name, FirstNow - First);
    ok((SecondNow > Second) == AsksSecond, "Rescan of %ls: child 1 asked %lu times\n", Name, SecondNow - Second);
}

static VOID WINAPI SoftwareDeviceCreated(HSWDEVICE Device, HRESULT Result, PVOID Context, PCWSTR Instance)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Instance);

    ok_eq_hex(Result, S_OK);
    SetEvent(Context);
}

static BOOL CreateSoftwareDevice(HANDLE Created)
{
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    HSWDEVICE Device = NULL;
    HRESULT Result;

    Info.pszInstanceId = L"0";
    Info.pszDeviceDescription = L"Kmtest software device";
    Info.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesNoDisplayInUI;
    ResetEvent(Created);
    Result = SwDeviceCreate(L"KmtestRescan", L"HTREE\\ROOT\\0", &Info, 0, NULL, SoftwareDeviceCreated, Created, &Device);
    ok_eq_hex(Result, S_OK);
    if (Result != S_OK)
        return FALSE;
    ok_eq_ulong(WaitForSingleObject(Created, 10000), WAIT_OBJECT_0);
    SwDeviceClose(Device);
    return TRUE;
}

/* A new child of the root is no rescan, which would ask both children every time; the install of a child may ask it too */
static VOID CheckSoftwareDevice(VOID)
{
    ULONG Round, Quiet = 0;
    HANDLE Created;

    Created = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Created != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (!Created)
        return;

    for (Round = 0; Round < 5; Round++)
    {
        DWORD First, Second, FirstNow, SecondNow;
        BOOL Counted = ReadQueries(&First, &Second);

        if (!CreateSoftwareDevice(Created))
            break;
        if (ReadQueries(&FirstNow, &SecondNow) && Counted && FirstNow == First && SecondNow == Second)
            Quiet++;
    }
    trace("%lu of %lu software devices were created without asking the children\n", Quiet, Round);
    ok(Quiet != 0, "Every software device asked the children of the bus\n");
    CloseHandle(Created);
}

static VOID CheckRescans(DEVINST Bus)
{
    WCHAR ChildId[MAX_DEVICE_ID_LEN];
    DEVINST Root, Child;
    CONFIGRET Cr;

    CheckRescan(Bus, L"the bus", TRUE, TRUE);

    Cr = CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr == CR_SUCCESS)
        CheckRescan(Root, L"the root", TRUE, TRUE);

    for (Cr = CM_Get_Child(&Child, Bus, 0); Cr == CR_SUCCESS; Cr = CM_Get_Sibling(&Child, Child, 0))
    {
        Cr = CM_Get_Device_IDW(Child, ChildId, RTL_NUMBER_OF(ChildId), 0);
        ok_eq_ulong(Cr, CR_SUCCESS);
        if (Cr == CR_SUCCESS && ChildId[wcslen(ChildId) - 1] == L'0')
            break;
    }
    ok(Cr == CR_SUCCESS, "Child 0 not found: %lu\n", Cr);
    if (Cr == CR_SUCCESS)
        CheckRescan(Child, L"child 0", TRUE, FALSE);

    CheckSoftwareDevice();
}

static VOID CheckChildren(PCWSTR BusInstance)
{
    DEVINST Bus, Child;
    ULONG Status, Problem, Count = 0;
    CONFIGRET Cr;

    Cr = CM_Locate_DevNodeW(&Bus, (DEVINSTID_W)BusInstance, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr != CR_SUCCESS)
        return;

    /* A synchronous enumeration of the bus completes behind every request queued before it */
    Cr = CM_Reenumerate_DevNode(Bus, CM_REENUMERATE_SYNCHRONOUS);
    ok_eq_ulong(Cr, CR_SUCCESS);

    for (Cr = CM_Get_Child(&Child, Bus, 0); Cr == CR_SUCCESS; Cr = CM_Get_Sibling(&Child, Child, 0))
    {
        Count++;
        Cr = CM_Get_DevNode_Status(&Status, &Problem, Child, 0);
        ok_eq_ulong(Cr, CR_SUCCESS);
        ok(Status & DN_STARTED, "Child %lu is not started: status %lx problem %lu\n", Count, Status, Problem);
        ok(!(Status & DN_HAS_PROBLEM), "Child %lu has problem %lu\n", Count, Problem);
    }
    ok_eq_ulong(Count, 2UL);

    ok_eq_ulong(ReadValue(L"Child0Enumerated"), 1UL);
    ok_eq_ulong(ReadValue(L"Child1Enumerated"), 1UL);

    CheckRescans(Bus);
}

static VOID WatchStarts(BOOL Block, HANDLE FirstHeld, HANDLE SecondStarted)
{
    DWORD Wait;

    Wait = WaitForSingleObject(FirstHeld, 10000);
    ok_eq_ulong(Wait, WAIT_OBJECT_0);
    if (Wait != WAIT_OBJECT_0)
        return;

    /* A bus relations request still inside its dispatch routine holds back the start of the sibling */
    if (Block)
    {
        ReleaseHeldRelations();
        Wait = WaitForSingleObject(SecondStarted, 10000);
        ok_eq_ulong(Wait, WAIT_OBJECT_0);
        ok_eq_ulong(ReadValue(L"SecondWhileFirstHeld"), 0UL);
        ok(ReadValue(L"FirstChild") != ReadValue(L"SecondChild"), "The held child %lu was also the second started\n",
           ReadValue(L"FirstChild"));
        return;
    }

    Wait = WaitForSingleObject(SecondStarted, 5000);
    ok(Wait == WAIT_OBJECT_0, "The second child was not started while the first child's bus relations were pending\n");
    ok_eq_ulong(ReadValue(L"SecondWhileFirstHeld"), 1UL);
    ok(ReadValue(L"FirstChild") != ReadValue(L"SecondChild"), "Both starts went to child %lu\n",
       ReadValue(L"FirstChild"));

    ReleaseHeldRelations();
    Wait = WaitForSingleObject(SecondStarted, 10000);
    ok_eq_ulong(Wait, WAIT_OBJECT_0);
}

static VOID InstallAndWatch(PINSTALL_CONTEXT Install, BOOL Block, PCWSTR BusInstance, HANDLE FirstHeld,
                            HANDLE SecondStarted)
{
    HANDLE Thread;
    DWORD Wait;

    /* The install may wait for the bus and its children, so it runs while this thread watches the starts */
    Thread = CreateThread(NULL, 0, InstallThread, Install, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;

    WatchStarts(Block, FirstHeld, SecondStarted);

    Wait = WaitForSingleObject(Thread, 30000);
    ok_eq_ulong(Wait, WAIT_OBJECT_0);
    if (Wait == WAIT_OBJECT_0)
    {
        ok(Install->Success, "Installing the fixture failed: %lu\n", Install->Error);
        CheckChildren(BusInstance);
    }
    else
    {
        ReleaseHeldRelations();
        WaitForSingleObject(Thread, 30000);
    }
    CloseHandle(Thread);
}

static BOOL RegisterBus(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PWSTR BusInstance, DWORD BusInstanceLength)
{
    BOOL Success;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestAsyncEnum", &TestClass, L"Kmtest async enumeration fixture",
                                       NULL, DICD_GENERATE_ID, Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_HARDWAREID, (const BYTE *)BusIds,
                                                BusIdsSize);
    ok(Success, "Setting hardware ID failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, Device);
    ok(Success, "Registering the test devnode failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    if (!SetupDiGetDeviceInstanceIdW(Devices, Device, BusInstance, BusInstanceLength, NULL))
    {
        ok(FALSE, "SetupDiGetDeviceInstanceId failed: %lu\n", GetLastError());
        BusInstance[0] = UNICODE_NULL;
    }
    return TRUE;
}

static BOOL LocateInf(PINSTALL_CONTEXT Install)
{
    DWORD Length;
    PWSTR Filename;

    Length = GetModuleFileNameW(NULL, Install->InfPath, RTL_NUMBER_OF(Install->InfPath));
    ok(Length != 0 && Length < RTL_NUMBER_OF(Install->InfPath), "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= RTL_NUMBER_OF(Install->InfPath))
        return FALSE;
    Filename = wcsrchr(Install->InfPath, L'\\');
    if (!Filename ||
        Filename - Install->InfPath + RTL_NUMBER_OF(L"\\kmtest_asyncenum.inf") > RTL_NUMBER_OF(Install->InfPath))
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, L"kmtest_asyncenum.inf");
    return TRUE;
}

static VOID RunScenario(PINSTALL_CONTEXT Install, PCWSTR Ids, DWORD IdsSize, PCWSTR Key, HANDLE FirstHeld,
                        HANDLE SecondStarted)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR BusInstance[MAX_DEVICE_ID_LEN];
    HDEVINFO Devices;
    BOOL Success;

    BusIds = Ids;
    BusIdsSize = IdsSize;
    ResultsKey = Key;
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, ResultsKey);
    ResetEvent(FirstHeld);
    ResetEvent(SecondStarted);

    Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    if (RegisterBus(Devices, &Device, BusInstance, RTL_NUMBER_OF(BusInstance)))
    {
        InstallAndWatch(Install, Ids == BlockIds, BusInstance, FirstHeld, SecondStarted);

        Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
    }

    Success = SetupDiDestroyDeviceInfoList(Devices);
    ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
}

START_TEST(IoAsyncEnum)
{
    INSTALL_CONTEXT Install;
    HANDLE FirstHeld, SecondStarted;

    ZeroMemory(&Install, sizeof(Install));
    if (!LocateInf(&Install))
        return;

    FirstHeld = CreateEventW(NULL, TRUE, FALSE, L"Global\\KmtestAsyncEnumFirstHeld");
    ok(FirstHeld != NULL, "Creating the first-held event failed: %lu\n", GetLastError());
    SecondStarted = CreateEventW(NULL, TRUE, FALSE, L"Global\\KmtestAsyncEnumSecondStarted");
    ok(SecondStarted != NULL, "Creating the second-started event failed: %lu\n", GetLastError());

    if (FirstHeld && SecondStarted)
    {
        trace("First bus relations held pending\n");
        RunScenario(&Install, PendIds, sizeof(PendIds), PendKey, FirstHeld, SecondStarted);
        trace("First bus relations blocking in their dispatch routine\n");
        RunScenario(&Install, BlockIds, sizeof(BlockIds), BlockKey, FirstHeld, SecondStarted);
    }

    if (SecondStarted)
        CloseHandle(SecondStarted);
    if (FirstHeld)
        CloseHandle(FirstHeld);
}
