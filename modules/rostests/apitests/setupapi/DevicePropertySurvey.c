/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the properties of present and absent devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <objbase.h>

#include <initguid.h>
#include <devpkey.h>

#define PROPERTY(Name, Type) { #Name, &DEVPKEY_Device_##Name, DEVPROP_TYPE_##Type }

static const struct
{
    PCSTR Name;
    const DEVPROPKEY *Key;
    DEVPROPTYPE Type;
} Properties[] =
{
    PROPERTY(DeviceDesc, STRING),
    PROPERTY(HardwareIds, STRING_LIST),
    PROPERTY(CompatibleIds, STRING_LIST),
    PROPERTY(Service, STRING),
    PROPERTY(Class, STRING),
    PROPERTY(ClassGuid, GUID),
    PROPERTY(Driver, STRING),
    PROPERTY(ConfigFlags, UINT32),
    PROPERTY(Manufacturer, STRING),
    PROPERTY(FriendlyName, STRING),
    PROPERTY(LocationInfo, STRING),
    PROPERTY(PDOName, STRING),
    PROPERTY(Capabilities, UINT32),
    PROPERTY(UINumber, UINT32),
    PROPERTY(UpperFilters, STRING_LIST),
    PROPERTY(LowerFilters, STRING_LIST),
    PROPERTY(BusTypeGuid, GUID),
    PROPERTY(LegacyBusType, UINT32),
    PROPERTY(BusNumber, UINT32),
    PROPERTY(EnumeratorName, STRING),
    PROPERTY(Security, SECURITY_DESCRIPTOR),
    PROPERTY(SecuritySDS, SECURITY_DESCRIPTOR_STRING),
    PROPERTY(DevType, UINT32),
    PROPERTY(Exclusive, BOOLEAN),
    PROPERTY(Characteristics, UINT32),
    PROPERTY(Address, UINT32),
    PROPERTY(UINumberDescFormat, STRING),
    PROPERTY(PowerData, BINARY),
    PROPERTY(RemovalPolicy, UINT32),
    PROPERTY(RemovalPolicyDefault, UINT32),
    PROPERTY(RemovalPolicyOverride, UINT32),
    PROPERTY(InstallState, UINT32),
    PROPERTY(LocationPaths, STRING_LIST),
    PROPERTY(BaseContainerId, GUID),
    { "NAME", &DEVPKEY_NAME, DEVPROP_TYPE_STRING },
    PROPERTY(InstanceId, STRING),
    PROPERTY(DevNodeStatus, UINT32),
    PROPERTY(ProblemCode, UINT32),
    PROPERTY(EjectionRelations, STRING_LIST),
    PROPERTY(RemovalRelations, STRING_LIST),
    PROPERTY(PowerRelations, STRING_LIST),
    PROPERTY(BusRelations, STRING_LIST),
    PROPERTY(Parent, STRING),
    PROPERTY(Children, STRING_LIST),
    PROPERTY(Siblings, STRING_LIST),
    PROPERTY(TransportRelations, STRING_LIST),
    PROPERTY(ProblemStatus, NTSTATUS),
    PROPERTY(Reported, BOOLEAN),
    PROPERTY(Legacy, BOOLEAN),
    PROPERTY(ContainerId, GUID),
    PROPERTY(InLocalMachineContainer, BOOLEAN),
    PROPERTY(Model, STRING),
    PROPERTY(ModelId, GUID),
    PROPERTY(FriendlyNameAttributes, UINT32),
    PROPERTY(ManufacturerAttributes, UINT32),
    PROPERTY(PresenceNotForDevice, BOOLEAN),
    PROPERTY(SignalStrength, INT32),
    PROPERTY(IsAssociateableByUserAction, BOOLEAN),
    PROPERTY(ShowInUninstallUI, BOOLEAN),
    PROPERTY(Numa_Proximity_Domain, UINT32),
    PROPERTY(DHP_Rebalance_Policy, UINT32),
    PROPERTY(Numa_Node, UINT32),
    PROPERTY(BusReportedDeviceDesc, STRING),
    PROPERTY(IsPresent, BOOLEAN),
    PROPERTY(HasProblem, BOOLEAN),
    PROPERTY(ConfigurationId, STRING),
    PROPERTY(ReportedDeviceIdsHash, UINT32),
    PROPERTY(PhysicalDeviceLocation, BINARY),
    PROPERTY(BiosDeviceName, STRING),
    PROPERTY(DriverProblemDesc, STRING),
    PROPERTY(DebuggerSafe, UINT32),
    PROPERTY(PostInstallInProgress, BOOLEAN),
    PROPERTY(Stack, STRING_LIST),
    PROPERTY(ExtendedConfigurationIds, STRING_LIST),
    PROPERTY(IsRebootRequired, BOOLEAN),
    PROPERTY(FirmwareDate, FILETIME),
    PROPERTY(FirmwareVersion, STRING),
    PROPERTY(FirmwareRevision, STRING),
    PROPERTY(DependencyProviders, STRING_LIST),
    PROPERTY(DependencyDependents, STRING_LIST),
    PROPERTY(SoftRestartSupported, BOOLEAN),
    PROPERTY(ExtendedAddress, UINT64),
    PROPERTY(SessionId, UINT32),
    PROPERTY(InstallDate, FILETIME),
    PROPERTY(FirstInstallDate, FILETIME),
    PROPERTY(LastArrivalDate, FILETIME),
    PROPERTY(LastRemovalDate, FILETIME),
    PROPERTY(DriverDate, FILETIME),
    PROPERTY(DriverVersion, STRING),
    PROPERTY(DriverDesc, STRING),
    PROPERTY(DriverInfPath, STRING),
    PROPERTY(DriverInfSection, STRING),
    PROPERTY(DriverInfSectionExt, STRING),
    PROPERTY(MatchingDeviceId, STRING),
    PROPERTY(DriverProvider, STRING),
    PROPERTY(DriverPropPageProvider, STRING),
    PROPERTY(DriverCoInstallers, STRING_LIST),
    PROPERTY(ResourcePickerTags, STRING),
    PROPERTY(ResourcePickerExceptions, STRING),
    PROPERTY(DriverRank, UINT32),
    PROPERTY(DriverLogoLevel, UINT32),
    PROPERTY(NoConnectSound, BOOLEAN),
    PROPERTY(GenericDriverInstalled, BOOLEAN),
    PROPERTY(AdditionalSoftwareRequested, BOOLEAN),
    PROPERTY(SafeRemovalRequired, BOOLEAN),
    PROPERTY(SafeRemovalRequiredOverride, BOOLEAN),
};

static void
CheckValue(DEVINST Node, const DEVPROPKEY *Key, DEVPROPTYPE Type, const WCHAR *Buffer, ULONG Size)
{
    static const GUID Machine = { 0, 0, 0, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff } };
    DEVPROP_BOOLEAN Flag;
    DEVPROPTYPE OtherType;
    ULONG Status, Problem, Bytes;
    GUID Container;

    if (Key == &DEVPKEY_Device_Stack)
    {
        ok(Size >= 2 * sizeof(WCHAR) && !(Size % sizeof(WCHAR)) &&
           !Buffer[Size / sizeof(WCHAR) - 1] && !Buffer[Size / sizeof(WCHAR) - 2],
           "node %lu malformed stack length %lu\n", Node, Size);
    }
    else if (Type == DEVPROP_TYPE_FILETIME)
    {
        ok(Size == sizeof(FILETIME), "node %lu timestamp length %lu\n", Node, Size);
    }
    else if (Type == DEVPROP_TYPE_UINT32 || Type == DEVPROP_TYPE_NTSTATUS)
    {
        ok(Size == sizeof(ULONG), "node %lu integer length %lu\n", Node, Size);
    }
    else if (Key == &DEVPKEY_Device_ConfigurationId)
    {
        ok(Size >= sizeof(WCHAR) && !(Size % sizeof(WCHAR)) && !Buffer[Size / sizeof(WCHAR) - 1] &&
           (!*Buffer || (wcschr(Buffer, L':') && wcschr(Buffer, L','))), "node %lu invalid configuration ID\n", Node);
    }
    else if (Type == DEVPROP_TYPE_BOOLEAN)
    {
        Flag = *(const DEVPROP_BOOLEAN *)Buffer;
        ok(Size == sizeof(Flag) && (Flag == DEVPROP_TRUE || Flag == DEVPROP_FALSE), "node %lu boolean %d size %lu\n", Node, Flag, Size);
        if (Key == &DEVPKEY_Device_IsPresent || Key == &DEVPKEY_Device_Reported)
            ok(Flag == DEVPROP_TRUE, "node %lu expected true\n", Node);
        if (Key == &DEVPKEY_Device_HasProblem || Key == &DEVPKEY_Device_IsRebootRequired)
        {
            ULONG Bit = Key == &DEVPKEY_Device_HasProblem ? DN_HAS_PROBLEM : DN_NEED_RESTART;
            CONFIGRET Cr = CM_Get_DevNode_Status(&Status, &Problem, Node, 0);

            ok(Cr == CR_SUCCESS && !!Flag == !!(Status & Bit), "node %lu status bit %lx mismatch, cr %lu\n", Node, Bit, Cr);
        }
        if (Key == &DEVPKEY_Device_InLocalMachineContainer)
        {
            Bytes = sizeof(Container);
            ok(CM_Get_DevNode_PropertyW(Node, &DEVPKEY_Device_ContainerId, &OtherType, (BYTE *)&Container, &Bytes, 0) == CR_SUCCESS &&
               OtherType == DEVPROP_TYPE_GUID && Bytes == sizeof(Container) && !!Flag == !!IsEqualGUID(&Container, &Machine),
               "node %lu container mismatch\n", Node);
        }
    }
}

static void
CheckBuffer(DEVINST Node, ULONG Index, BYTE *Buffer, ULONG Size)
{
    const DEVPROPKEY *Key = Properties[Index].Key;
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    ULONG Bytes = 0;
    CONFIGRET Cr;

    Cr = CM_Get_DevNode_PropertyW(Node, Key, &Type, NULL, &Bytes, 0);
    ok(Cr == CR_BUFFER_SMALL && Type == Properties[Index].Type && Bytes == Size,
       "%s probe %lu type %lx size %lu/%lu\n", Properties[Index].Name, Cr, Type, Bytes, Size);
    if (!Size)
        return;

    Bytes = Size - 1;
    Type = DEVPROP_TYPE_EMPTY;
    Cr = CM_Get_DevNode_PropertyW(Node, Key, &Type, Buffer, &Bytes, 0);
    ok(Cr == CR_BUFFER_SMALL && Type == Properties[Index].Type && Bytes == Size,
       "%s short %lu type %lx size %lu/%lu\n", Properties[Index].Name, Cr, Type, Bytes, Size);
}

START_TEST(DevicePropertySurvey)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    DWORD Index;
    ULONG i, Size, Hits;
    DEVPROPTYPE Type;
    CONFIGRET Cr;
    static WCHAR Buffer[32768];

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs failed %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    for (i = 0; i < ARRAYSIZE(Properties); ++i)
    {
        const DEVPROPKEY *Key = Properties[i].Key;
        BOOL Required = Key == &DEVPKEY_Device_Stack || Key == &DEVPKEY_Device_IsPresent ||
                        Key == &DEVPKEY_Device_HasProblem || Key == &DEVPKEY_Device_IsRebootRequired ||
                        Key == &DEVPKEY_Device_DevNodeStatus;

        Hits = 0;
        for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); ++Index)
        {
            Size = sizeof(Buffer);
            Type = DEVPROP_TYPE_EMPTY;
            Cr = CM_Get_DevNode_PropertyW(Data.DevInst, Key, &Type, (BYTE *)Buffer, &Size, 0);
            if (Cr != CR_SUCCESS)
                continue;
            ok(Type == Properties[i].Type && Size <= sizeof(Buffer), "%s device %lu type %lx size %lu\n",
               Properties[i].Name, Index, Type, Size);
            if (Size > sizeof(Buffer) || Type != Properties[i].Type)
                continue;
            CheckValue(Data.DevInst, Key, Type, Buffer, Size);
            if (!Hits && (Required || Key == &DEVPKEY_Device_Numa_Node || Key == &DEVPKEY_Device_ProblemStatus ||
                          Key == &DEVPKEY_Device_ConfigurationId || Key == &DEVPKEY_Device_InLocalMachineContainer ||
                          Key == &DEVPKEY_Device_Reported || Key == &DEVPKEY_Device_DriverRank || Type == DEVPROP_TYPE_FILETIME))
                CheckBuffer(Data.DevInst, i, (BYTE *)Buffer, Size);
            ++Hits;
        }
        ok(GetLastError() == ERROR_NO_MORE_ITEMS, "Enumeration failed %lu\n", GetLastError());
        if (Required)
            ok(Hits && Hits == Index, "%s available on %lu/%lu\n", Properties[i].Name, Hits, Index);
        if (Key == &DEVPKEY_Device_InLocalMachineContainer || Key == &DEVPKEY_Device_DriverRank ||
            Key == &DEVPKEY_Device_InstallDate || Key == &DEVPKEY_Device_FirstInstallDate ||
            Key == &DEVPKEY_Device_ConfigurationId || Key == &DEVPKEY_Device_LastArrivalDate ||
            Key == &DEVPKEY_Device_Reported)
            ok(Hits != 0, "%s unavailable\n", Properties[i].Name);
    }
    SetupDiDestroyDeviceInfoList(Set);
}

WINBASEAPI BOOL WINAPI GetNumaHighestNodeNumber(_Out_ PULONG HighestNodeNumber);

START_TEST(DeviceNumaProperty)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    DEVINST Root;
    DEVPROPTYPE Type;
    DWORD Index;
    ULONG Highest, Node = 0, Size;
    CONFIGRET Cr;
    HDEVINFO Set;

    if (!GetNumaHighestNodeNumber(&Highest))
    {
        ok(0, "GetNumaHighestNodeNumber failed %lu\n", GetLastError());
        return;
    }
    Cr = CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL);
    ok(Cr == CR_SUCCESS, "Locate root returned %lu\n", Cr);
    if (Cr != CR_SUCCESS)
        return;

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs failed %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); ++Index)
    {
        Size = sizeof(Node);
        Cr = CM_Get_DevNode_PropertyW(Data.DevInst, &DEVPKEY_Device_Numa_Node, &Type, (BYTE *)&Node, &Size, 0);
        if (Data.DevInst == Root)
            ok(Cr == CR_NO_SUCH_VALUE, "device %lu unexpected NUMA property, cr %lu\n", Index, Cr);
        else if (Cr != CR_NO_SUCH_VALUE)
            ok(Cr == CR_SUCCESS && Type == DEVPROP_TYPE_UINT32 && Size == sizeof(Node) && Node <= Highest,
               "device %lu cr %lu type %lx size %lu NUMA node %lu of %lu\n", Index, Cr, Type, Size, Node, Highest);
    }
    ok(Index && GetLastError() == ERROR_NO_MORE_ITEMS, "Enumeration failed %lu\n", GetLastError());
    SetupDiDestroyDeviceInfoList(Set);
}

struct AbsentDevice
{
    HANDLE Event;
    HRESULT Result;
    WCHAR Id[MAX_DEVICE_ID_LEN];
};

static void CALLBACK
DeviceCreated(HSWDEVICE Device, HRESULT Result, PVOID Context, PCWSTR Id)
{
    struct AbsentDevice *Data = Context;

    Data->Result = Result;
    if (Id)
        lstrcpynW(Data->Id, Id, ARRAYSIZE(Data->Id));
    SetEvent(Data->Event);
}

static DWORD CALLBACK
DeviceRemoved(HCMNOTIFICATION Notify, PVOID Context, CM_NOTIFY_ACTION Action, PCM_NOTIFY_EVENT_DATA Data, DWORD Size)
{
    if (Action == CM_NOTIFY_ACTION_DEVICEINSTANCEREMOVED)
        SetEvent(Context);
    return ERROR_SUCCESS;
}

static void
CheckAbsentProperties(DEVINST Node)
{
    DEVPROPTYPE Type;
    CONFIGRET Cr;
    ULONG i, Size;
    BYTE Buffer[256];

    for (i = 0; i < ARRAYSIZE(Properties); ++i)
    {
        const DEVPROPKEY *Key = Properties[i].Key;
        BOOL Boolean = Key == &DEVPKEY_Device_IsPresent || Key == &DEVPKEY_Device_HasProblem ||
                       Key == &DEVPKEY_Device_IsRebootRequired || Key == &DEVPKEY_Device_InLocalMachineContainer;

        if (!Boolean && Key != &DEVPKEY_Device_DevNodeStatus && Key != &DEVPKEY_Device_ProblemCode &&
            Key != &DEVPKEY_Device_ProblemStatus && Key != &DEVPKEY_Device_Reported && Key != &DEVPKEY_Device_Stack)
            continue;

        Type = DEVPROP_TYPE_EMPTY;
        Size = sizeof(Buffer);
        Buffer[0] = 0xcc;
        Cr = CM_Get_DevNode_PropertyW(Node, Key, &Type, Buffer, &Size, 0);
        if (Boolean)
        {
            DEVPROP_BOOLEAN Expected = Key == &DEVPKEY_Device_InLocalMachineContainer ? DEVPROP_TRUE : DEVPROP_FALSE;

            ok(Cr == CR_SUCCESS && Type == DEVPROP_TYPE_BOOLEAN && Size == sizeof(Expected) && (DEVPROP_BOOLEAN)Buffer[0] == Expected,
               "%s cr %lu type %lx size %lu value %02x\n", Properties[i].Name, Cr, Type, Size, Buffer[0]);
            CheckBuffer(Node, i, Buffer, sizeof(Expected));
        }
        else
        {
            ok(Cr == CR_NO_SUCH_VALUE && !Size && Buffer[0] == 0xcc,
               "%s cr %lu size %lu value %02x\n", Properties[i].Name, Cr, Size, Buffer[0]);
        }
    }
}

START_TEST(AbsentDeviceProperty)
{
    struct AbsentDevice Data = {0};
    CM_NOTIFY_FILTER Filter = { sizeof(Filter) };
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    HCMNOTIFICATION Notify = NULL;
    HSWDEVICE Device;
    DEVINST Node;
    CONFIGRET Cr;
    WCHAR Instance[40];
    GUID Guid;
    HRESULT Hr;

    if (FAILED(CoCreateGuid(&Guid)) || !StringFromGUID2(&Guid, Instance, ARRAYSIZE(Instance)))
    {
        ok(0, "Generating instance ID failed\n");
        return;
    }
    Data.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Data.Event != NULL, "Creating event failed %lu\n", GetLastError());
    if (!Data.Event)
        return;

    Info.pszInstanceId = Instance;
    Info.pszzHardwareIds = L"LNTABSENTPROPERTY\0";
    Info.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesNoDisplayInUI;
    Hr = SwDeviceCreate(L"LNTABSENTPROPERTY", L"HTREE\\ROOT\\0", &Info, 0, NULL, DeviceCreated, &Data, &Device);
    ok(SUCCEEDED(Hr), "SwDeviceCreate returned %lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        WaitForSingleObject(Data.Event, INFINITE);
        ok(SUCCEEDED(Data.Result) && Data.Id[0], "Creating device returned %lx\n", Data.Result);
        if (SUCCEEDED(Data.Result) && Data.Id[0])
        {
            Filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINSTANCE;
            wcscpy(Filter.u.DeviceInstance.InstanceId, Data.Id);
            Cr = CM_Register_Notification(&Filter, Data.Event, DeviceRemoved, &Notify);
            ok(Cr == CR_SUCCESS || Cr == CR_CALL_NOT_IMPLEMENTED, "Registering notification returned %lu\n", Cr);
            SwDeviceClose(Device);
            if (Cr == CR_SUCCESS)
            {
                WaitForSingleObject(Data.Event, INFINITE);
                Cr = CM_Unregister_Notification(Notify);
                ok(Cr == CR_SUCCESS, "Unregistering notification returned %lu\n", Cr);
            }

            Cr = CM_Locate_DevNodeW(&Node, Data.Id, CM_LOCATE_DEVNODE_NORMAL);
            ok(Cr == CR_NO_SUCH_DEVNODE, "Normal locate returned %lu\n", Cr);
            Cr = CM_Locate_DevNodeW(&Node, Data.Id, CM_LOCATE_DEVNODE_PHANTOM);
            ok(Cr == CR_SUCCESS, "Phantom locate returned %lu\n", Cr);
            if (Cr == CR_SUCCESS)
            {
                CheckAbsentProperties(Node);
                Cr = CM_Uninstall_DevNode(Node, 0);
                ok(Cr == CR_SUCCESS, "Uninstall phantom returned %lu\n", Cr);
            }
        }
        else
            SwDeviceClose(Device);
    }
    CloseHandle(Data.Event);
}
