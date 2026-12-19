/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Arguments, states and stores of the audio endpoint objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <propsys.h>

static const PROPERTYKEY TestKey = { { 0x3c1e7d52, 0x9a44, 0x4f0b, { 0x8e, 0x21, 0x5b, 0x60, 0x7c, 0x93, 0xd4, 0x18 } }, 7 };
static const PROPERTYKEY DescriptionKey = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
static const PROPERTYKEY FriendlyKey = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
static const PROPERTYKEY InterfaceKey = { { 0x026e516e, 0xb814, 0x414b, { 0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22 } }, 2 };
static const PROPERTYKEY GuidKey = { { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 4 };

#define STORED_GUID L"{5d1b0c62-71f4-4c39-a0e8-3f9c2b6d7e14}"
#define STORED_ID   L"{0.0.0.00000000}." STORED_GUID
#define STORED_KEY  L"Software\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\" STORED_GUID

#define ok_hr_is(call, expected) \
    do { HRESULT Hr_ = (call); ok(Hr_ == (expected), #call ": 0x%08lx, expected 0x%08lx\n", Hr_, (HRESULT)(expected)); } while (0)

struct client
{
    IMMNotificationClient IMMNotificationClient_iface;
    LONG references;
    LONG changes;
    HANDLE changed;
};

static HRESULT WINAPI client_QueryInterface(IMMNotificationClient *iface, REFIID iid, void **object)
{
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IMMNotificationClient))
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    *object = iface;
    IMMNotificationClient_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI client_AddRef(IMMNotificationClient *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, struct client, IMMNotificationClient_iface)->references);
}

static ULONG WINAPI client_Release(IMMNotificationClient *iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(iface, struct client, IMMNotificationClient_iface)->references);
}

static HRESULT WINAPI client_OnDeviceStateChanged(IMMNotificationClient *iface, LPCWSTR id, DWORD state)
{
    return S_OK;
}

static HRESULT WINAPI client_OnDeviceAdded(IMMNotificationClient *iface, LPCWSTR id)
{
    return S_OK;
}

static HRESULT WINAPI client_OnDeviceRemoved(IMMNotificationClient *iface, LPCWSTR id)
{
    return S_OK;
}

static HRESULT WINAPI client_OnDefaultDeviceChanged(IMMNotificationClient *iface, EDataFlow flow, ERole role, LPCWSTR id)
{
    return S_OK;
}

static HRESULT WINAPI client_OnPropertyValueChanged(IMMNotificationClient *iface, LPCWSTR id, const PROPERTYKEY key)
{
    struct client *client = CONTAINING_RECORD(iface, struct client, IMMNotificationClient_iface);

    if (!memcmp(&key, &TestKey, sizeof(key)))
    {
        InterlockedIncrement(&client->changes);
        SetEvent(client->changed);
    }
    return S_OK;
}

static IMMNotificationClientVtbl ClientVtbl =
{
    client_QueryInterface, client_AddRef, client_Release, client_OnDeviceStateChanged, client_OnDeviceAdded,
    client_OnDeviceRemoved, client_OnDefaultDeviceChanged, client_OnPropertyValueChanged
};

static void TestEnumerator(IMMDeviceEnumerator *Enumerator)
{
    IMMDeviceCollection *Collection = (void *)1;
    IMMDevice *Device = (void *)1;
    IUnknown *Unknown = (void *)1;

    ok_hr_is(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATE_ACTIVE, NULL), E_POINTER);
    ok_hr_is(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, EDataFlow_enum_count, DEVICE_STATE_ACTIVE, &Collection), E_INVALIDARG);
    ok(!Collection, "the collection is %p\n", Collection);
    Collection = (void *)1;
    ok_hr_is(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATEMASK_ALL + 1, &Collection), E_INVALIDARG);
    ok(!Collection, "the collection is %p\n", Collection);
    ok_hr_is(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, 0, &Collection), E_INVALIDARG);

    ok_hr_is(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, NULL), E_POINTER);
    ok_hr_is(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eAll, eConsole, &Device), E_INVALIDARG);
    ok(!Device, "the device is %p\n", Device);
    ok_hr_is(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, ERole_enum_count, &Device), E_INVALIDARG);

    ok_hr_is(IMMDeviceEnumerator_GetDevice(Enumerator, NULL, &Device), E_POINTER);
    ok_hr_is(IMMDeviceEnumerator_GetDevice(Enumerator, L"{0.0.0.00000000}.{11111111-2222-3333-4444-555555555555}", NULL), E_POINTER);
    Device = (void *)1;
    ok_hr_is(IMMDeviceEnumerator_GetDevice(Enumerator, L"nonsense", &Device), E_INVALIDARG);
    ok(!Device, "the device is %p\n", Device);
    ok_hr_is(IMMDeviceEnumerator_GetDevice(Enumerator, L"", &Device), E_INVALIDARG);
    ok_hr_is(IMMDeviceEnumerator_GetDevice(Enumerator, L"{0.0.0.00000000}.{11111111-2222-3333-4444-555555555555}", &Device), E_NOTFOUND);
    ok_hr_is(IMMDeviceEnumerator_QueryInterface(Enumerator, &IID_IMMDevice, (void **)&Unknown), E_NOINTERFACE);
    ok(!Unknown, "the interface is %p\n", Unknown);
}

static void TestNotificationClients(IMMDeviceEnumerator *Enumerator)
{
    struct client Client = { { &ClientVtbl }, 1 };
    HRESULT hr;

    ok_hr_is(IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Enumerator, NULL), E_POINTER);
    ok_hr_is(IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, NULL), E_POINTER);
    ok_hr_is(IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, &Client.IMMNotificationClient_iface), E_NOTFOUND);
    hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Enumerator, &Client.IMMNotificationClient_iface);
    if (hr == HRESULT_FROM_WIN32(ERROR_SERVICE_DOES_NOT_EXIST))
    {
        skip("no audio service\n");
        return;
    }
    ok(hr == S_OK, "RegisterEndpointNotificationCallback 0x%08lx\n", hr);
    ok(Client.references == 1, "%ld references after the registration\n", Client.references);
    ok_hr_is(IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Enumerator, &Client.IMMNotificationClient_iface), S_OK);
    ok_hr_is(IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, &Client.IMMNotificationClient_iface), S_OK);
    ok_hr_is(IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, &Client.IMMNotificationClient_iface), S_OK);
    ok(Client.references == 1, "%ld references are left\n", Client.references);
}

static void TestValue(IPropertyStore *Store, const char *Name, PROPVARIANT *Value)
{
    PROPVARIANT Read;
    HRESULT hr;

    hr = IPropertyStore_SetValue(Store, &TestKey, Value);
    ok(hr == S_OK, "%s: SetValue 0x%08lx\n", Name, hr);
    if (FAILED(hr))
        return;
    PropVariantInit(&Read);
    hr = IPropertyStore_GetValue(Store, &TestKey, &Read);
    ok(hr == S_OK && Read.vt == Value->vt, "%s: GetValue 0x%08lx, type %u\n", Name, hr, Read.vt);
    if (Read.vt != Value->vt)
        return;
    switch (Value->vt)
    {
        case VT_LPWSTR:
            ok(!lstrcmpW(Read.pwszVal, Value->pwszVal), "%s: read %ls\n", Name, Read.pwszVal);
            break;
        case VT_BLOB:
            ok(Read.blob.cbSize == Value->blob.cbSize && !memcmp(Read.blob.pBlobData, Value->blob.pBlobData, Value->blob.cbSize),
               "%s: %lu bytes\n", Name, Read.blob.cbSize);
            break;
        case VT_BOOL:
            ok(Read.boolVal == Value->boolVal, "%s: read %d\n", Name, Read.boolVal);
            break;
        case VT_CLSID:
            ok(IsEqualGUID(Read.puuid, Value->puuid), "%s: another id\n", Name);
            break;
        case VT_UI8:
            ok(Read.uhVal.QuadPart == Value->uhVal.QuadPart, "%s: read %I64x\n", Name, Read.uhVal.QuadPart);
            break;
        default:
            ok(Read.ulVal == Value->ulVal, "%s: read %lx\n", Name, Read.ulVal);
            break;
    }
    PropVariantClear(&Read);
}

static void TestStore(IMMDeviceEnumerator *Enumerator, IMMDevice *Device)
{
    static const BYTE Bytes[5] = { 1, 2, 3, 4, 5 };
    struct client Client = { { &ClientVtbl }, 1 };
    PROPVARIANT Value, Description, Adapter, Friendly;
    IPropertyStore *Store = (void *)1;
    WCHAR Expected[512];
    PROPERTYKEY Key;
    DWORD Count = 0;
    HRESULT hr;

    ok_hr_is(IMMDevice_OpenPropertyStore(Device, STGM_READ, NULL), E_POINTER);
    ok_hr_is(IMMDevice_OpenPropertyStore(Device, 3, &Store), E_INVALIDARG);
    ok(!Store, "the store is %p\n", Store);

    ok_hr_is(IMMDevice_OpenPropertyStore(Device, STGM_READ, &Store), S_OK);
    ok_hr_is(IPropertyStore_GetCount(Store, NULL), E_POINTER);
    ok_hr_is(IPropertyStore_GetCount(Store, &Count), S_OK);
    ok(Count > 3, "%lu properties\n", Count);
    ok_hr_is(IPropertyStore_GetAt(Store, 0, &Key), S_OK);
    ok_hr_is(IPropertyStore_GetAt(Store, Count, &Key), E_INVALIDARG);
    ok_hr_is(IPropertyStore_GetValue(Store, &TestKey, NULL), E_POINTER);
    Value.vt = VT_UI4;
    ok_hr_is(IPropertyStore_GetValue(Store, &TestKey, &Value), S_OK);
    ok(Value.vt == VT_EMPTY, "a property that is not there has type %u\n", Value.vt);
    Value.vt = VT_UI4;
    Value.ulVal = 5;
    ok_hr_is(IPropertyStore_SetValue(Store, &TestKey, &Value), E_ACCESSDENIED);
    ok_hr_is(IPropertyStore_Commit(Store), S_OK);

    ok_hr_is(IPropertyStore_GetValue(Store, &DescriptionKey, &Description), S_OK);
    ok_hr_is(IPropertyStore_GetValue(Store, &InterfaceKey, &Adapter), S_OK);
    ok_hr_is(IPropertyStore_GetValue(Store, &FriendlyKey, &Friendly), S_OK);
    ok(Description.vt == VT_LPWSTR && Adapter.vt == VT_LPWSTR && Friendly.vt == VT_LPWSTR, "types %u %u %u\n",
       Description.vt, Adapter.vt, Friendly.vt);
    if (Description.vt == VT_LPWSTR && Adapter.vt == VT_LPWSTR && Friendly.vt == VT_LPWSTR)
    {
        swprintf(Expected, ARRAYSIZE(Expected), L"%ls (%ls)", Description.pwszVal, Adapter.pwszVal);
        ok(!lstrcmpW(Friendly.pwszVal, Expected), "friendly name %ls, expected %ls\n", Friendly.pwszVal, Expected);
    }
    PropVariantClear(&Description);
    PropVariantClear(&Adapter);
    PropVariantClear(&Friendly);
    ok_hr_is(IPropertyStore_GetValue(Store, &GuidKey, &Value), S_OK);
    ok(Value.vt == VT_LPWSTR && Value.pwszVal[0] == '{' && lstrlenW(Value.pwszVal) == 38, "the GUID has type %u\n", Value.vt);
    PropVariantClear(&Value);
    IPropertyStore_Release(Store);

    Store = NULL;
    hr = IMMDevice_OpenPropertyStore(Device, STGM_WRITE, &Store);
    ok(hr == S_OK, "OpenPropertyStore for writing: 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok_hr_is(IPropertyStore_GetValue(Store, &TestKey, &Value), E_ACCESSDENIED);
        IPropertyStore_Release(Store);
    }

    hr = IMMDevice_OpenPropertyStore(Device, STGM_READWRITE, &Store);
    if (FAILED(hr))
    {
        skip("OpenPropertyStore for reading and writing 0x%08lx\n", hr);
        return;
    }
    Client.changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok_hr_is(IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Enumerator, &Client.IMMNotificationClient_iface), S_OK);
    Value.vt = VT_UI4; Value.ulVal = 0x12345678; TestValue(Store, "VT_UI4", &Value);
    ok(WaitForSingleObject(Client.changed, 10000) == WAIT_OBJECT_0, "no call about the property\n");
    Value.vt = VT_LPWSTR; Value.pwszVal = (WCHAR *)L"Text"; TestValue(Store, "VT_LPWSTR", &Value);
    Value.vt = VT_BLOB; Value.blob.cbSize = sizeof(Bytes); Value.blob.pBlobData = (BYTE *)Bytes; TestValue(Store, "VT_BLOB", &Value);
    Value.vt = VT_BOOL; Value.boolVal = VARIANT_TRUE; TestValue(Store, "VT_BOOL", &Value);
    Value.vt = VT_I4; Value.lVal = -5; TestValue(Store, "VT_I4", &Value);
    Value.vt = VT_UI8; Value.uhVal.QuadPart = 0x123456789abcdefULL; TestValue(Store, "VT_UI8", &Value);
    Value.vt = VT_CLSID; Value.puuid = (GUID *)&TestKey.fmtid; TestValue(Store, "VT_CLSID", &Value);
    ok_hr_is(IPropertyStore_Commit(Store), S_OK);
    PropVariantInit(&Value);
    ok_hr_is(IPropertyStore_SetValue(Store, &TestKey, &Value), S_OK);
    Value.vt = VT_UI4;
    ok_hr_is(IPropertyStore_GetValue(Store, &TestKey, &Value), S_OK);
    ok(Value.vt == VT_EMPTY, "a removed property has type %u\n", Value.vt);
    ok_hr_is(IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, &Client.IMMNotificationClient_iface), S_OK);
    CloseHandle(Client.changed);
    IPropertyStore_Release(Store);
}

/* An endpoint that only the registry knows, as a device leaves it that is gone */
static BOOL StoreEndpoint(void)
{
    static const struct { const WCHAR *Name; const WCHAR *Text; } Strings[] =
    {
        { L"{a45c254e-df1c-4efd-8020-67d146a850e0},2", L"Speakers" },
        { L"{b3f8fa53-0004-438e-9003-51a46e139bfc},6", L"LiberNT Test Adapter" },
    };
    static const BYTE Format[12] = { 0x41, 0, 0, 0, 1, 0, 0, 0, 9, 8, 7, 6 };
    DWORD State = DEVICE_STATE_NOTPRESENT, FormFactor = 1;
    HKEY Key, Properties;
    LSTATUS Error;
    UINT i;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, STORED_KEY, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &Key, NULL);
    if (Error)
        return FALSE;
    RegSetValueExW(Key, L"DeviceState", 0, REG_DWORD, (const BYTE *)&State, sizeof(State));
    Error = RegCreateKeyExW(Key, L"Properties", 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &Properties, NULL);
    RegCloseKey(Key);
    if (Error)
        return FALSE;
    for (i = 0; i < ARRAYSIZE(Strings); i++)
        RegSetValueExW(Properties, Strings[i].Name, 0, REG_SZ, (const BYTE *)Strings[i].Text, (lstrlenW(Strings[i].Text) + 1) * sizeof(WCHAR));
    RegSetValueExW(Properties, L"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},0", 0, REG_DWORD, (const BYTE *)&FormFactor, sizeof(FormFactor));
    RegSetValueExW(Properties, L"{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0", 0, REG_BINARY, Format, sizeof(Format));
    RegCloseKey(Properties);
    return TRUE;
}

/* The bytes that a value leaves in the registry */
static void TestStoredForm(IPropertyStore *Store)
{
    static const struct { VARTYPE Type; ULONG Content; DWORD Kind; DWORD Size; BYTE Bytes[12]; } Forms[] =
    {
        { VT_UI4, 0x12345678, REG_DWORD, 4, { 0x78, 0x56, 0x34, 0x12 } },
        { VT_I4, 0x12345678, REG_BINARY, 12, { 3, 0, 0, 0, 1, 0, 0, 0, 0x78, 0x56, 0x34, 0x12 } },
        { VT_BOOL, 0xffff, REG_BINARY, 12, { 0x0b, 0, 0, 0, 1, 0, 0, 0, 0xff, 0xff, 0, 0 } },
        { VT_I2, 0x1234, REG_BINARY, 10, { 2, 0, 0, 0, 1, 0, 0, 0, 0x34, 0x12 } },
    };
    WCHAR Name[64] = L"{3c1e7d52-9a44-4f0b-8e21-5b607c93d418},7";
    PROPVARIANT Value;
    BYTE Data[64];
    DWORD Kind, Size;
    LSTATUS Error;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Forms); i++)
    {
        PropVariantInit(&Value);
        Value.vt = Forms[i].Type;
        Value.ulVal = Forms[i].Content;
        hr = IPropertyStore_SetValue(Store, &TestKey, &Value);
        ok(hr == S_OK, "type %u: 0x%08lx\n", Forms[i].Type, hr);
        Size = sizeof(Data);
        Error = RegGetValueW(HKEY_LOCAL_MACHINE, STORED_KEY L"\\Properties", Name, RRF_RT_ANY | RRF_SUBKEY_WOW6464KEY, &Kind, Data, &Size);
        ok(!Error && Kind == Forms[i].Kind && Size == Forms[i].Size && !memcmp(Data, Forms[i].Bytes, Size),
           "type %u: error %ld, kind %lu, %lu bytes, last %02x %02x\n", Forms[i].Type, Error, Kind, Size, Data[Size - 2], Data[Size - 1]);
    }
}

static void TestStoredEndpoint(IMMDeviceEnumerator *Enumerator)
{
    static const BYTE Format[4] = { 9, 8, 7, 6 };
    static const PROPERTYKEY FormatKey = { { 0xf19f064d, 0x082c, 0x4e27, { 0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c } }, 0 };
    IMMDeviceCollection *Collection;
    IAudioClient *Client = (void *)1;
    IPropertyStore *Store;
    IMMDevice *Device = NULL;
    PROPVARIANT Value;
    UINT Count, i;
    DWORD State = 0;
    BOOL Found = FALSE;
    WCHAR *Id;
    HRESULT hr;

    hr = IMMDeviceEnumerator_GetDevice(Enumerator, STORED_ID, &Device);
    if (hr == E_NOTFOUND)
    {
        /* Windows lists an endpoint only when its audio service knows it */
        skip("a stored endpoint alone is no endpoint\n");
        return;
    }
    ok(hr == S_OK, "GetDevice of a stored endpoint 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ok_hr_is(IMMDevice_GetState(Device, &State), S_OK);
    ok(State == DEVICE_STATE_NOTPRESENT, "state %lx\n", State);
    hr = IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATEMASK_ALL, &Collection);
    ok(hr == S_OK, "EnumAudioEndpoints 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IMMDevice *Item;

        IMMDeviceCollection_GetCount(Collection, &Count);
        for (i = 0; i < Count; i++)
        {
            if (FAILED(IMMDeviceCollection_Item(Collection, i, &Item)))
                continue;
            if (SUCCEEDED(IMMDevice_GetId(Item, &Id)))
            {
                Found |= !lstrcmpiW(Id, STORED_ID);
                CoTaskMemFree(Id);
            }
            IMMDevice_Release(Item);
        }
        ok(Found, "the stored endpoint is not one of %u\n", Count);
        IMMDeviceCollection_Release(Collection);
    }
    ok_hr_is(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&Client), AUDCLNT_E_DEVICE_INVALIDATED);
    ok_hr_is(IMMDevice_OpenPropertyStore(Device, STGM_READ, &Store), S_OK);
    ok_hr_is(IPropertyStore_GetValue(Store, &FormatKey, &Value), S_OK);
    ok(Value.vt == VT_BLOB && Value.blob.cbSize == sizeof(Format) && !memcmp(Value.blob.pBlobData, Format, sizeof(Format)),
       "type %u, %lu bytes\n", Value.vt, Value.blob.cbSize);
    PropVariantClear(&Value);
    IPropertyStore_Release(Store);
    TestStore(Enumerator, Device);
    if (SUCCEEDED(IMMDevice_OpenPropertyStore(Device, STGM_READWRITE, &Store)))
    {
        TestStoredForm(Store);
        IPropertyStore_Release(Store);
    }
    IMMDevice_Release(Device);
}

/* An update can leave the preferred endpoint pointing at one that is no more; sound must go to a device that is there */
static void TestLostPreference(IMMDeviceEnumerator *Enumerator)
{
    static const WCHAR KeyName[] = L"Software\\Wine\\Drivers\\wdmaud.drv";
    WCHAR Saved[128];
    DWORD Size = sizeof(Saved), State = 0;
    IMMDevice *Device = NULL;
    BOOL Present;
    LSTATUS Error;
    WCHAR *Id;
    HRESULT hr;
    UINT Role;
    HKEY Key;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, KeyName, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Key, NULL);
    ok(!Error, "RegCreateKeyExW %ld\n", Error);
    if (Error)
        return;
    Present = !RegQueryValueExW(Key, L"DefaultOutput", NULL, NULL, (BYTE *)Saved, &Size);
    Error = RegSetValueExW(Key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)STORED_ID, sizeof(STORED_ID));
    ok(!Error, "RegSetValueExW %ld\n", Error);
    for (Role = eConsole; Role < ERole_enum_count; Role++)
    {
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, Role, &Device);
        ok(hr == S_OK, "role %u: 0x%08lx\n", Role, hr);
        if (FAILED(hr))
            continue;
        ok_hr_is(IMMDevice_GetState(Device, &State), S_OK);
        ok(State == DEVICE_STATE_ACTIVE, "role %u: state %lx\n", Role, State);
        ok_hr_is(IMMDevice_GetId(Device, &Id), S_OK);
        ok(lstrcmpiW(Id, STORED_ID), "role %u: the lost endpoint is the default\n", Role);
        CoTaskMemFree(Id);
        IMMDevice_Release(Device);
    }
    if (Present)
        RegSetValueExW(Key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)Saved, Size);
    else
        RegDeleteValueW(Key, L"DefaultOutput");
    RegCloseKey(Key);
}

static BOOL HasActiveOutput(IMMDeviceEnumerator *Enumerator)
{
    IMMDeviceCollection *Collection;
    UINT Count = 0;

    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATE_ACTIVE, &Collection)))
        return FALSE;
    IMMDeviceCollection_GetCount(Collection, &Count);
    IMMDeviceCollection_Release(Collection);
    return Count != 0;
}

static void TestActivate(IMMDevice *Device, EDataFlow Flow)
{
    static const IID *const Audio[] = { &IID_IAudioClient, &IID_IAudioClient2, &IID_IAudioClient3, &IID_IAudioEndpointVolume,
                                        &IID_IAudioEndpointVolumeEx, &IID_IAudioMeterInformation, &IID_IAudioSessionManager,
                                        &IID_IAudioSessionManager2 };
    PROPVARIANT Params;
    IUnknown *Object;
    HRESULT hr;
    UINT i;

    ok_hr_is(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, NULL), E_POINTER);
    Object = (void *)1;
    ok_hr_is(IMMDevice_Activate(Device, &IID_IMMDeviceEnumerator, CLSCTX_ALL, NULL, (void **)&Object), E_NOINTERFACE);
    ok(!Object, "the object is %p\n", Object);
    for (i = 0; i < ARRAYSIZE(Audio); i++)
    {
        Object = NULL;
        hr = IMMDevice_Activate(Device, Audio[i], CLSCTX_ALL, NULL, (void **)&Object);
        ok(hr == S_OK && Object, "flow %u, interface %u: 0x%08lx\n", Flow, i, hr);
        if (Object)
            IUnknown_Release(Object);
    }
    PropVariantInit(&Params);
    Params.vt = VT_UI4;
    /* The services that take no parameters do not look at them */
    for (i = 3; i < ARRAYSIZE(Audio); i++)
    {
        Object = NULL;
        hr = IMMDevice_Activate(Device, Audio[i], CLSCTX_ALL, &Params, (void **)&Object);
        ok(hr == S_OK && Object, "flow %u, interface %u with parameters: 0x%08lx\n", Flow, i, hr);
        if (Object)
            IUnknown_Release(Object);
    }
}

static void TestVolumeArguments(IMMDevice *Device)
{
    IAudioEndpointVolume *Volume = NULL;
    float Level, Min, Max;
    UINT Step;
    BOOL Mute;

    if (FAILED(IMMDevice_Activate(Device, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&Volume)))
        return;
    ok_hr_is(IAudioEndpointVolume_GetChannelCount(Volume, NULL), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_GetMasterVolumeLevel(Volume, NULL), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_GetMasterVolumeLevelScalar(Volume, NULL), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_GetChannelVolumeLevel(Volume, 0, NULL), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_GetChannelVolumeLevel(Volume, 64, &Level), E_INVALIDARG);
    ok_hr_is(IAudioEndpointVolume_SetChannelVolumeLevelScalar(Volume, 64, 0.5f, NULL), E_INVALIDARG);
    ok_hr_is(IAudioEndpointVolume_GetMute(Volume, NULL), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_GetVolumeRange(Volume, &Min, &Max, NULL), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_RegisterControlChangeNotify(Volume, NULL), E_INVALIDARG);
    ok_hr_is(IAudioEndpointVolume_UnregisterControlChangeNotify(Volume, NULL), E_INVALIDARG);
    ok_hr_is(IAudioEndpointVolume_GetVolumeStepInfo(Volume, &Step, NULL), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_GetVolumeStepInfo(Volume, NULL, &Step), E_POINTER);
    ok_hr_is(IAudioEndpointVolume_GetMute(Volume, &Mute), S_OK);
    ok_hr_is(IAudioEndpointVolume_SetMute(Volume, Mute, NULL), S_FALSE);
    ok_hr_is(IAudioEndpointVolume_SetMute(Volume, !Mute, NULL), S_OK);
    ok_hr_is(IAudioEndpointVolume_SetMute(Volume, Mute, NULL), S_OK);
    IAudioEndpointVolume_Release(Volume);
}

START_TEST(deviceapi)
{
    static const EDataFlow Flows[] = { eRender, eCapture };
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDeviceCollection *Collection;
    IMMEndpoint *Endpoint, *Other;
    IMMDevice *Device, *Same;
    EDataFlow Flow;
    WCHAR *Id, *SameId;
    DWORD State;
    UINT Count, i;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&Enumerator);
    ok(hr == S_OK, "CoCreateInstance 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    TestEnumerator(Enumerator);
    TestNotificationClients(Enumerator);
    if (StoreEndpoint())
    {
        TestStoredEndpoint(Enumerator);
        if (HasActiveOutput(Enumerator))
            TestLostPreference(Enumerator);
    }
    else
        skip("no right to store an endpoint\n");
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, STORED_KEY);
    for (i = 0; i < ARRAYSIZE(Flows); i++)
    {
        ok_hr_is(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, Flows[i], DEVICE_STATE_ACTIVE, &Collection), S_OK);
        ok_hr_is(IMMDeviceCollection_GetCount(Collection, NULL), E_POINTER);
        ok_hr_is(IMMDeviceCollection_GetCount(Collection, &Count), S_OK);
        ok_hr_is(IMMDeviceCollection_Item(Collection, 0, NULL), E_POINTER);
        Device = (void *)1;
        ok_hr_is(IMMDeviceCollection_Item(Collection, Count, &Device), E_INVALIDARG);
        ok(!Device, "the device is %p\n", Device);
        IMMDeviceCollection_Release(Collection);

        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, Flows[i], eConsole, &Device);
        ok(hr == (Count ? S_OK : E_NOTFOUND), "flow %u, %u endpoints: 0x%08lx\n", Flows[i], Count, hr);
        if (FAILED(hr))
        {
            skip("flow %u: no endpoint\n", Flows[i]);
            continue;
        }
        ok_hr_is(IMMDevice_GetId(Device, NULL), E_POINTER);
        ok_hr_is(IMMDevice_GetState(Device, NULL), E_POINTER);
        ok_hr_is(IMMDevice_GetState(Device, &State), S_OK);
        ok(State == DEVICE_STATE_ACTIVE, "state %lx\n", State);
        ok_hr_is(IMMDevice_GetId(Device, &Id), S_OK);
        ok(lstrlenW(Id) == 55 && !wcsncmp(Id, i ? L"{0.0.1.00000000}.{" : L"{0.0.0.00000000}.{", 18), "id %ls\n", Id);
        ok_hr_is(IMMDeviceEnumerator_GetDevice(Enumerator, Id, &Same), S_OK);
        ok_hr_is(IMMDevice_GetId(Same, &SameId), S_OK);
        ok(!lstrcmpW(Id, SameId), "another id %ls\n", SameId);
        CoTaskMemFree(SameId);
        IMMDevice_Release(Same);
        CharUpperW(Id + 17);
        hr = IMMDeviceEnumerator_GetDevice(Enumerator, Id, &Same);
        ok(hr == S_OK, "GetDevice with upper case: 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
            IMMDevice_Release(Same);
        CoTaskMemFree(Id);

        ok_hr_is(IMMDevice_QueryInterface(Device, &IID_IMMEndpoint, (void **)&Endpoint), S_OK);
        ok_hr_is(IMMEndpoint_GetDataFlow(Endpoint, NULL), E_POINTER);
        ok_hr_is(IMMEndpoint_GetDataFlow(Endpoint, &Flow), S_OK);
        ok(Flow == Flows[i], "flow %u\n", Flow);
        ok_hr_is(IMMEndpoint_QueryInterface(Endpoint, &IID_IMMDevice, (void **)&Same), S_OK);
        ok(Same == Device, "another device %p %p\n", Same, Device);
        IMMDevice_Release(Same);
        Other = (void *)1;
        ok_hr_is(IMMDevice_QueryInterface(Device, &IID_IMMDeviceCollection, (void **)&Other), E_NOINTERFACE);
        ok(!Other, "the interface is %p\n", Other);
        IMMEndpoint_Release(Endpoint);

        TestActivate(Device, Flows[i]);
        TestVolumeArguments(Device);
        IMMDevice_Release(Device);
    }
    IMMDeviceEnumerator_Release(Enumerator);
    CoUninitialize();
}
