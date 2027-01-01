/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device that returns with other hardware or compatible IDs gets its driver selected again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <initguid.h>
#include <devpkey.h>

#define ENUMERATOR L"LNTIDCHANGE"
#define FIRST_ID   L"ROOT\\SWENUM"
#define SECOND_ID  L"ROOT\\VDRVROOT"
#define MOUSE_ID   L"HID_DEVICE_SYSTEM_MOUSE"
#define UNKNOWN_ID L"LNTIDCHANGEUNKNOWN"
#define UNKNOWN_INF L"oem4095.inf"
#define MARKER     L"LntIdChange"

/* What the previous installation is no longer known by */
#define LOST_CONFIGURATION 1
#define LOST_INF           2

static WCHAR InstanceId[16];
static WCHAR DeviceId[MAX_DEVICE_ID_LEN];

static const struct
{
    PCSTR Name;
    PCWSTR HardwareIds;
    PCWSTR CompatibleIds;
    PCWSTR MatchingId;
    PCWSTR Service;
    BOOL Kept;
    BOOL KeyKept;
    ULONG Lost;
} Steps[] =
{
    { "first",                      FIRST_ID L"\0",                   NULL,             FIRST_ID,  L"swenum",   FALSE, FALSE },
    { "same IDs",                   FIRST_ID L"\0",                   NULL,             FIRST_ID,  L"swenum",   TRUE, TRUE },
    { "second",                     SECOND_ID L"\0",                  NULL,             SECOND_ID, L"vdrvroot", FALSE, TRUE },
    { "back to the first",          FIRST_ID L"\0",                   NULL,             FIRST_ID,  L"swenum",   FALSE, TRUE },
    { "an unknown ID in front",     UNKNOWN_ID L"\0" FIRST_ID L"\0",  NULL,             FIRST_ID,  L"swenum",   TRUE, TRUE },
    { "a better match in front",    SECOND_ID L"\0" FIRST_ID L"\0",   NULL,             SECOND_ID, L"vdrvroot", FALSE, TRUE },
    { "the same IDs, other order",  FIRST_ID L"\0" SECOND_ID L"\0",   NULL,             FIRST_ID,  L"swenum",   FALSE, TRUE },
    { "unknown only",               UNKNOWN_ID L"\0",                 NULL,             NULL,      NULL,        FALSE, FALSE },
    { "known again",                FIRST_ID L"\0",                   NULL,             FIRST_ID,  L"swenum",   FALSE, FALSE },
    { "an unknown compatible ID",   FIRST_ID L"\0",                   UNKNOWN_ID L"\0", FIRST_ID,  L"swenum",   TRUE, TRUE },
    { "first as a compatible ID",   UNKNOWN_ID L"\0",                 FIRST_ID L"\0",   FIRST_ID,  L"swenum",   TRUE, TRUE },
    { "second as a compatible ID",  UNKNOWN_ID L"\0",                 SECOND_ID L"\0",  SECOND_ID, L"vdrvroot", FALSE, TRUE },
    { "mouse",                      MOUSE_ID L"\0",                   NULL,             MOUSE_ID,  L"mouhid",   FALSE, FALSE },
    { "mouse to system device",     FIRST_ID L"\0",                   NULL,             FIRST_ID,  L"swenum",   FALSE, FALSE },
    { "system device to mouse",     MOUSE_ID L"\0",                   NULL,             MOUSE_ID,  L"mouhid",   FALSE, FALSE },
    { "mouse to unknown",           UNKNOWN_ID L"\0",                 NULL,             NULL,      NULL,        FALSE, FALSE },
    { "first once more",            FIRST_ID L"\0",                   NULL,             FIRST_ID,  L"swenum",   FALSE, FALSE },
    { "no configuration, new ID",   UNKNOWN_ID L"\0" FIRST_ID L"\0",  NULL,             FIRST_ID,  L"swenum",   TRUE, TRUE, LOST_CONFIGURATION },
    { "no configuration, second",   SECOND_ID L"\0",                  NULL,             SECOND_ID, L"vdrvroot", FALSE, TRUE, LOST_CONFIGURATION },
    { "INF gone, new ID",           UNKNOWN_ID L"\0" SECOND_ID L"\0", NULL,             SECOND_ID, L"vdrvroot", TRUE, TRUE, LOST_INF },
    { "both gone, new ID",          SECOND_ID L"\0",                  NULL,             SECOND_ID, L"vdrvroot", TRUE, TRUE, LOST_CONFIGURATION | LOST_INF },
    { "second to unknown",          UNKNOWN_ID L"\0",                 NULL,             NULL,      NULL,        FALSE, FALSE },
};

typedef struct _CREATION
{
    HANDLE Event;
    HRESULT Result;
} CREATION, *PCREATION;

static VOID WINAPI
DeviceCreated(
    _In_ HSWDEVICE Device,
    _In_ HRESULT Result,
    _In_opt_ PVOID Context,
    _In_opt_ PCWSTR InstanceId)
{
    PCREATION Creation = Context;

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(InstanceId);
    Creation->Result = Result;
    SetEvent(Creation->Event);
}

static DWORD CALLBACK
DeviceRemoved(
    _In_ HCMNOTIFICATION Notification,
    _In_opt_ PVOID Context,
    _In_ CM_NOTIFY_ACTION Action,
    _In_reads_bytes_(Size) PCM_NOTIFY_EVENT_DATA Data,
    _In_ DWORD Size)
{
    UNREFERENCED_PARAMETER(Notification);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Size);
    if (Action == CM_NOTIFY_ACTION_DEVICEINSTANCEREMOVED)
        SetEvent(Context);
    return ERROR_SUCCESS;
}

static CONFIGRET
GetProperty(
    _In_ DEVINST Node,
    _In_ const DEVPROPKEY *Key,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    DEVPROPTYPE Type;

    ZeroMemory(Buffer, Size);
    return CM_Get_DevNode_PropertyW(Node, Key, &Type, Buffer, &Size, 0);
}

typedef struct _INSTALLATION
{
    ULONGLONG Date;
    WCHAR DriverKey[MAX_DEVICE_ID_LEN];
} INSTALLATION, *PINSTALLATION;

static LONG
OpenDriverKey(
    _In_ PCWSTR DriverKey,
    _Out_ PHKEY Key)
{
    WCHAR Path[MAX_DEVICE_ID_LEN + 64];

    swprintf(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Control\\Class\\%ls", DriverKey);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, Key);
}

static VOID
CheckDevice(
    _In_ ULONG Step,
    _Inout_ PINSTALLATION Installation)
{
    PCWSTR MatchingId = Steps[Step].MatchingId;
    PWSTR DriverKey = Installation->DriverKey;
    PCWSTR Service = Steps[Step].Service;
    PCSTR Name = Steps[Step].Name;
    WCHAR Buffer[MAX_DEVICE_ID_LEN];
    ULONG Status = 0, Problem = 0;
    ULONGLONG Date;
    DEVINST Node;
    CONFIGRET Cr;
    LONG Error;
    HKEY Key;

    Cr = CM_Locate_DevNodeW(&Node, DeviceId, CM_LOCATE_DEVNODE_NORMAL);
    ok(Cr == CR_SUCCESS, "%s: locating the device returned %lu\n", Name, Cr);
    if (Cr != CR_SUCCESS)
        return;

    Cr = CM_Get_DevNode_Status(&Status, &Problem, Node, 0);
    ok(Cr == CR_SUCCESS, "%s: device status returned %lu\n", Name, Cr);
    ok((Problem == CM_PROB_FAILED_INSTALL) == !MatchingId, "%s: problem %lu, status %08lx\n", Name, Problem, Status);

    Cr = GetProperty(Node, &DEVPKEY_Device_Service, Buffer, sizeof(Buffer));
    if (Service)
        ok(Cr == CR_SUCCESS && !_wcsicmp(Buffer, Service), "%s: service %lu %ls\n", Name, Cr, Buffer);
    else
        ok(Cr == CR_NO_SUCH_VALUE, "%s: service %lu %ls\n", Name, Cr, Buffer);

    Cr = GetProperty(Node, &DEVPKEY_Device_ClassGuid, Buffer, sizeof(GUID));
    ok(Cr == (MatchingId ? CR_SUCCESS : CR_NO_SUCH_VALUE), "%s: class %lu\n", Name, Cr);

    Cr = GetProperty(Node, &DEVPKEY_Device_MatchingDeviceId, Buffer, sizeof(Buffer));
    if (MatchingId)
        ok(Cr == CR_SUCCESS && !_wcsicmp(Buffer, MatchingId), "%s: matching ID %lu %ls\n", Name, Cr, Buffer);
    else
        ok(Cr == CR_NO_SUCH_VALUE, "%s: matching ID %lu %ls\n", Name, Cr, Buffer);

    Cr = GetProperty(Node, &DEVPKEY_Device_Driver, Buffer, sizeof(Buffer));
    ok(Cr == (MatchingId ? CR_SUCCESS : CR_NO_SUCH_VALUE), "%s: driver key %lu %ls\n", Name, Cr, Buffer);
    if (DriverKey[0] && _wcsicmp(DriverKey, Buffer))
    {
        Error = OpenDriverKey(DriverKey, &Key);
        ok(Error == ERROR_FILE_NOT_FOUND, "%s: opening the old driver key %ls returned %ld\n", Name, DriverKey, Error);
        if (Error == ERROR_SUCCESS)
            RegCloseKey(Key);
    }
    wcscpy(DriverKey, Buffer);
    if (!MatchingId)
        return;

    Cr = GetProperty(Node, &DEVPKEY_Device_InstallDate, &Date, sizeof(Date));
    ok(Cr == CR_SUCCESS, "%s: installation date %lu\n", Name, Cr);
    if (Steps[Step].Kept)
        ok(Date == Installation->Date, "%s: installed at %I64u, before %I64u\n", Name, Date, Installation->Date);
    Installation->Date = Date;

    Error = OpenDriverKey(DriverKey, &Key);
    ok(Error == ERROR_SUCCESS, "%s: opening the driver key %ls returned %ld\n", Name, DriverKey, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegQueryValueExW(Key, MARKER, NULL, NULL, NULL, NULL);
    ok(Error == (Steps[Step].KeyKept ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND), "%s: the marker in %ls returned %ld\n", Name, DriverKey, Error);
    Error = RegSetValueExW(Key, MARKER, 0, REG_SZ, (const BYTE *)L"", sizeof(L""));
    ok(Error == ERROR_SUCCESS, "%s: marking %ls returned %ld\n", Name, DriverKey, Error);
    RegCloseKey(Key);
}

static VOID
ForgetInstallation(
    _In_ ULONG Step,
    _In_ PCWSTR DriverKey,
    _Out_writes_bytes_(InfSize) PWSTR InfName,
    _In_ DWORD InfSize)
{
    PCSTR Name = Steps[Step].Name;
    DEVINST Node;
    CONFIGRET Cr;
    LONG Error;
    HKEY Key;

    if (Steps[Step].Lost & LOST_CONFIGURATION)
    {
        Cr = CM_Locate_DevNodeW(&Node, DeviceId, CM_LOCATE_DEVNODE_PHANTOM);
        ok(Cr == CR_SUCCESS, "%s: locating the absent device returned %lu\n", Name, Cr);
        Cr = CM_Set_DevNode_PropertyW(Node, &DEVPKEY_Device_ConfigurationId, DEVPROP_TYPE_EMPTY, NULL, 0, 0);
        ok(Cr == CR_SUCCESS || Cr == CR_NO_SUCH_VALUE, "%s: removing the configuration ID returned %lu\n", Name, Cr);
    }
    if (Steps[Step].Lost & LOST_INF)
    {
        Error = OpenDriverKey(DriverKey, &Key);
        ok(Error == ERROR_SUCCESS, "%s: opening the driver key %ls returned %ld\n", Name, DriverKey, Error);
        if (Error != ERROR_SUCCESS)
            return;
        Error = RegGetValueW(Key, NULL, L"InfPath", RRF_RT_REG_SZ, NULL, InfName, &InfSize);
        ok(Error == ERROR_SUCCESS, "%s: reading the INF returned %ld\n", Name, Error);
        Error = RegSetValueExW(Key, L"InfPath", 0, REG_SZ, (const BYTE *)UNKNOWN_INF, sizeof(UNKNOWN_INF));
        ok(Error == ERROR_SUCCESS, "%s: changing the INF returned %ld\n", Name, Error);
        RegCloseKey(Key);
    }
}

static VOID
RestoreInf(
    _In_ ULONG Step,
    _In_ PCWSTR DriverKey,
    _In_ PCWSTR InfName)
{
    LONG Error;
    HKEY Key;

    Error = OpenDriverKey(DriverKey, &Key);
    ok(Error == ERROR_SUCCESS, "%s: opening the driver key %ls returned %ld\n", Steps[Step].Name, DriverKey, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegSetValueExW(Key, L"InfPath", 0, REG_SZ, (const BYTE *)InfName, (lstrlenW(InfName) + 1) * sizeof(WCHAR));
    ok(Error == ERROR_SUCCESS, "%s: restoring the INF returned %ld\n", Steps[Step].Name, Error);
    RegCloseKey(Key);
}

static BOOL
CheckStep(
    _In_ ULONG Step,
    _Inout_ PINSTALLATION Installation)
{
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    CM_NOTIFY_FILTER Filter = { sizeof(Filter) };
    CREATION Creation = { NULL, E_PENDING };
    HCMNOTIFICATION Notify = NULL;
    HANDLE Removed;
    HSWDEVICE Device;
    HRESULT Hr;
    CONFIGRET Cr;

    Creation.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Removed = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Creation.Event && Removed, "Creating events failed %lu\n", GetLastError());

    Info.pszInstanceId = InstanceId;
    Info.pszzHardwareIds = Steps[Step].HardwareIds;
    Info.pszzCompatibleIds = Steps[Step].CompatibleIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesNoDisplayInUI | SWDeviceCapabilitiesDriverRequired;
    Hr = SwDeviceCreate(ENUMERATOR, L"HTREE\\ROOT\\0", &Info, 0, NULL, DeviceCreated, &Creation, &Device);
    if (Hr == E_ACCESSDENIED)
    {
        skip("Creating a device needs an administrator\n");
        CloseHandle(Creation.Event);
        CloseHandle(Removed);
        return FALSE;
    }
    ok(Hr == S_OK, "%s: SwDeviceCreate returned %lx\n", Steps[Step].Name, Hr);
    if (FAILED(Hr))
    {
        CloseHandle(Creation.Event);
        CloseHandle(Removed);
        return FALSE;
    }
    WaitForSingleObject(Creation.Event, INFINITE);
    ok(Creation.Result == S_OK, "%s: creation result %lx\n", Steps[Step].Name, Creation.Result);
    CMP_WaitNoPendingInstallEvents(INFINITE);

    CheckDevice(Step, Installation);

    Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINSTANCE;
    wcscpy(Filter.u.DeviceInstance.InstanceId, DeviceId);
    Cr = CM_Register_Notification(&Filter, Removed, DeviceRemoved, &Notify);
    ok(Cr == CR_SUCCESS || Cr == CR_CALL_NOT_IMPLEMENTED, "%s: registering the notification returned %lu\n", Steps[Step].Name, Cr);
    SwDeviceClose(Device);
    if (Cr == CR_SUCCESS)
    {
        WaitForSingleObject(Removed, INFINITE);
        CM_Unregister_Notification(Notify);
    }
    CloseHandle(Creation.Event);
    CloseHandle(Removed);
    return TRUE;
}

static VOID
Uninstall(VOID)
{
    DEVINST Node;

    if (CM_Locate_DevNodeW(&Node, DeviceId, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS)
        CM_Uninstall_DevNode(Node, 0);
}

START_TEST(DeviceIdChange)
{
    INSTALLATION Installation = { 0 };
    WCHAR InfName[MAX_PATH] = L"";
    ULONG i;

    swprintf(InstanceId, ARRAYSIZE(InstanceId), L"%08lX", GetCurrentProcessId());
    swprintf(DeviceId, ARRAYSIZE(DeviceId), L"SWD\\" ENUMERATOR L"\\%ls", InstanceId);
    Uninstall();
    for (i = 0; i < ARRAYSIZE(Steps); i++)
    {
        ForgetInstallation(i, Installation.DriverKey, InfName, sizeof(InfName));
        if (!CheckStep(i, &Installation))
            break;
        if (Steps[i].Lost & LOST_INF)
            RestoreInf(i, Installation.DriverKey, InfName);
    }
    Uninstall();
}
