/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the wave volume and the mixer change the session of the process and leave the endpoint alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <math.h>

#define DESTINATION 0xFFFF0000
#define MAPPER ((HWAVEOUT)(UINT_PTR)WAVE_MAPPER)

typedef struct _LINE
{
    DWORD Id, Source, Component, Connections, TargetType;
    BOOL HasTarget;
    const char *ShortName, *Name;
} LINE;

static const LINE PlaybackLines[] =
{
    { DESTINATION, 0xFFFFFFFF, MIXERLINE_COMPONENTTYPE_DST_SPEAKERS, 2, MIXERLINE_TARGETTYPE_UNDEFINED, FALSE, "Volume", "Master Volume" },
    { 0, 0, MIXERLINE_COMPONENTTYPE_SRC_COMPACTDISC, 0, MIXERLINE_TARGETTYPE_UNDEFINED, TRUE, "CDAudio", "CD Audio" },
    { 0x10000, 1, MIXERLINE_COMPONENTTYPE_SRC_WAVEOUT, 0, MIXERLINE_TARGETTYPE_WAVEOUT, TRUE, "Volume", "Master Volume" },
};

static ISimpleAudioVolume *Session;
static IAudioEndpointVolume *Endpoint;

static BOOL
OpenVolumes(void)
{
    IMMDeviceEnumerator *Enumerator;
    IAudioSessionManager *Manager;
    IMMDevice *Device;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                          (void **)&Enumerator);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
    IMMDeviceEnumerator_Release(Enumerator);
    if (FAILED(hr))
        return FALSE;

    hr = IMMDevice_Activate(Device, &IID_IAudioSessionManager, CLSCTX_INPROC_SERVER, NULL, (void **)&Manager);
    ok(hr == S_OK, "The session manager returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IAudioSessionManager_GetSimpleAudioVolume(Manager, NULL, FALSE, &Session);
        ok(hr == S_OK, "GetSimpleAudioVolume returned 0x%lx\n", hr);
        IAudioSessionManager_Release(Manager);
    }
    hr = IMMDevice_Activate(Device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (void **)&Endpoint);
    ok(hr == S_OK, "The endpoint volume returned 0x%lx\n", hr);
    IMMDevice_Release(Device);
    return Session && Endpoint;
}

static void
CheckVolume_(unsigned int Line, DWORD Expected, HWAVEOUT First, HWAVEOUT Second)
{
    HWAVEOUT Handles[] = { (HWAVEOUT)0, MAPPER, First, Second };
    float Master = -1.0f;
    unsigned int Index;
    MMRESULT Result;
    DWORD Volume;

    for (Index = 0; Index < ARRAYSIZE(Handles); Index++)
    {
        if (Index > 1 && !Handles[Index])
            continue;
        Volume = 0xDEADBEEF;
        Result = waveOutGetVolume(Handles[Index], &Volume);
        ok_(__FILE__, Line)(Result == MMSYSERR_NOERROR && Volume == Expected,
                            "handle %u: result %u, volume 0x%lx, expected 0x%lx\n", Index, Result, Volume, Expected);
    }
    ISimpleAudioVolume_GetMasterVolume(Session, &Master);
    ok_(__FILE__, Line)(fabs(Master - max(LOWORD(Expected), HIWORD(Expected)) / 65535.0) < 0.0001,
                        "The session volume is %f\n", Master);
}
#define CheckVolume(Expected, First, Second) CheckVolume_(__LINE__, Expected, First, Second)

static void
TestWaveVolume(void)
{
    WAVEFORMATEX Stereo = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    WAVEFORMATEX Mono = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };
    HWAVEOUT First, Second, Missing = (HWAVEOUT)(UINT_PTR)waveOutGetNumDevs();
    MMRESULT Result;
    DWORD Volume;

    ISimpleAudioVolume_SetMasterVolume(Session, 1.0f, NULL);
    Result = waveOutSetVolume((HWAVEOUT)0, 0xFFFFFFFF);
    ok(Result == MMSYSERR_NOERROR, "The result is %u\n", Result);
    CheckVolume(0xFFFFFFFF, NULL, NULL);

    ok_int(waveOutGetVolume(Missing, &Volume), MMSYSERR_BADDEVICEID);
    ok_int(waveOutSetVolume(Missing, 0x1234), MMSYSERR_BADDEVICEID);
    ok_int(waveOutGetVolume((HWAVEOUT)0, NULL), MMSYSERR_INVALPARAM);
    ok_int(waveOutGetVolume(Missing, NULL), MMSYSERR_INVALPARAM);

    ok_int(waveOutSetVolume((HWAVEOUT)0, 0x40008000), MMSYSERR_NOERROR);
    CheckVolume(0x40008000, NULL, NULL);

    ok_int(waveOutOpen(&First, 0, &Stereo, 0, 0, CALLBACK_NULL), MMSYSERR_NOERROR);
    CheckVolume(0x40008000, First, NULL);
    ok_int(waveOutSetVolume(First, 0x20003000), MMSYSERR_NOERROR);
    CheckVolume(0x20003000, First, NULL);
    ok_int(waveOutOpen(&Second, WAVE_MAPPER, &Mono, 0, 0, CALLBACK_NULL), MMSYSERR_NOERROR);
    CheckVolume(0x20003000, First, Second);
    ok_int(waveOutSetVolume(Second, 0x7000), MMSYSERR_NOERROR);
    CheckVolume(0x7000, First, Second);
    ok_int(waveOutSetVolume((HWAVEOUT)0, 0xC0001000), MMSYSERR_NOERROR);
    CheckVolume(0xC0001000, First, Second);
    ok_int(waveOutSetVolume(MAPPER, 0x55555555), MMSYSERR_NOERROR);
    CheckVolume(0x55555555, First, Second);

    ISimpleAudioVolume_SetMasterVolume(Session, 0.25f, NULL);
    CheckVolume(0x3FFF3FFF, First, Second);
    ISimpleAudioVolume_SetMute(Session, TRUE, NULL);
    CheckVolume(0x3FFF3FFF, First, Second);
    ISimpleAudioVolume_SetMute(Session, FALSE, NULL);

    ok_int(waveOutClose(First), MMSYSERR_NOERROR);
    ok_int(waveOutClose(Second), MMSYSERR_NOERROR);
    CheckVolume(0x3FFF3FFF, NULL, NULL);
    ok_int(waveOutSetVolume(First, 1), MMSYSERR_BADDEVICEID);
    ok_int(waveOutSetVolume((HWAVEOUT)0, 0), MMSYSERR_NOERROR);
    CheckVolume(0, NULL, NULL);
    ok_int(waveOutSetVolume((HWAVEOUT)0, 0xFFFFFFFF), MMSYSERR_NOERROR);
    CheckVolume(0xFFFFFFFF, NULL, NULL);
}

static void
TestLines(void)
{
    MIXERLINECONTROLSA Controls = { sizeof(Controls) };
    MIXERCONTROLA Items[2];
    MIXERLINEA Line, Found;
    unsigned int Index;
    MIXERCAPSA Caps;
    MMRESULT Result;

    ok_int(mixerGetDevCapsA(0, &Caps, sizeof(Caps)), MMSYSERR_NOERROR);
    ok(Caps.wMid == MM_MICROSOFT && Caps.wPid == 0xFFFF && !Caps.vDriverVersion && Caps.cDestinations == 1,
       "Caps are %u %u %x %lu\n", Caps.wMid, Caps.wPid, Caps.vDriverVersion, Caps.cDestinations);

    Controls.cbmxctrl = sizeof(Items[0]);
    Controls.pamxctrl = Items;
    for (Index = 0; Index < ARRAYSIZE(PlaybackLines); Index++)
    {
        const LINE *Expected = &PlaybackLines[Index];

        ZeroMemory(&Line, sizeof(Line));
        Line.cbStruct = sizeof(Line);
        Line.dwLineID = Expected->Id;
        Result = mixerGetLineInfoA((HMIXEROBJ)0, &Line, MIXER_GETLINEINFOF_LINEID);
        ok(Result == MMSYSERR_NOERROR, "Line %u: the result is %u\n", Index, Result);
        ok(Line.dwSource == Expected->Source && !Line.dwDestination, "Line %u: source 0x%lx, destination 0x%lx\n",
           Index, Line.dwSource, Line.dwDestination);
        ok(Line.dwComponentType == Expected->Component, "Line %u: component 0x%lx\n", Index, Line.dwComponentType);
        ok(Line.cChannels == 1 && Line.cControls == 2 && Line.cConnections == Expected->Connections,
           "Line %u: %lu channels, %lu controls, %lu connections\n",
           Index, Line.cChannels, Line.cControls, Line.cConnections);
        ok(Line.Target.dwType == Expected->TargetType && Line.Target.wPid == 0xFFFF &&
           Line.Target.wMid == (Expected->HasTarget ? MM_MICROSOFT : 0xFFFF) &&
           !strcmp(Line.Target.szPname, Expected->HasTarget ? Caps.szPname : ""),
           "Line %u: target %lu %u %u [%s]\n",
           Index, Line.Target.dwType, Line.Target.wMid, Line.Target.wPid, Line.Target.szPname);
        ok(!strcmp(Line.szShortName, Expected->ShortName) && !strcmp(Line.szName, Expected->Name),
           "Line %u: the names are [%s] [%s]\n", Index, Line.szShortName, Line.szName);

        ZeroMemory(&Found, sizeof(Found));
        Found.cbStruct = sizeof(Found);
        Found.dwComponentType = Expected->Component;
        Result = mixerGetLineInfoA((HMIXEROBJ)0, &Found, MIXER_GETLINEINFOF_COMPONENTTYPE);
        ok(Result == MMSYSERR_NOERROR && Found.dwLineID == Expected->Id, "Line %u: component search %u, 0x%lx\n",
           Index, Result, Found.dwLineID);
        if (Expected->HasTarget)
        {
            ZeroMemory(&Found, sizeof(Found));
            Found.cbStruct = sizeof(Found);
            Found.Target = Line.Target;
            Result = mixerGetLineInfoA((HMIXEROBJ)0, &Found, MIXER_GETLINEINFOF_TARGETTYPE);
            ok(Result == MMSYSERR_NOERROR && Found.dwLineID == Expected->Id, "Line %u: target search %u, 0x%lx\n",
               Index, Result, Found.dwLineID);
        }

        Controls.dwLineID = Expected->Id;
        Controls.cControls = 2;
        Result = mixerGetLineControlsA((HMIXEROBJ)0, &Controls, MIXER_GETLINECONTROLSF_ALL);
        ok(Result == MMSYSERR_NOERROR, "Line %u: the controls returned %u\n", Index, Result);
        ok(Items[0].dwControlID == 2 * Index + 1 && Items[0].dwControlType == MIXERCONTROL_CONTROLTYPE_MUTE,
           "Line %u: the first control is %lu 0x%lx\n", Index, Items[0].dwControlID, Items[0].dwControlType);
        ok(Items[1].dwControlID == 2 * Index + 2 && Items[1].dwControlType == MIXERCONTROL_CONTROLTYPE_VOLUME,
           "Line %u: the second control is %lu 0x%lx\n", Index, Items[1].dwControlID, Items[1].dwControlType);

        Controls.dwLineID = 0x20000;
        Controls.dwControlID = 2 * Index + 2;
        Controls.cControls = 1;
        Result = mixerGetLineControlsA((HMIXEROBJ)0, &Controls, MIXER_GETLINECONTROLSF_ONEBYID);
        ok(Result == MMSYSERR_NOERROR && Controls.dwLineID == Expected->Id && Items[0].dwControlID == 2 * Index + 2,
           "Line %u: control search %u, line 0x%lx, control %lu\n",
           Index, Result, Controls.dwLineID, Items[0].dwControlID);
        Controls.dwControlType = MIXERCONTROL_CONTROLTYPE_MUTE;
        Result = mixerGetLineControlsA((HMIXEROBJ)0, &Controls, MIXER_GETLINECONTROLSF_ONEBYTYPE);
        ok(Result == MMSYSERR_NOERROR && Items[0].dwControlID == 2 * Index + 1, "Line %u: type search %u, %lu\n",
           Index, Result, Items[0].dwControlID);
        Controls.dwControlType = MIXERCONTROL_CONTROLTYPE_BASS;
        ok_int(mixerGetLineControlsA((HMIXEROBJ)0, &Controls, MIXER_GETLINECONTROLSF_ONEBYTYPE), MIXERR_INVALCONTROL);
    }

    Controls.dwLineID = 0x20000;
    Controls.cControls = 2;
    ok_int(mixerGetLineControlsA((HMIXEROBJ)0, &Controls, MIXER_GETLINECONTROLSF_ALL), MIXERR_INVALLINE);
    for (Index = 0; Index < 8; Index += 7)
    {
        Controls.dwControlID = Index;
        Controls.cControls = 1;
        ok_int(mixerGetLineControlsA((HMIXEROBJ)0, &Controls, MIXER_GETLINECONTROLSF_ONEBYID), MIXERR_INVALCONTROL);
    }
}

static void
TestControls(void)
{
    MIXERCONTROLDETAILS Details = { sizeof(Details) };
    BOOL SessionMute, EndpointMute, OldMute = FALSE;
    float Level, OldLevel = 0.0f;
    unsigned int Control;
    DWORD Values[2], Volume;

    IAudioEndpointVolume_GetMasterVolumeLevelScalar(Endpoint, &OldLevel);
    IAudioEndpointVolume_GetMute(Endpoint, &OldMute);
    Details.cbDetails = sizeof(DWORD);
    Details.paDetails = Values;

    for (Control = 1; Control <= 6; Control++)
    {
        Details.dwControlID = Control;
        Details.cChannels = 0;
        ok_int(mixerGetControlDetailsA((HMIXEROBJ)0, &Details, 0), MMSYSERR_INVALPARAM);
        Details.cChannels = 1;
        if (Control & 1)
        {
            Values[0] = TRUE;
            ok_int(mixerSetControlDetails((HMIXEROBJ)0, &Details, 0), MMSYSERR_NOERROR);
            SessionMute = EndpointMute = 9;
            ISimpleAudioVolume_GetMute(Session, &SessionMute);
            IAudioEndpointVolume_GetMute(Endpoint, &EndpointMute);
            ok(SessionMute == TRUE, "Control %u: the session is not mute\n", Control);
            ok(EndpointMute == OldMute, "Control %u: the endpoint changed its mute state\n", Control);
            Values[0] = 9;
            ok_int(mixerGetControlDetailsA((HMIXEROBJ)0, &Details, 0), MMSYSERR_NOERROR);
            ok(Values[0] == TRUE, "Control %u: the value is %lu\n", Control, Values[0]);
            Values[0] = FALSE;
            ok_int(mixerSetControlDetails((HMIXEROBJ)0, &Details, 0), MMSYSERR_NOERROR);
            Details.cChannels = 2;
            ok_int(mixerGetControlDetailsA((HMIXEROBJ)0, &Details, 0), MMSYSERR_INVALPARAM);
        }
        else
        {
            Values[0] = 0x4000;
            ok_int(mixerSetControlDetails((HMIXEROBJ)0, &Details, 0), MMSYSERR_NOERROR);
            CheckVolume(0x40004000, NULL, NULL);
            IAudioEndpointVolume_GetMasterVolumeLevelScalar(Endpoint, &Level);
            ok(Level == OldLevel, "Control %u: the endpoint went from %f to %f\n", Control, OldLevel, Level);

            Details.cChannels = 2;
            Values[0] = 0x4000;
            Values[1] = 0x8000;
            ok_int(mixerSetControlDetails((HMIXEROBJ)0, &Details, 0), MMSYSERR_NOERROR);
            CheckVolume(0x80004000, NULL, NULL);
            Values[0] = Values[1] = 9;
            ok_int(mixerGetControlDetailsA((HMIXEROBJ)0, &Details, 0), MMSYSERR_NOERROR);
            ok(Values[0] == 0x4000 && Values[1] == 0x8000, "Control %u: the values are 0x%lx 0x%lx\n",
               Control, Values[0], Values[1]);
        }
        ok_int(waveOutSetVolume((HWAVEOUT)0, 0xFFFFFFFF), MMSYSERR_NOERROR);
    }
    for (Control = 0; Control < 8; Control += 7)
    {
        Details.dwControlID = Control;
        Details.cChannels = 1;
        ok_int(mixerGetControlDetailsA((HMIXEROBJ)0, &Details, 0), MIXERR_INVALCONTROL);
    }
    ok_int(waveOutGetVolume((HWAVEOUT)0, &Volume), MMSYSERR_NOERROR);

    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Endpoint, OldLevel, NULL);
    IAudioEndpointVolume_SetMute(Endpoint, OldMute, NULL);
}

static void
TestCaps(void)
{
    WAVEOUTCAPSA Caps;
    WAVEINCAPSA InCaps;

    ok_int(waveOutGetDevCapsA(0, &Caps, sizeof(Caps)), MMSYSERR_NOERROR);
    ok(Caps.wMid == MM_MICROSOFT && Caps.wPid == 0xFFFF && !Caps.vDriverVersion, "Device: %u %u %x\n",
       Caps.wMid, Caps.wPid, Caps.vDriverVersion);
    ok_int(waveOutGetDevCapsA(WAVE_MAPPER, &Caps, sizeof(Caps)), MMSYSERR_NOERROR);
    ok(Caps.wMid == MM_MICROSOFT && Caps.wPid == MM_WAVE_MAPPER && Caps.vDriverVersion == 0x500 &&
       Caps.dwFormats == 0xFFFFF, "Mapper: %u %u %x 0x%lx\n",
       Caps.wMid, Caps.wPid, Caps.vDriverVersion, Caps.dwFormats);
    if (waveInGetNumDevs())
    {
        ok_int(waveInGetDevCapsA(WAVE_MAPPER, &InCaps, sizeof(InCaps)), MMSYSERR_NOERROR);
        ok(InCaps.wMid == MM_MICROSOFT && InCaps.wPid == MM_WAVE_MAPPER && InCaps.vDriverVersion == 0x500 &&
           InCaps.dwFormats == 0xFFFFF, "Input mapper: %u %u %x 0x%lx\n",
           InCaps.wMid, InCaps.wPid, InCaps.vDriverVersion, InCaps.dwFormats);
    }
}

static void
TestAux(void)
{
    DWORD Volume = 0;

    ok_int(auxGetNumDevs(), 0);
    ok_int(auxGetVolume(0, &Volume), MMSYSERR_BADDEVICEID);
    ok_int(auxSetVolume(0, 0xFFFFFFFF), MMSYSERR_BADDEVICEID);
}

START_TEST(volume)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (!waveOutGetNumDevs() || !OpenVolumes())
    {
        skip("There is no playback device\n");
        return;
    }
    TestCaps();
    TestWaveVolume();
    TestLines();
    TestControls();
    TestAux();
    IAudioEndpointVolume_Release(Endpoint);
    ISimpleAudioVolume_Release(Session);
    CoUninitialize();
}
