/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test creating a pin on a sysaudio handle that has no audio device selected
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

static const GUID CategorySysAudio = { STATIC_KSCATEGORY_SYSAUDIO };
static const GUID InterfaceSetStandard = { STATIC_KSINTERFACESETID_Standard };
static const GUID MediumSetStandard = { STATIC_KSMEDIUMSETID_Standard };
static const GUID FormatTypeAudio = { STATIC_KSDATAFORMAT_TYPE_AUDIO };
static const GUID FormatSubtypePcm = { STATIC_KSDATAFORMAT_SUBTYPE_PCM };
static const GUID FormatSpecifierWfx = { STATIC_KSDATAFORMAT_SPECIFIER_WAVEFORMATEX };

START_TEST(SysAudioPin)
{
    DWORD (WINAPI *pKsCreatePin)(HANDLE, PKSPIN_CONNECT, ACCESS_MASK, PHANDLE);
    BYTE Buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + 1024 * sizeof(WCHAR)];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    SP_DEVICE_INTERFACE_DATA Interface;
    struct
    {
        KSPIN_CONNECT Connect;
        KSDATAFORMAT_WAVEFORMATEX Format;
    } Request;
    HANDLE Filter, Pin = NULL;
    HMODULE KsUser;
    HDEVINFO Set;
    DWORD Error;

    KsUser = LoadLibraryW(L"ksuser.dll");
    pKsCreatePin = KsUser ? (void *)GetProcAddress(KsUser, "KsCreatePin") : NULL;
    if (!pKsCreatePin)
    {
        skip("KsCreatePin is not available\n");
        return;
    }

    Set = SetupDiGetClassDevsW(&CategorySysAudio, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
    {
        skip("No sysaudio interface\n");
        return;
    }
    Interface.cbSize = sizeof(Interface);
    Detail->cbSize = sizeof(*Detail);
    if (!SetupDiEnumDeviceInterfaces(Set, NULL, &CategorySysAudio, 0, &Interface) ||
        !SetupDiGetDeviceInterfaceDetailW(Set, &Interface, Detail, sizeof(Buffer), NULL, NULL))
    {
        SetupDiDestroyDeviceInfoList(Set);
        skip("No sysaudio interface\n");
        return;
    }
    SetupDiDestroyDeviceInfoList(Set);

    Filter = CreateFileW(Detail->DevicePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
    if (Filter == INVALID_HANDLE_VALUE)
    {
        skip("Opening %ls failed with %lu\n", Detail->DevicePath, GetLastError());
        return;
    }

    ZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = InterfaceSetStandard;
    Request.Connect.Interface.Id = KSINTERFACE_STANDARD_STREAMING;
    Request.Connect.Medium.Set = MediumSetStandard;
    Request.Connect.Medium.Id = KSMEDIUM_TYPE_ANYINSTANCE;
    Request.Connect.PinId = 0;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    Request.Format.DataFormat.FormatSize = sizeof(Request.Format);
    Request.Format.DataFormat.MajorFormat = FormatTypeAudio;
    Request.Format.DataFormat.SubFormat = FormatSubtypePcm;
    Request.Format.DataFormat.Specifier = FormatSpecifierWfx;
    Request.Format.WaveFormatEx.wFormatTag = WAVE_FORMAT_PCM;
    Request.Format.WaveFormatEx.nChannels = 2;
    Request.Format.WaveFormatEx.nSamplesPerSec = 48000;
    Request.Format.WaveFormatEx.wBitsPerSample = 16;
    Request.Format.WaveFormatEx.nBlockAlign = 4;
    Request.Format.WaveFormatEx.nAvgBytesPerSec = 192000;

    Error = pKsCreatePin(Filter, &Request.Connect, GENERIC_WRITE, &Pin);
    ok(Error != ERROR_SUCCESS, "A pin was created on a sysaudio handle without an audio device\n");
    if (Error == ERROR_SUCCESS)
        CloseHandle(Pin);

    CloseHandle(Filter);
    FreeLibrary(KsUser);
}
