/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the devices and properties of Win32_USBHub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <setupapi.h>
#include <cfgmgr32.h>

static const GUID UsbClass = { 0x36fc9e60, 0xc465, 0x11cf, { 0x80, 0x56, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };

static
BOOL
IsUsbDevNode(DEVINST Device)
{
    WCHAR Text[64];
    ULONG Size = sizeof(Text);
    GUID Class;

    return CM_Get_DevNode_Registry_PropertyW(Device, CM_DRP_CLASSGUID, NULL, Text, &Size, 0) == CR_SUCCESS &&
           SUCCEEDED(CLSIDFromString(Text, &Class)) && IsEqualGUID(&Class, &UsbClass);
}

static
void
GetDeviceText(HDEVINFO Devices, SP_DEVINFO_DATA *Device, DWORD Property, WCHAR *Text, DWORD Count)
{
    if (!SetupDiGetDeviceRegistryPropertyW(Devices, Device, Property, NULL, (BYTE *)Text, Count * sizeof(WCHAR), NULL))
        Text[0] = 0;
}

static
void
CheckHub(IWbemClassObject *Object, HDEVINFO Devices, SP_DEVINFO_DATA *Device, const WCHAR *InstanceId)
{
    static const struct { const WCHAR *Name; CIMTYPE Type; } Empty[] =
    {
        { L"Availability", CIM_UINT16 }, { L"ClassCode", CIM_UINT8 },
        { L"CurrentAlternateSettings", CIM_UINT8 | CIM_FLAG_ARRAY }, { L"CurrentConfigValue", CIM_UINT8 },
        { L"ErrorCleared", CIM_BOOLEAN }, { L"ErrorDescription", CIM_STRING }, { L"GangSwitched", CIM_BOOLEAN },
        { L"InstallDate", CIM_DATETIME }, { L"LastErrorCode", CIM_UINT32 }, { L"NumberOfConfigs", CIM_UINT8 },
        { L"NumberOfPorts", CIM_UINT8 }, { L"PowerManagementCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY },
        { L"PowerManagementSupported", CIM_BOOLEAN }, { L"ProtocolCode", CIM_UINT8 }, { L"StatusInfo", CIM_UINT16 },
        { L"SubclassCode", CIM_UINT8 }, { L"USBVersion", CIM_UINT16 },
    };
    WCHAR Description[256], FriendlyName[256], Computer[MAX_COMPUTERNAME_LENGTH + 1];
    ULONG Status, Problem = 0, Index;
    DWORD Size = ARRAYSIZE(Computer);
    VARIANT Value;
    CIMTYPE Type;
    HRESULT hr;

    GetDeviceText(Devices, Device, SPDRP_DEVICEDESC, Description, ARRAYSIZE(Description));
    GetDeviceText(Devices, Device, SPDRP_FRIENDLYNAME, FriendlyName, ARRAYSIZE(FriendlyName));
    CM_Get_DevNode_Status(&Status, &Problem, Device->DevInst, 0);
    GetComputerNameW(Computer, &Size);

    WmiCheckString(Object, L"PNPDeviceID", InstanceId);
    WmiCheckString(Object, L"Description", Description);
    WmiCheckString(Object, L"Name", FriendlyName[0] ? FriendlyName : Description);
    WmiCheckString(Object, L"Caption", FriendlyName[0] ? FriendlyName : Description);
    WmiCheckString(Object, L"CreationClassName", L"Win32_USBHub");
    WmiCheckString(Object, L"SystemCreationClassName", L"Win32_ComputerSystem");
    WmiCheckString(Object, L"SystemName", Computer);
    if (!Problem)
        WmiCheckString(Object, L"Status", L"OK");

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, L"ConfigManagerErrorCode", 0, &Value, &Type, NULL);
    ok(hr == S_OK && Type == CIM_UINT32, "ConfigManagerErrorCode: 0x%08lx, type %ld\n", hr, Type);
    ok(V_VT(&Value) == VT_I4 && (ULONG)V_I4(&Value) == Problem, "ConfigManagerErrorCode: %u, %ld\n", V_VT(&Value),
       V_I4(&Value));
    VariantClear(&Value);
    hr = IWbemClassObject_Get(Object, L"ConfigManagerUserConfig", 0, &Value, &Type, NULL);
    ok(hr == S_OK && Type == CIM_BOOLEAN, "ConfigManagerUserConfig: 0x%08lx, type %ld\n", hr, Type);
    ok(V_VT(&Value) == VT_BOOL && V_BOOL(&Value) == VARIANT_FALSE, "ConfigManagerUserConfig: %u, %d\n", V_VT(&Value),
       V_BOOL(&Value));
    VariantClear(&Value);

    for (Index = 0; Index < ARRAYSIZE(Empty); Index++)
        WmiCheckEmpty(Object, Empty[Index].Name, Empty[Index].Type);
}

START_TEST(USBHub)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR InstanceId[MAX_DEVICE_ID_LEN], Path[MAX_DEVICE_ID_LEN * 2 + 32];
    IWbemServices *Services;
    IWbemClassObject *Object;
    LONG Count = -1, Hubs = 0;
    HDEVINFO Devices;
    DEVINST Parent;
    ULONG Index, In, Out;
    HRESULT hr;

    hr = WmiInitialize();
    ok(hr == S_OK, "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "Connecting to ROOT\\CIMV2 returned 0x%08lx\n", hr);
    if (!Services)
        return;

    Devices = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, &Device); Index++)
    {
        if (!IsUsbDevNode(Device.DevInst) || CM_Get_Parent(&Parent, Device.DevInst, 0) != CR_SUCCESS)
            continue;
        if (!SetupDiGetDeviceInstanceIdW(Devices, &Device, InstanceId, ARRAYSIZE(InstanceId), NULL))
            continue;
        wcscpy(Path, L"Win32_USBHub.DeviceID=\"");
        for (In = 0, Out = wcslen(Path); InstanceId[In]; In++)
        {
            if (InstanceId[In] == L'\\')
                Path[Out++] = L'\\';
            Path[Out++] = InstanceId[In];
        }
        wcscpy(&Path[Out], L"\"");
        Object = NULL;
        hr = WmiGetObject(Services, Path, &Object);
        if (!IsUsbDevNode(Parent))
        {
            ok(hr == WBEM_E_NOT_FOUND, "The host controller %ls returned 0x%08lx\n", InstanceId, hr);
        }
        else
        {
            Hubs++;
            ok(hr == S_OK, "GetObject(%ls) returned 0x%08lx\n", Path, hr);
            if (SUCCEEDED(hr))
                CheckHub(Object, Devices, &Device, InstanceId);
        }
        if (SUCCEEDED(hr) && Object)
            IWbemClassObject_Release(Object);
    }
    SetupDiDestroyDeviceInfoList(Devices);

    hr = WmiEnumInstances(Services, L"Win32_USBHub", 0, &Count);
    ok(hr == S_OK || hr == WBEM_S_FALSE, "Enumerating Win32_USBHub returned 0x%08lx\n", hr);
    ok(Count == Hubs, "%ld instances, expected %ld\n", Count, Hubs);
    if (!Hubs)
        skip("no USB hub\n");

    Count = -1;
    hr = WmiQuery(Services, L"SELECT DeviceID FROM Win32_USBHub WHERE DeviceID LIKE 'USB%VID_FFFF%PID_FFFF%'", &Count);
    ok(hr == S_OK || hr == WBEM_S_FALSE, "The query returned 0x%08lx\n", hr);
    ok(Count == 0, "The query found %ld devices\n", Count);

    IWbemServices_Release(Services);
    CoUninitialize();
}
