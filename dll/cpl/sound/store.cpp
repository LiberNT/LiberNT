/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings of a device as Windows 11 stores them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

#define ENDPOINTS_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\"
#define STORED_STATE_DISABLED 0x10000000
#define NO_EFFECTS_VALUE L"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5"

HRESULT
WriteProperty(
    _In_ IMMDevice *Device,
    _In_ const PROPERTYKEY &Key,
    _In_ const PROPVARIANT &Value)
{
    Reference<IPropertyStore> Store;
    HRESULT Result = Device->OpenPropertyStore(STGM_READWRITE, Store.Receive());

    if (SUCCEEDED(Result))
        Result = Store->SetValue(Key, Value);
    return SUCCEEDED(Result) ? Store->Commit() : Result;
}

HRESULT
WriteText(
    _In_ IMMDevice *Device,
    _In_ const PROPERTYKEY &Key,
    _In_ LPCWSTR Text)
{
    PROPVARIANT Value;

    PropVariantInit(&Value);
    Value.vt = VT_LPWSTR;
    Value.pwszVal = const_cast<LPWSTR>(Text);
    return WriteProperty(Device, Key, Value);
}

HRESULT
WriteNumber(
    _In_ IMMDevice *Device,
    _In_ const PROPERTYKEY &Key,
    _In_ ULONG Number)
{
    PROPVARIANT Value;

    PropVariantInit(&Value);
    Value.vt = VT_UI4;
    Value.ulVal = Number;
    return WriteProperty(Device, Key, Value);
}

HRESULT
WriteBool(
    _In_ IMMDevice *Device,
    _In_ const PROPERTYKEY &Key,
    _In_ BOOL Set)
{
    PROPVARIANT Value;

    PropVariantInit(&Value);
    Value.vt = VT_BOOL;
    Value.boolVal = Set ? VARIANT_TRUE : VARIANT_FALSE;
    return WriteProperty(Device, Key, Value);
}

ULONG
ReadNumber(
    _In_ IPropertyStore *Store,
    _In_ const PROPERTYKEY &Key,
    _In_ ULONG Default)
{
    PROPVARIANT Value;

    PropVariantInit(&Value);
    if (Store != NULL && SUCCEEDED(Store->GetValue(Key, &Value)))
    {
        if (Value.vt == VT_UI4 || Value.vt == VT_I4)
            Default = Value.ulVal;
        else if (Value.vt == VT_BOOL)
            Default = Value.boolVal != VARIANT_FALSE;
    }
    PropVariantClear(&Value);
    return Default;
}

static
LONG
OpenDeviceKey(
    _In_ LPCWSTR Id,
    _In_ EDataFlow Flow,
    _In_ LPCWSTR Subkey,
    _In_ REGSAM Access,
    _Out_ HKEY *Key)
{
    const LPCWSTR Guid = wcsrchr(Id, L'{');
    const std::wstring Path = std::wstring(ENDPOINTS_KEY) + (Flow == eRender ? L"Render\\" : L"Capture\\") + (Guid != NULL ? Guid : L"") + Subkey;

    if (Guid == NULL)
        return ERROR_INVALID_PARAMETER;
    if (Access == KEY_QUERY_VALUE)
        return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path.c_str(), 0, Access | KEY_WOW64_64KEY, Key);
    return RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path.c_str(), 0, NULL, 0, Access | KEY_WOW64_64KEY, NULL, Key, NULL);
}

HRESULT
EnableDevice(
    _In_ LPCWSTR Id,
    _In_ EDataFlow Flow,
    _In_ BOOL Enable)
{
    DWORD State = 0, Size = sizeof(State);
    LONG Error;
    HKEY Key;

    Error = OpenDeviceKey(Id, Flow, L"", KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Error);
    RegQueryValueExW(Key, L"DeviceState", NULL, NULL, reinterpret_cast<BYTE *>(&State), &Size);
    State &= ~(STORED_STATE_DISABLED | DEVICE_STATE_DISABLED);
    if (State == 0)
        State = DEVICE_STATE_ACTIVE;
    if (!Enable)
        State |= STORED_STATE_DISABLED;
    Error = RegSetValueExW(Key, L"DeviceState", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&State), sizeof(State));
    RegCloseKey(Key);
    return HRESULT_FROM_WIN32(Error);
}

/* The property store of the device keeps this property in another key, which the audio engine does not read */
BOOL
AreEffectsOff(
    _In_ LPCWSTR Id,
    _In_ EDataFlow Flow)
{
    DWORD Off = 0, Size = sizeof(Off);
    HKEY Key;

    if (OpenDeviceKey(Id, Flow, L"\\FxProperties", KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    if (RegGetValueW(Key, NULL, NO_EFFECTS_VALUE, RRF_RT_REG_DWORD, NULL, &Off, &Size) != ERROR_SUCCESS)
        Off = 0;
    RegCloseKey(Key);
    return Off != 0;
}

HRESULT
SetEffectsOff(
    _In_ LPCWSTR Id,
    _In_ EDataFlow Flow,
    _In_ BOOL Off)
{
    const DWORD Value = Off ? 1 : 0;
    LONG Error;
    HKEY Key;

    Error = OpenDeviceKey(Id, Flow, L"\\FxProperties", KEY_SET_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Error);
    Error = RegSetValueExW(Key, NO_EFFECTS_VALUE, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&Value), sizeof(Value));
    RegCloseKey(Key);
    return HRESULT_FROM_WIN32(Error);
}

void
ReportFailure(
    _In_ HWND Dialog,
    _In_ HRESULT Result)
{
    LPWSTR Text = NULL;

    if (SUCCEEDED(Result))
        return;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, static_cast<DWORD>(Result), 0,
                   reinterpret_cast<LPWSTR>(&Text), 0, NULL);
    MessageBoxW(Dialog, (LoadText(IDS_NOT_SAVED) + L"\n\n" + (Text != NULL ? Text : L"")).c_str(), LoadText(IDS_NAME).c_str(), MB_OK | MB_ICONERROR);
    LocalFree(Text);
}
