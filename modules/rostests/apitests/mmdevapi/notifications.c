/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The endpoint enumerator stays usable while a client handles a notification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <propsys.h>

#define LIMIT 20000

static const PROPERTYKEY TestKey = { { 0x7a6c9b13, 0x2f5e, 0x4d08, { 0xb1, 0x97, 0x3e, 0x5a, 0x0c, 0x84, 0xf2, 0x6d } }, 5 };

struct client
{
    IMMNotificationClient IMMNotificationClient_iface;
    LONG Calls;
    HANDLE Entered; /* set when a call about the test property begins */
    HANDLE Leave;   /* the call returns when it is set; NULL returns at once */
};

static HRESULT WINAPI client_QueryInterface(IMMNotificationClient *iface, REFIID iid, void **object)
{
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IMMNotificationClient))
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    *object = iface;
    return S_OK;
}

static ULONG WINAPI client_AddRef(IMMNotificationClient *iface)
{
    return 2;
}

static ULONG WINAPI client_Release(IMMNotificationClient *iface)
{
    return 1;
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
    struct client *Client = CONTAINING_RECORD(iface, struct client, IMMNotificationClient_iface);

    if (memcmp(&key, &TestKey, sizeof(key)))
        return S_OK;
    InterlockedIncrement(&Client->Calls);
    SetEvent(Client->Entered);
    if (Client->Leave)
        WaitForSingleObject(Client->Leave, LIMIT);
    return S_OK;
}

static IMMNotificationClientVtbl ClientVtbl =
{
    client_QueryInterface, client_AddRef, client_Release, client_OnDeviceStateChanged, client_OnDeviceAdded,
    client_OnDeviceRemoved, client_OnDefaultDeviceChanged, client_OnPropertyValueChanged
};

static DWORD WINAPI ChangeProperty(void *Parameter)
{
    static LONG Number;
    IPropertyStore *Store = Parameter;
    PROPVARIANT Value;

    Value.vt = VT_UI4;
    Value.ulVal = InterlockedIncrement(&Number);
    return IPropertyStore_SetValue(Store, &TestKey, &Value);
}

struct work
{
    IMMDeviceEnumerator *Enumerator;
    IMMNotificationClient *Other;
    HRESULT Enumerate, Default, Register, Unregister;
};

static DWORD WINAPI UseEnumerator(void *Parameter)
{
    struct work *Work = Parameter;
    IMMDeviceCollection *Collection;
    IMMDevice *Device;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Work->Enumerate = IMMDeviceEnumerator_EnumAudioEndpoints(Work->Enumerator, eRender, DEVICE_STATE_ACTIVE, &Collection);
    if (SUCCEEDED(Work->Enumerate))
        IMMDeviceCollection_Release(Collection);
    Work->Default = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Work->Enumerator, eRender, eConsole, &Device);
    if (SUCCEEDED(Work->Default))
        IMMDevice_Release(Device);
    Work->Register = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Work->Enumerator, Work->Other);
    Work->Unregister = IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Work->Enumerator, Work->Other);
    CoUninitialize();
    return 0;
}

static void TestHeldClient(IMMDeviceEnumerator *Enumerator, IPropertyStore *Store)
{
    struct client Held = { { &ClientVtbl } }, Other = { { &ClientVtbl } };
    struct work Work = { Enumerator, &Other.IMMNotificationClient_iface, E_PENDING, E_PENDING, E_PENDING, E_PENDING };
    HANDLE Change, User;
    LONG Calls;
    HRESULT hr;

    Held.Entered = CreateEventW(NULL, FALSE, FALSE, NULL);
    Held.Leave = CreateEventW(NULL, TRUE, FALSE, NULL);
    Other.Entered = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Enumerator, &Held.IMMNotificationClient_iface);
    ok(hr == S_OK, "Register 0x%08lx\n", hr);

    Change = CreateThread(NULL, 0, ChangeProperty, Store, 0, NULL);
    ok(WaitForSingleObject(Held.Entered, LIMIT) == WAIT_OBJECT_0, "the client was not called\n");
    User = CreateThread(NULL, 0, UseEnumerator, &Work, 0, NULL);
    /* Windows 11 lets the enumerator wait until the clients have been told */
    SetEvent(Held.Leave);
    ok(WaitForSingleObject(User, LIMIT) == WAIT_OBJECT_0, "the enumerator does not return\n");
    ok(Work.Enumerate == S_OK, "EnumAudioEndpoints 0x%08lx\n", Work.Enumerate);
    ok(Work.Default == S_OK, "GetDefaultAudioEndpoint 0x%08lx\n", Work.Default);
    ok(Work.Register == S_OK, "Register beside a call 0x%08lx\n", Work.Register);
    ok(Work.Unregister == S_OK, "Unregister beside a call 0x%08lx\n", Work.Unregister);
    ok(WaitForSingleObject(Change, LIMIT) == WAIT_OBJECT_0, "SetValue does not return\n");
    CloseHandle(Change);
    CloseHandle(User);

    hr = IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, &Held.IMMNotificationClient_iface);
    ok(hr == S_OK, "Unregister 0x%08lx\n", hr);
    ok(Held.Calls == 1, "%ld calls\n", Held.Calls);

    /* A client that is still registered shows when the next change has been told */
    Calls = Held.Calls;
    hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(Enumerator, &Other.IMMNotificationClient_iface);
    ok(hr == S_OK, "Register 0x%08lx\n", hr);
    ChangeProperty(Store);
    ok(WaitForSingleObject(Other.Entered, LIMIT) == WAIT_OBJECT_0, "the second client was not called\n");
    ok(Held.Calls == Calls, "a removed client was called\n");
    hr = IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(Enumerator, &Other.IMMNotificationClient_iface);
    ok(hr == S_OK, "Unregister 0x%08lx\n", hr);
    CloseHandle(Held.Entered);
    CloseHandle(Held.Leave);
    CloseHandle(Other.Entered);
}

START_TEST(notifications)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IPropertyStore *Store;
    IMMDevice *Device;
    PROPVARIANT Empty;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&Enumerator);
    ok(hr == S_OK, "CoCreateInstance 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
    if (FAILED(hr))
    {
        skip("no render endpoint 0x%08lx\n", hr);
        IMMDeviceEnumerator_Release(Enumerator);
        return;
    }
    hr = IMMDevice_OpenPropertyStore(Device, STGM_READWRITE, &Store);
    if (SUCCEEDED(hr))
    {
        TestHeldClient(Enumerator, Store);
        PropVariantInit(&Empty);
        IPropertyStore_SetValue(Store, &TestKey, &Empty);
        IPropertyStore_Release(Store);
    }
    else
        skip("no right to write the properties 0x%08lx\n", hr);
    IMMDevice_Release(Device);
    IMMDeviceEnumerator_Release(Enumerator);
    CoUninitialize();
}
