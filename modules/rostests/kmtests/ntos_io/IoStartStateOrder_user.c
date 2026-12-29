/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a started device is asked for its state before its children, and opens only once it started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <strsafe.h>
#include <regstr.h>

static const GUID TestClass = {0x4d36e97d, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR DeviceIds[] = L"ROOT\\KMTESTSTARTSTATE\0";
static const WCHAR ResultsKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestStartState\\Results";

static const struct
{
    PCWSTR Name;
    BOOL Started;
} Phases[] =
{
    { L"Unattached", FALSE }, { L"Attached", FALSE }, { L"Before", FALSE }, { L"Start", FALSE }, { L"After", TRUE },
};

static const struct
{
    PCWSTR Name;
    NTSTATUS Refused;
    NTSTATUS Started;
} Kinds[] =
{
    { L"Function", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Physical", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Data", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Path", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Thread", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Interface", STATUS_OBJECT_NAME_NOT_FOUND, STATUS_SUCCESS },
    { L"Control", STATUS_SUCCESS, STATUS_SUCCESS },
    { L"Relative", STATUS_SUCCESS, STATUS_SUCCESS },
    { L"Initializing", STATUS_NO_SUCH_DEVICE, STATUS_NO_SUCH_DEVICE },
};

static DWORD ReadResult(PCWSTR Name)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value), Type = 0;

    if (RegGetValueW(HKEY_LOCAL_MACHINE, ResultsKey, Name, RRF_RT_REG_DWORD, &Type, &Value, &Size) != ERROR_SUCCESS)
        return MAXDWORD;
    return Value;
}

static BOOL LocateInf(PWSTR InfPath, DWORD InfPathLength)
{
    DWORD Length;
    PWSTR Filename;

    Length = GetModuleFileNameW(NULL, InfPath, InfPathLength);
    ok(Length != 0 && Length < InfPathLength, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= InfPathLength)
        return FALSE;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_startstate.inf") > InfPathLength)
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, L"kmtest_startstate.inf");
    return TRUE;
}

static VOID CheckOrder(PCWSTR Instance)
{
    DEVINST Device;
    ULONG Status = 0, Problem = 0;
    ULONG Phase, Kind;
    WCHAR Name[64];
    NTSTATUS Expected;
    DWORD Result;
    CONFIGRET Cr;

    Cr = CM_Locate_DevNodeW(&Device, (DEVINSTID_W)Instance, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr != CR_SUCCESS)
        return;

    Cr = CM_Get_DevNode_Status(&Status, &Problem, Device, 0);
    ok_eq_ulong(Cr, CR_SUCCESS);
    ok(Status & DN_STARTED, "The device is not started: status %lx problem %lu\n", Status, Problem);

    /* A synchronous enumeration completes behind every request queued before it */
    Cr = CM_Reenumerate_DevNode(Device, CM_REENUMERATE_SYNCHRONOUS);
    ok_eq_ulong(Cr, CR_SUCCESS);

    ok_eq_ulong(ReadResult(L"StateFirst"), 1UL);

    /* The PnP manager fails create requests until the start request completes (design guidelines for starting devices) */
    for (Phase = 0; Phase < RTL_NUMBER_OF(Phases); Phase++)
    {
        for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
        {
            StringCbPrintfW(Name, sizeof(Name), L"%s%s", Phases[Phase].Name, Kinds[Kind].Name);
            Result = ReadResult(Name);
            Expected = Phases[Phase].Started ? Kinds[Kind].Started : Kinds[Kind].Refused;
            ok(Result == (DWORD)Expected, "%S is 0x%08lx, expected 0x%08lx\n", Name, Result, Expected);
        }
    }
}

static BOOL SetSwitch(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PCWSTR Name, DWORD Value)
{
    HKEY Key;
    LONG Error;

    Key = SetupDiCreateDevRegKeyW(Devices, Device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, NULL, NULL);
    ok(Key != INVALID_HANDLE_VALUE, "Opening device parameters failed: %lu\n", GetLastError());
    if (Key == INVALID_HANDLE_VALUE)
        return FALSE;
    Error = RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    ok(Error == ERROR_SUCCESS, "%ls failed: %ld\n", Name, Error);
    return Error == ERROR_SUCCESS;
}

typedef struct _DISABLE_STATE
{
    BOOL Blocked;
    BOOL NeedRestart;
    ULONG Queries;
} DISABLE_STATE, *PDISABLE_STATE;

static VOID CheckState(DEVINST Node, PCWSTR Id, const DISABLE_STATE *State, DWORD ConfigFlags, PCSTR Step, ULONG Flags)
{
    WCHAR Path[MAX_DEVICE_ID_LEN + 64];
    DWORD Value = 0xdeadbeef, Size = sizeof(Value);
    ULONG Status = 0, Problem = 0;
    ULONG Expected = (State->Blocked ? 0 : DN_DISABLEABLE) | (State->NeedRestart ? DN_NEED_RESTART : 0);
    CONFIGRET Cr;
    LONG Error;

    Cr = CM_Get_DevNode_Status(&Status, &Problem, Node, 0);
    ok(Cr == CR_SUCCESS, "%s %lx: status %lx\n", Step, Flags, Cr);
    ok((Status & (DN_DISABLEABLE | DN_NEED_RESTART | DN_STARTED | DN_HAS_PROBLEM)) == (Expected | DN_STARTED),
       "%s %lx: device status %08lx, expected %08lx, problem %lu\n", Step, Flags, Status, Expected | DN_STARTED, Problem);
    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"SYSTEM\\CurrentControlSet\\Enum\\%s", Id);
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"ConfigFlags", RRF_RT_REG_DWORD, NULL, &Value, &Size);
    ok(Error == ERROR_SUCCESS && Value == ConfigFlags, "%s %lx: ConfigFlags %lx, expected %lx, error %ld\n", Step, Flags,
       Value, ConfigFlags, Error);
    ok(ReadResult(L"QueryRemoves") == State->Queries, "%s %lx: the driver was asked %lu times, expected %lu\n", Step,
       Flags, ReadResult(L"QueryRemoves"), State->Queries);
}

static VOID CheckChangeState(HDEVINFO Devices, PSP_DEVINFO_DATA Device, DWORD Change, DWORD Expected, BOOL Reboot,
                             PCSTR Step)
{
    SP_PROPCHANGE_PARAMS Params = { { sizeof(SP_CLASSINSTALL_HEADER), DIF_PROPERTYCHANGE } };
    SP_DEVINSTALL_PARAMS_W Install = { sizeof(Install) };
    DWORD Error;
    BOOL Success;

    Params.StateChange = Change;
    Params.Scope = DICS_FLAG_GLOBAL;
    ok(SetupDiSetClassInstallParamsW(Devices, Device, &Params.ClassInstallHeader, sizeof(Params)),
       "%s: parameters %lu\n", Step, GetLastError());
    SetLastError(0xdeadbeef);
    Success = SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, Devices, Device);
    Error = GetLastError();
    ok(SetupDiGetDeviceInstallParamsW(Devices, Device, &Install), "%s: install parameters %lu\n", Step, GetLastError());
    ok(Success == (Expected == ERROR_SUCCESS) && Error == Expected, "%s: %d, error %lx, expected %lx\n", Step, Success,
       Error, Expected);
    ok((Install.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART)) == (Reboot ? DI_NEEDREBOOT : 0), "%s: flags %lx\n", Step,
       Install.Flags);
    Install.Flags &= ~(DI_NEEDREBOOT | DI_NEEDRESTART);
    ok(SetupDiSetDeviceInstallParamsW(Devices, Device, &Install), "%s: install parameters %lu\n", Step, GetLastError());
}

static VOID CheckDisable(HDEVINFO Devices, PSP_DEVINFO_DATA Device, BOOL Blocked)
{
    static const ULONG Cases[] =
    {
        CM_DISABLE_UI_NOT_OK, CM_DISABLE_PERSIST | CM_DISABLE_UI_NOT_OK, CM_DISABLE_PERSIST, CM_DISABLE_ABSOLUTE,
        CM_DISABLE_POLITE, CM_DISABLE_ABSOLUTE | CM_DISABLE_UI_NOT_OK, CM_DISABLE_PERSIST | CM_DISABLE_ABSOLUTE,
        CM_DISABLE_PERSIST | CM_DISABLE_ABSOLUTE | CM_DISABLE_UI_NOT_OK
    };
    DISABLE_STATE State = { Blocked, FALSE, 0 };
    WCHAR Id[MAX_DEVICE_ID_LEN], Name[MAX_PATH] = L"sentinel";
    PNP_VETO_TYPE Type = PNP_VetoTypeUnknown;
    ULONG Index, Round, Flags, Stored, Status = 0, Problem = 0;
    DEVINST Node;
    CONFIGRET Cr, Refusal = Blocked ? CR_NOT_DISABLEABLE : CR_REMOVE_VETOED;

    if (!SetupDiGetDeviceInstanceIdW(Devices, Device, Id, RTL_NUMBER_OF(Id), NULL))
    {
        ok(FALSE, "Instance ID failed %lu\n", GetLastError());
        return;
    }
    Cr = CM_Locate_DevNodeW(&Node, Id, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr != CR_SUCCESS || !SetSwitch(Devices, Device, L"VetoRemove", 1))
        return;

    CheckState(Node, Id, &State, 0, "start", 0);
    Cr = CM_Query_And_Remove_SubTreeW(Node, &Type, Name, RTL_NUMBER_OF(Name), CM_REMOVE_UI_NOT_OK);
    State.Queries++;
    ok_eq_ulong(Cr, CR_REMOVE_VETOED);
    ok_eq_ulong(Type, PNP_VetoDevice);
    ok(!_wcsicmp(Name, Id), "Veto name %ls\n", Name);
    CheckState(Node, Id, &State, 0, "query", 0);

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Flags = Cases[Index];
        Stored = (Flags & CM_DISABLE_PERSIST) ? CONFIGFLAG_DISABLED : 0;
        for (Round = 0; Round < 2; Round++)
        {
            Cr = CM_Disable_DevNode(Node, Flags);
            ok(Cr == Refusal, "disable %lx: %lx, expected %lx\n", Flags, Cr, Refusal);
            if (!Blocked)
            {
                State.Queries++;
                State.NeedRestart |= Stored != 0;
            }
            CheckState(Node, Id, &State, Stored, "disable", Flags);
        }
        ok_eq_ulong(CM_Enable_DevNode(Node, 0), CR_SUCCESS);
        CheckState(Node, Id, &State, 0, "enable", Flags);
    }

    CheckChangeState(Devices, Device, DICS_DISABLE, Blocked ? ERROR_NOT_DISABLEABLE : ERROR_INVALID_DATA, FALSE,
                     "change disable");
    State.Queries += !Blocked;
    CheckState(Node, Id, &State, CONFIGFLAG_DISABLED, "change disable", 0);
    CheckChangeState(Devices, Device, DICS_ENABLE, ERROR_SUCCESS, !Blocked, "change enable");
    CheckState(Node, Id, &State, 0, "change enable", 0);

    if (!Blocked)
    {
        SetSwitch(Devices, Device, L"VetoRemove", 0);
        return;
    }

    SetLastError(0xdeadbeef);
    ok(!SetupDiCallClassInstaller(DIF_REMOVE, Devices, Device), "A device that cannot be disabled was removed\n");
    ok(GetLastError() == ERROR_NOT_DISABLEABLE, "Removal error %lx\n", GetLastError());
    CheckState(Node, Id, &State, 0, "remove", 0);
    SetSwitch(Devices, Device, L"VetoRemove", 0);

    /* The next start of the device asks for its state again */
    SetSwitch(Devices, Device, L"NotDisableable", 0);
    ok_eq_ulong(CM_Query_And_Remove_SubTreeW(Node, NULL, NULL, 0, CM_REMOVE_UI_NOT_OK), CR_SUCCESS);
    ok_eq_ulong(CM_Get_DevNode_Status(&Status, &Problem, Node, 0), CR_SUCCESS);
    ok((Status & (DN_STARTED | DN_DISABLEABLE)) == DN_DISABLEABLE, "Removed device status %08lx, problem %lu\n", Status,
       Problem);
    ok_eq_ulong(CM_Setup_DevNode(Node, CM_SETUP_DEVNODE_READY), CR_SUCCESS);
    ok_eq_ulong(CM_Get_DevNode_Status(&Status, &Problem, Node, 0), CR_SUCCESS);
    ok((Status & (DN_STARTED | DN_DISABLEABLE)) == (DN_STARTED | DN_DISABLEABLE), "Device status %08lx, problem %lu\n",
       Status, Problem);
}

static VOID RunFixture(BOOL Disable, BOOL Blocked)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    WCHAR InfPath[MAX_PATH];
    HDEVINFO Devices;
    BOOL Success, Reboot = FALSE;

    if (!LocateInf(InfPath, RTL_NUMBER_OF(InfPath)))
        return;
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, ResultsKey);

    Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestStartState", &TestClass, L"Kmtest start state order fixture",
                                       NULL, DICD_GENERATE_ID, &Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (Success)
    {
        Success = SetupDiSetDeviceRegistryPropertyW(Devices, &Device, SPDRP_HARDWAREID, (const BYTE *)DeviceIds,
                                                    sizeof(DeviceIds));
        ok(Success, "Setting hardware ID failed: %lu\n", GetLastError());
    }
    if (Success)
    {
        Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, &Device);
        ok(Success, "Registering the test devnode failed: %lu\n", GetLastError());
    }
    if (Success)
    {
        Success = SetupDiGetDeviceInstanceIdW(Devices, &Device, Instance, RTL_NUMBER_OF(Instance), NULL);
        ok(Success, "SetupDiGetDeviceInstanceId failed: %lu\n", GetLastError());
        if (Success)
        {
            if (Disable)
                SetSwitch(Devices, &Device, L"NotDisableable", Blocked);
            Success = UpdateDriverForPlugAndPlayDevicesW(NULL, DeviceIds, InfPath,
                                                         INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
            ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
            if (Success && Disable)
                CheckDisable(Devices, &Device, Blocked);
            else if (Success)
                CheckOrder(Instance);
        }

        Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
    }

    Success = SetupDiDestroyDeviceInfoList(Devices);
    ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
}

START_TEST(IoStartStateOrder)
{
    RunFixture(FALSE, FALSE);
}

START_TEST(IoDisableVeto)
{
    RunFixture(TRUE, FALSE);
    RunFixture(TRUE, TRUE);
}
