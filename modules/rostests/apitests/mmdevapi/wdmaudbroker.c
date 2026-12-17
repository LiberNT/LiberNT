/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that WDMAUD opens wave pins for clients whose token cannot open the audio device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <winioctl.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <interface.h>

static const GUID WdmaudCategory = {STATIC_KSCATEGORY_WDMAUD};

static HANDLE OpenWdmaud(void)
{
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *Detail;
    SP_DEVICE_INTERFACE_DATA Interface;
    HANDLE Handle = INVALID_HANDLE_VALUE;
    HDEVINFO Devices;
    DWORD Size;

    Devices = SetupDiGetClassDevsW(&WdmaudCategory, NULL, NULL,
                                   DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;

    Interface.cbSize = sizeof(Interface);
    Size = sizeof(*Detail) + MAX_PATH * sizeof(WCHAR);
    Detail = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (Detail &&
        SetupDiEnumDeviceInterfaces(Devices, NULL, &WdmaudCategory, 0, &Interface))
    {
        Detail->cbSize = sizeof(*Detail);
        if (SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, Size, NULL, NULL))
        {
            WCHAR *Path = Detail->DevicePath;

            if (Path[0] == L'\\' && Path[1] == L'?')
                Path[1] = L'\\';
            Handle = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE,
                                 0, NULL, OPEN_EXISTING, 0, NULL);
        }
    }

    if (Detail)
        HeapFree(GetProcessHeap(), 0, Detail);
    SetupDiDestroyDeviceInfoList(Devices);
    return Handle;
}

static BOOL Ioctl(HANDLE Wdmaud, DWORD Code, WDMAUD_DEVICE_INFO *Info)
{
    DWORD Returned;

    return DeviceIoControl(Wdmaud, Code, Info, sizeof(*Info), Info, sizeof(*Info),
                           &Returned, NULL);
}

static BOOL OpenAndCloseRenderPin(HANDLE Wdmaud, const WAVEFORMATEXTENSIBLE *Format)
{
    WDMAUD_DEVICE_INFO Info;
    BOOL Opened;

    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    Info.DeviceIndex = 0;
    Info.u.WaveFormatExtensible = *Format;
    Opened = Ioctl(Wdmaud, IOCTL_OPEN_WDMAUD, &Info);
    if (Opened)
    {
        HANDLE Pin = Info.hDevice;

        RevertToSelf();
        ZeroMemory(&Info, sizeof(Info));
        Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
        Info.DeviceIndex = 0;
        Info.hDevice = Pin;
        ok(Ioctl(Wdmaud, IOCTL_CLOSE_WDMAUD, &Info),
           "IOCTL_CLOSE_WDMAUD failed with %lu\n", GetLastError());
    }
    return Opened;
}

static BOOL SetPinState(HANDLE Wdmaud, HANDLE Pin, KSSTATE State)
{
    WDMAUD_DEVICE_INFO Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    Info.DeviceIndex = 0;
    Info.hDevice = Pin;
    Info.u.State = State;
    return Ioctl(Wdmaud, IOCTL_SETDEVICE_STATE, &Info);
}

static BOOL ClosePinHandle(HANDLE Wdmaud, HANDLE Pin)
{
    WDMAUD_DEVICE_INFO Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    Info.DeviceIndex = 0;
    Info.hDevice = Pin;
    return Ioctl(Wdmaud, IOCTL_CLOSE_WDMAUD, &Info);
}

static void TestSecondOpenKeepsFirst(HANDLE Wdmaud, const WAVEFORMATEXTENSIBLE *Format)
{
    WDMAUD_DEVICE_INFO Info;
    HANDLE First, Second = NULL;
    BOOL Opened;

    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    Info.DeviceIndex = 0;
    Info.u.WaveFormatExtensible = *Format;
    if (!Ioctl(Wdmaud, IOCTL_OPEN_WDMAUD, &Info))
    {
        ok(0, "first IOCTL_OPEN_WDMAUD failed with %lu\n", GetLastError());
        return;
    }
    First = Info.hDevice;
    ok(SetPinState(Wdmaud, First, KSSTATE_ACQUIRE), "first pin ACQUIRE failed with %lu\n", GetLastError());

    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    Info.DeviceIndex = 0;
    Info.u.WaveFormatExtensible = *Format;
    Opened = Ioctl(Wdmaud, IOCTL_OPEN_WDMAUD, &Info);
    trace("second IOCTL_OPEN_WDMAUD on the same pin: %d, error %lu\n", Opened, Opened ? 0 : GetLastError());
    if (Opened)
    {
        Second = Info.hDevice;
        ok(Second != First, "the second pin reuses the first pin's handle %p\n", First);
    }

    ok(SetPinState(Wdmaud, First, KSSTATE_PAUSE), "first pin PAUSE after the second open failed with %lu\n", GetLastError());
    ok(SetPinState(Wdmaud, First, KSSTATE_STOP), "first pin STOP after the second open failed with %lu\n", GetLastError());
    ok(ClosePinHandle(Wdmaud, First), "closing the first pin failed with %lu\n", GetLastError());
    if (Second && Second != First)
        ok(ClosePinHandle(Wdmaud, Second), "closing the second pin failed with %lu\n", GetLastError());

    ok(OpenAndCloseRenderPin(Wdmaud, Format), "reopening the pin failed with %lu\n", GetLastError());
}

static BOOL CreateWellKnown(WELL_KNOWN_SID_TYPE Type, BYTE Buffer[SECURITY_MAX_SID_SIZE])
{
    DWORD Length = SECURITY_MAX_SID_SIZE;

    return CreateWellKnownSid(Type, NULL, Buffer, &Length);
}

static HANDLE CreateAudioServiceToken(void)
{
    BYTE Users[SECURITY_MAX_SID_SIZE], World[SECURITY_MAX_SID_SIZE];
    BYTE Restricted[SECURITY_MAX_SID_SIZE], Low[SECURITY_MAX_SID_SIZE];
    SID_AND_ATTRIBUTES Restricting[3];
    PSID_AND_ATTRIBUTES Disabled = NULL;
    TOKEN_MANDATORY_LABEL Label;
    PTOKEN_GROUPS Groups = NULL;
    HANDLE Base = NULL, Primary = NULL, Impersonation = NULL;
    DWORD Length = 0, DisableCount = 0, Index;

    if (!CreateWellKnown(WinBuiltinUsersSid, Users) ||
        !CreateWellKnown(WinWorldSid, World) ||
        !CreateWellKnown(WinRestrictedCodeSid, Restricted) ||
        !CreateWellKnown(WinLowLabelSid, Low))
        return NULL;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Base))
        return NULL;

    GetTokenInformation(Base, TokenGroups, NULL, 0, &Length);
    Groups = Length ? HeapAlloc(GetProcessHeap(), 0, Length) : NULL;
    if (!Groups || !GetTokenInformation(Base, TokenGroups, Groups, Length, &Length))
        goto Cleanup;

    Disabled = HeapAlloc(GetProcessHeap(), 0, Groups->GroupCount * sizeof(*Disabled));
    if (!Disabled)
        goto Cleanup;
    for (Index = 0; Index < Groups->GroupCount; ++Index)
    {
        PSID Sid = Groups->Groups[Index].Sid;

        if ((Groups->Groups[Index].Attributes & (SE_GROUP_INTEGRITY | SE_GROUP_LOGON_ID)) ||
            EqualSid(Sid, Users) || EqualSid(Sid, World))
            continue;
        Disabled[DisableCount].Sid = Sid;
        Disabled[DisableCount++].Attributes = 0;
    }

    Restricting[0].Sid = Users;
    Restricting[0].Attributes = 0;
    Restricting[1].Sid = World;
    Restricting[1].Attributes = 0;
    Restricting[2].Sid = Restricted;
    Restricting[2].Attributes = 0;

    if (!CreateRestrictedToken(Base, DISABLE_MAX_PRIVILEGE, DisableCount, Disabled,
                               0, NULL, ARRAYSIZE(Restricting), Restricting, &Primary))
        goto Cleanup;

    Label.Label.Sid = Low;
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    if (!SetTokenInformation(Primary, TokenIntegrityLevel, &Label,
                             sizeof(Label) + GetLengthSid(Low)))
        goto Cleanup;

    DuplicateTokenEx(Primary, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation,
                     TokenImpersonation, &Impersonation);

Cleanup:
    if (Primary) CloseHandle(Primary);
    if (Disabled) HeapFree(GetProcessHeap(), 0, Disabled);
    if (Groups) HeapFree(GetProcessHeap(), 0, Groups);
    CloseHandle(Base);
    return Impersonation;
}

static void TestExclusiveFormats(HANDLE Wdmaud)
{
    static const DWORD Rates[] = { 32000, 44100, 48000, 88200, 96000, 176400, 192000 };
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDevice *Device = NULL;
    IAudioClient *Client = NULL;
    WAVEFORMATEXTENSIBLE Format;
    WDMAUD_DEVICE_INFO Info;
    BOOL Opened, Accepted;
    ULONG Index, Count = 0;
    HRESULT hr, hrInit;

    hrInit = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                          (void **)&Enumerator);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
    if (SUCCEEDED(hr))
        hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&Client);
    ok(hr == S_OK, "The default render endpoint has no audio client: %#lx\n", hr);

    for (Index = 0; SUCCEEDED(hr) && Index < _countof(Rates); Index++)
    {
        ZeroMemory(&Format, sizeof(Format));
        Format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        Format.Format.nChannels = 2;
        Format.Format.nSamplesPerSec = Rates[Index];
        Format.Format.wBitsPerSample = 16;
        Format.Format.nBlockAlign = 4;
        Format.Format.nAvgBytesPerSec = 4 * Rates[Index];
        Format.Format.cbSize = sizeof(Format) - sizeof(Format.Format);
        Format.Samples.wValidBitsPerSample = 16;
        Format.dwChannelMask = KSAUDIO_SPEAKER_STEREO;
        Format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;

        Opened = OpenAndCloseRenderPin(Wdmaud, &Format);
        ZeroMemory(&Info, sizeof(Info));
        Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
        Info.u.WaveFormatExtensible = Format;
        Accepted = Ioctl(Wdmaud, IOCTL_QUERY_WAVE_FORMAT, &Info);
        ok(Accepted == Opened, "%lu Hz: the pin query says %d, opening says %d\n", Rates[Index], Accepted, Opened);
        hr = IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_EXCLUSIVE, &Format.Format, NULL);
        ok((hr == S_OK) == Opened, "%lu Hz: exclusive mode says %#lx, the pin opens %d\n", Rates[Index], hr, Opened);
        Count += Opened;
        hr = S_OK;
    }
    trace("The render pin opens %lu of %u rates\n", Count, (UINT)_countof(Rates));

    if (Client)
        IAudioClient_Release(Client);
    if (Device)
        IMMDevice_Release(Device);
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
    if (SUCCEEDED(hrInit))
        CoUninitialize();
}

START_TEST(wdmaudbroker)
{
    WDMAUD_DEVICE_INFO Info;
    WAVEFORMATEXTENSIBLE Format;
    HANDLE Wdmaud, Token;
    BOOL Opened;

    Wdmaud = OpenWdmaud();
    if (Wdmaud == INVALID_HANDLE_VALUE)
    {
        skip("No WDMAUD interface\n");
        return;
    }

    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    if (!Ioctl(Wdmaud, IOCTL_GETNUMDEVS_TYPE, &Info) || Info.DeviceCount == 0)
    {
        skip("No wave render device\n");
        CloseHandle(Wdmaud);
        return;
    }

    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    Info.DeviceIndex = 0;
    if (!Ioctl(Wdmaud, IOCTL_GETPREFERRED_WAVE_FORMAT, &Info))
    {
        skip("IOCTL_GETPREFERRED_WAVE_FORMAT failed with %lu\n", GetLastError());
        CloseHandle(Wdmaud);
        return;
    }
    Format = Info.u.WaveFormatExtensible;

    if (!OpenAndCloseRenderPin(Wdmaud, &Format))
    {
        skip("The render pin is not available, IOCTL_OPEN_WDMAUD failed with %lu\n", GetLastError());
        CloseHandle(Wdmaud);
        return;
    }

    TestSecondOpenKeepsFirst(Wdmaud, &Format);
    ZeroMemory(&Info, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    if (Ioctl(Wdmaud, IOCTL_GETNUMDEVS_TYPE, &Info) && Info.DeviceCount == 1)
        TestExclusiveFormats(Wdmaud);
    else
        skip("More than one render device\n");

    Token = CreateAudioServiceToken();
    ok(Token != NULL, "Creating the restricted token failed with %lu\n", GetLastError());
    if (Token && SetThreadToken(NULL, Token))
    {
        Opened = OpenAndCloseRenderPin(Wdmaud, &Format);
        ok(Opened, "IOCTL_OPEN_WDMAUD for a restricted low-integrity client failed with %lu\n",
           GetLastError());
        RevertToSelf();
    }
    else if (Token)
    {
        ok(0, "SetThreadToken failed with %lu\n", GetLastError());
    }

    if (Token)
        CloseHandle(Token);
    CloseHandle(Wdmaud);
}
