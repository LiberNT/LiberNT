/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Jacks of HD Audio topology filters: what they look like and whether something is connected
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

static const GUID CategoryTopology = { STATIC_KSCATEGORY_TOPOLOGY };
static const GUID PinSet = { STATIC_KSPROPSETID_Pin };
static const GUID JackSet = { STATIC_KSPROPSETID_Jack };
static const GUID ChangeSet = { STATIC_KSEVENTSETID_PinCapsChange };

static DWORD PinProperty(HANDLE Filter, const GUID *Set, ULONG Id, ULONG Flags, ULONG PinId, PVOID Data, ULONG Size, PULONG Returned)
{
    KSP_PIN Request;

    ZeroMemory(&Request, sizeof(Request));
    Request.Property.Set = *Set;
    Request.Property.Id = Id;
    Request.Property.Flags = Flags;
    Request.PinId = PinId;
    *Returned = 0;
    return DeviceIoControl(Filter, IOCTL_KS_PROPERTY, &Request, sizeof(Request), Data, Size, Returned, NULL) ? ERROR_SUCCESS : GetLastError();
}

static DWORD EnableChange(HANDLE Filter, ULONG PinId, PKSEVENTDATA Data)
{
    KSE_PIN Request;
    ULONG Returned;

    ZeroMemory(&Request, sizeof(Request));
    Request.Event.Set = ChangeSet;
    Request.Event.Id = KSEVENT_PINCAPS_JACKINFOCHANGE;
    Request.Event.Flags = KSEVENT_TYPE_ENABLE;
    Request.PinId = PinId;
    return DeviceIoControl(Filter, IOCTL_KS_ENABLE_EVENT, &Request, sizeof(Request), Data, sizeof(*Data), &Returned, NULL) ? ERROR_SUCCESS : GetLastError();
}

/* The jack belongs to the pin of the connector, which is the second one, but the filter answers for it */
static void TestPins(HANDLE Filter)
{
    static const struct { ULONG PinId, Error; } Others[] = { { 0, ERROR_NOT_SUPPORTED }, { 2, ERROR_INVALID_PARAMETER } };
    ULONG Returned, Access, i;
    BYTE Buffer[256];
    KSEVENTDATA Data;

    for (i = 0; i < 3; i++)
    {
        Access = 0;
        ok_dec(PinProperty(Filter, &JackSet, KSPROPERTY_JACK_DESCRIPTION, KSPROPERTY_TYPE_BASICSUPPORT, i, &Access, sizeof(Access), &Returned), ERROR_SUCCESS);
        ok_hex(Access, KSPROPERTY_TYPE_BASICSUPPORT | KSPROPERTY_TYPE_GET);
    }
    for (i = 0; i < _countof(Others); i++)
    {
        ok_dec(PinProperty(Filter, &JackSet, KSPROPERTY_JACK_DESCRIPTION, KSPROPERTY_TYPE_GET, Others[i].PinId, NULL, 0, &Returned), Others[i].Error);
        ok_dec(PinProperty(Filter, &JackSet, KSPROPERTY_JACK_DESCRIPTION, KSPROPERTY_TYPE_GET, Others[i].PinId, Buffer, sizeof(Buffer), &Returned), Others[i].Error);
        ok_dec(PinProperty(Filter, &JackSet, KSPROPERTY_JACK_DESCRIPTION2, KSPROPERTY_TYPE_GET, Others[i].PinId, Buffer, sizeof(Buffer), &Returned), Others[i].Error);
    }

    ZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_EVENT_HANDLE;
    Data.EventHandle.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok_dec(EnableChange(Filter, 0, &Data), ERROR_INVALID_PARAMETER);
    ok_dec(EnableChange(Filter, 1, &Data), ERROR_SUCCESS);
    ok(DeviceIoControl(Filter, IOCTL_KS_DISABLE_EVENT, &Data, sizeof(Data), NULL, 0, &Returned, NULL), "Error %lu\n", GetLastError());
    CloseHandle(Data.EventHandle.Event);
}

static void TestJack(HANDLE Filter, const WCHAR *Path)
{
    static const GUID Speaker = { STATIC_KSNODETYPE_SPEAKER }, LineConnector = { STATIC_KSNODETYPE_LINE_CONNECTOR };
    static const GUID Hdmi = { 0xd1b9cc2a, 0xf519, 0x417f, { 0x91, 0xc9, 0x55, 0xfa, 0x65, 0x48, 0x10, 0x01 } };
    const BOOL Emulated = wcsstr(Path, L"&ven_1af4&") != NULL;
    struct { KSMULTIPLE_ITEM Header; KSJACK_DESCRIPTION Jacks[8]; } First;
    struct { KSMULTIPLE_ITEM Header; KSJACK_DESCRIPTION2 Jacks[8]; } Second;
    ULONG Returned, Size, i;
    GUID Category;

    ZeroMemory(&First, sizeof(First));
    ZeroMemory(&Second, sizeof(Second));
    ok_dec(PinProperty(Filter, &PinSet, KSPROPERTY_PIN_CATEGORY, KSPROPERTY_TYPE_GET, 1, &Category, sizeof(Category), &Returned), ERROR_SUCCESS);
    ok_dec(PinProperty(Filter, &JackSet, KSPROPERTY_JACK_DESCRIPTION, KSPROPERTY_TYPE_GET, 1, NULL, 0, &Size), ERROR_MORE_DATA);
    ok_dec(PinProperty(Filter, &JackSet, KSPROPERTY_JACK_DESCRIPTION, KSPROPERTY_TYPE_GET, 1, &First, sizeof(First), &Returned), ERROR_SUCCESS);
    ok_dec(Returned, Size);
    ok_dec(First.Header.Size, Size);
    ok(First.Header.Count != 0 && First.Header.Count <= _countof(First.Jacks), "%lu jacks\n", First.Header.Count);
    ok_dec(Size, (ULONG)(sizeof(First.Header) + First.Header.Count * sizeof(First.Jacks[0])));
    ok_dec(PinProperty(Filter, &JackSet, KSPROPERTY_JACK_DESCRIPTION2, KSPROPERTY_TYPE_GET, 1, &Second, sizeof(Second), &Returned), ERROR_SUCCESS);
    ok_dec(Second.Header.Count, First.Header.Count);
    ok_dec(Returned, (ULONG)(sizeof(Second.Header) + Second.Header.Count * sizeof(Second.Jacks[0])));
    for (i = 0; i < First.Header.Count && i < _countof(First.Jacks); i++)
    {
        const KSJACK_DESCRIPTION *Jack = &First.Jacks[i];

        trace("%ls: channels %#lx color %#lx type %d geo %d gen %d port %d connected %d capabilities %#lx\n", wcsrchr(Path, L'\\'), Jack->ChannelMapping, Jack->Color, Jack->ConnectionType,
              Jack->GeoLocation, Jack->GenLocation, Jack->PortConnection, Jack->IsConnected, Second.Jacks[i].JackCapabilities);
        ok_hex(Second.Jacks[i].DeviceStateInfo, 0);
        if (IsEqualGUID(&Category, &Hdmi))
        {
            ok_hex(Jack->ChannelMapping, 0);
            ok_hex(Jack->Color, 0);
            ok_int(Jack->ConnectionType, eConnTypeOtherDigital);
            ok_int(Jack->GeoLocation, eGeoLocHDMI);
            ok_int(Jack->GenLocation, eGenLocPrimaryBox);
            ok_hex(Second.Jacks[i].JackCapabilities, JACKDESC2_PRESENCE_DETECT_CAPABILITY | JACKDESC2_DYNAMIC_FORMAT_CHANGE_CAPABILITY);
        }
        else if (Emulated)
        {
            ok(IsEqualGUID(&Category, wcsstr(Path, L"elineout") ? &Speaker : &LineConnector), "Category of %ls\n", Path);
            ok_hex(Jack->ChannelMapping, wcsstr(Path, L"elineout") ? KSAUDIO_SPEAKER_STEREO : 0);
            ok_hex(Jack->Color, wcsstr(Path, L"elineout") ? RGB(0, 255, 0) : RGB(0, 0, 255));
            ok_int(Jack->ConnectionType, eConnTypeUnknown);
            ok_int(Jack->GeoLocation, eGeoLocNotApplicable);
            ok_int(Jack->GenLocation, eGenLocPrimaryBox);
            ok_int(Jack->PortConnection, ePortConnJack);
            ok_int(Jack->IsConnected, TRUE);
            ok_hex(Second.Jacks[i].JackCapabilities, 0);
        }
    }
}

static void TestFilter(const WCHAR *Path)
{
    ULONG Pins = 0, Returned;
    HANDLE Filter;

    Filter = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Filter != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (Filter == INVALID_HANDLE_VALUE)
        return;
    ok_dec(PinProperty(Filter, &PinSet, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Pins, sizeof(Pins), &Returned), ERROR_SUCCESS);
    ok_dec(Pins, 2UL);
    TestPins(Filter);
    TestJack(Filter, Path);
    CloseHandle(Filter);
}

START_TEST(JackInfo)
{
    BYTE Buffer[1024];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    SP_DEVICE_INTERFACE_DATA Interface;
    ULONG Index, Count = 0;
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(&CategoryTopology, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(Devices != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    Interface.cbSize = sizeof(Interface);
    for (Index = 0; SetupDiEnumDeviceInterfaces(Devices, NULL, &CategoryTopology, Index, &Interface); Index++)
    {
        Detail->cbSize = sizeof(*Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, sizeof(Buffer), NULL, NULL) || _wcsnicmp(Detail->DevicePath + 4, L"hdaudio#", 8))
            continue;

        /* Drivers of other vendors have other names, and controls of their own */
        if (_wcsnicmp(wcsrchr(Detail->DevicePath, L'\\'), L"\\e", 2))
            continue;
        TestFilter(Detail->DevicePath);
        Count++;
    }
    SetupDiDestroyDeviceInfoList(Devices);
    if (Count == 0)
        skip("No HD Audio filter\n");
}
