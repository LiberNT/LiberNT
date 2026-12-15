/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the ports and properties of Win32_SerialPort
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <setupapi.h>
#include <cfgmgr32.h>

static const GUID PortsClass = { 0x4d36e978, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

static const struct
{
    const WCHAR *Name;
    BOOL Settable;
    DWORD Flag;
} Capabilities[] =
{
    { L"SettableBaudRate", TRUE, SP_BAUD },
    { L"SettableDataBits", TRUE, SP_DATABITS },
    { L"SettableFlowControl", TRUE, SP_HANDSHAKING },
    { L"SettableParity", TRUE, SP_PARITY },
    { L"SettableParityCheck", TRUE, SP_PARITY_CHECK },
    { L"SettableRLSD", TRUE, SP_RLSD },
    { L"SettableStopBits", TRUE, SP_STOPBITS },
    { L"Supports16BitMode", FALSE, PCF_16BITMODE },
    { L"SupportsDTRDSR", FALSE, PCF_DTRDSR },
    { L"SupportsElapsedTimeouts", FALSE, PCF_TOTALTIMEOUTS },
    { L"SupportsIntTimeouts", FALSE, PCF_INTTIMEOUTS },
    { L"SupportsParityCheck", FALSE, PCF_PARITY_CHECK },
    { L"SupportsRLSD", FALSE, PCF_RLSD },
    { L"SupportsRTSCTS", FALSE, PCF_RTSCTS },
    { L"SupportsSpecialCharacters", FALSE, PCF_SPECIALCHARS },
    { L"SupportsXOnXOff", FALSE, PCF_XONXOFF },
    { L"SupportsXOnXOffSet", FALSE, PCF_SETXCHAR },
};

static
void
CheckBoolean(IWbemClassObject *Object, const WCHAR *Name, BOOL Expected)
{
    VARIANT Value;
    CIMTYPE Type = 0;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, &Type, NULL);
    ok(hr == S_OK && Type == CIM_BOOLEAN, "%ls: 0x%08lx, type %ld\n", Name, hr, Type);
    ok(V_VT(&Value) == VT_BOOL && !V_BOOL(&Value) == !Expected, "%ls: variant type %u, value %d, expected %d\n", Name,
       V_VT(&Value), V_BOOL(&Value), Expected);
    VariantClear(&Value);
}

static
void
CheckNumber(IWbemClassObject *Object, const WCHAR *Name, CIMTYPE ExpectedType, ULONG Expected)
{
    VARIANT Value;
    CIMTYPE Type = 0;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, &Type, NULL);
    ok(hr == S_OK && Type == ExpectedType, "%ls: 0x%08lx, type %ld\n", Name, hr, Type);
    ok(V_VT(&Value) == VT_I4 && (ULONG)V_I4(&Value) == Expected, "%ls: variant type %u, value %ld, expected %lu\n", Name,
       V_VT(&Value), V_I4(&Value), Expected);
    VariantClear(&Value);
}

static
void
CheckPort(IWbemClassObject *Object, HDEVINFO Devices, SP_DEVINFO_DATA *Device, const COMMPROP *Properties)
{
    static const struct { const WCHAR *Name; CIMTYPE Type; } Empty[] =
    {
        { L"Capabilities", CIM_UINT16 | CIM_FLAG_ARRAY }, { L"CapabilityDescriptions", CIM_STRING | CIM_FLAG_ARRAY },
        { L"ErrorCleared", CIM_BOOLEAN }, { L"ErrorDescription", CIM_STRING }, { L"InstallDate", CIM_DATETIME },
        { L"LastErrorCode", CIM_UINT32 }, { L"MaxNumberControlled", CIM_UINT32 }, { L"ProtocolSupported", CIM_UINT16 },
        { L"TimeOfLastReset", CIM_DATETIME },
    };
    WCHAR Text[256], InstanceId[MAX_DEVICE_ID_LEN], Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Size = ARRAYSIZE(Computer);
    ULONG Status, Problem = 0, Index;
    LONG First = 0, Last = -1, Element = 0;
    VARIANT Value;
    HRESULT hr;

    CM_Get_DevNode_Status(&Status, &Problem, Device->DevInst, 0);
    GetComputerNameW(Computer, &Size);
    SetupDiGetDeviceInstanceIdW(Devices, Device, InstanceId, ARRAYSIZE(InstanceId), NULL);
    if (!SetupDiGetDeviceRegistryPropertyW(Devices, Device, SPDRP_DEVICEDESC, NULL, (BYTE *)Text, sizeof(Text), NULL))
        Text[0] = 0;
    WmiCheckString(Object, L"Description", Text);
    SetupDiGetDeviceRegistryPropertyW(Devices, Device, SPDRP_FRIENDLYNAME, NULL, (BYTE *)Text, sizeof(Text), NULL);
    WmiCheckString(Object, L"Name", Text);
    WmiCheckString(Object, L"Caption", Text);
    WmiCheckString(Object, L"PNPDeviceID", InstanceId);
    WmiCheckString(Object, L"CreationClassName", L"Win32_SerialPort");
    WmiCheckString(Object, L"SystemCreationClassName", L"Win32_ComputerSystem");
    WmiCheckString(Object, L"SystemName", Computer);
    if (!Problem)
        WmiCheckString(Object, L"Status", L"OK");
    CheckNumber(Object, L"Availability", CIM_UINT16, 2);
    CheckNumber(Object, L"StatusInfo", CIM_UINT16, 3);
    CheckNumber(Object, L"ConfigManagerErrorCode", CIM_UINT32, Problem);
    CheckBoolean(Object, L"ConfigManagerUserConfig", FALSE);
    CheckBoolean(Object, L"OSAutoDiscovered", TRUE);
    CheckBoolean(Object, L"PowerManagementSupported", FALSE);
    for (Index = 0; Index < ARRAYSIZE(Empty); Index++)
        WmiCheckEmpty(Object, Empty[Index].Name, Empty[Index].Type);

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, L"PowerManagementCapabilities", 0, &Value, NULL, NULL);
    ok(hr == S_OK && V_VT(&Value) == (VT_ARRAY | VT_I4), "PowerManagementCapabilities: 0x%08lx, variant type 0x%x\n", hr,
       V_VT(&Value));
    if (V_VT(&Value) == (VT_ARRAY | VT_I4))
    {
        SafeArrayGetLBound(V_ARRAY(&Value), 1, &First);
        SafeArrayGetUBound(V_ARRAY(&Value), 1, &Last);
        SafeArrayGetElement(V_ARRAY(&Value), &First, &Element);
        ok(Last == First && Element == 1, "PowerManagementCapabilities: %ld elements, the first is %ld\n",
           Last - First + 1, Element);
    }
    VariantClear(&Value);

    if (!Properties)
    {
        WmiCheckEmpty(Object, L"Binary", CIM_BOOLEAN);
        WmiCheckEmpty(Object, L"MaxBaudRate", CIM_UINT32);
        WmiCheckEmpty(Object, L"MaximumInputBufferSize", CIM_UINT32);
        WmiCheckEmpty(Object, L"MaximumOutputBufferSize", CIM_UINT32);
        WmiCheckEmpty(Object, L"ProviderType", CIM_STRING);
        for (Index = 0; Index < ARRAYSIZE(Capabilities); Index++)
            WmiCheckEmpty(Object, Capabilities[Index].Name, CIM_BOOLEAN);
        return;
    }
    CheckBoolean(Object, L"Binary", TRUE);
    CheckNumber(Object, L"MaximumInputBufferSize", CIM_UINT32, Properties->dwMaxRxQueue);
    CheckNumber(Object, L"MaximumOutputBufferSize", CIM_UINT32, Properties->dwMaxTxQueue);
    if (Properties->dwProvSubType == PST_RS232)
        WmiCheckString(Object, L"ProviderType", L"RS232 Serial Port");
    if ((Properties->dwMaxBaud == BAUD_USER ? Properties->dwSettableBaud : Properties->dwMaxBaud) & BAUD_115200)
        CheckNumber(Object, L"MaxBaudRate", CIM_UINT32, 115200);
    for (Index = 0; Index < ARRAYSIZE(Capabilities); Index++)
    {
        CheckBoolean(Object, Capabilities[Index].Name,
                     ((Capabilities[Index].Settable ? Properties->dwSettableParams : Properties->dwProvCapabilities) &
                      Capabilities[Index].Flag) != 0);
    }
}

START_TEST(SerialPort)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    IWbemServices *Services;
    IWbemClassObject *Object;
    LONG Count = -1, Ports = 0;
    WCHAR Port[16], Path[64];
    COMMPROP Properties;
    HDEVINFO Devices;
    HANDLE File;
    ULONG Index;
    DWORD Size;
    HRESULT hr;
    BOOL Asked;
    HKEY Key;

    hr = WmiInitialize();
    ok(hr == S_OK, "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "Connecting to ROOT\\CIMV2 returned 0x%08lx\n", hr);
    if (!Services)
        return;

    Devices = SetupDiGetClassDevsW(&PortsClass, NULL, NULL, DIGCF_PRESENT);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, &Device); Index++)
    {
        Key = SetupDiOpenDevRegKey(Devices, &Device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
        if (Key == INVALID_HANDLE_VALUE)
            continue;
        memset(Port, 0, sizeof(Port));
        Size = sizeof(Port) - sizeof(WCHAR);
        RegQueryValueExW(Key, L"PortName", NULL, NULL, (BYTE *)Port, &Size);
        RegCloseKey(Key);
        if (_wcsnicmp(Port, L"COM", 3))
            continue;
        Ports++;

        memset(&Properties, 0, sizeof(Properties));
        Properties.wPacketLength = sizeof(Properties);
        swprintf(Path, ARRAYSIZE(Path), L"\\\\.\\%ls", Port);
        File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        Asked = File != INVALID_HANDLE_VALUE && GetCommProperties(File, &Properties);
        trace("%ls: error %lu, properties %d\n", Port, File == INVALID_HANDLE_VALUE ? GetLastError() : 0, Asked);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);

        swprintf(Path, ARRAYSIZE(Path), L"Win32_SerialPort.DeviceID=\"%ls\"", Port);
        hr = WmiGetObject(Services, Path, &Object);
        ok(hr == S_OK, "GetObject(%ls) returned 0x%08lx\n", Path, hr);
        if (SUCCEEDED(hr))
        {
            WmiCheckString(Object, L"DeviceID", Port);
            CheckPort(Object, Devices, &Device, Asked ? &Properties : NULL);
            IWbemClassObject_Release(Object);
        }
    }
    SetupDiDestroyDeviceInfoList(Devices);

    hr = WmiEnumInstances(Services, L"Win32_SerialPort", 0, &Count);
    ok(hr == S_OK || hr == WBEM_S_FALSE, "Enumerating Win32_SerialPort returned 0x%08lx\n", hr);
    ok(Count == Ports, "%ld instances, expected %ld\n", Count, Ports);
    if (!Ports)
        skip("no serial port\n");

    hr = WmiGetObject(Services, L"Win32_SerialPort.DeviceID=\"COM255\"", &Object);
    ok(hr == WBEM_E_NOT_FOUND, "GetObject(COM255) returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
        IWbemClassObject_Release(Object);

    IWbemServices_Release(Services);
    CoUninitialize();
}
