/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Volume change notifications between processes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <stdlib.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

#define MAX_RECORDS 64

static const GUID OtherContext = { 0x6f6dd2a1, 0x23b5, 0x4c0c, { 0x9a, 0x61, 0x0e, 0x3b, 0x5c, 0x1f, 0x27, 0x01 } };
static const GUID OwnContext = { 0x6f6dd2a1, 0x23b5, 0x4c0c, { 0x9a, 0x61, 0x0e, 0x3b, 0x5c, 0x1f, 0x27, 0x02 } };

struct record
{
    GUID Context;
    BOOL Muted;
    UINT Channels;
    float Master;
    DWORD Thread;
};

static struct record Records[MAX_RECORDS];
static LONG RecordCount;
static HANDLE OwnSeen;

static HRESULT WINAPI
Callback_QueryInterface(IAudioEndpointVolumeCallback *iface, REFIID riid, void **ppv)
{
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IAudioEndpointVolumeCallback))
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    *ppv = iface;
    return S_OK;
}

static ULONG WINAPI
Callback_AddRef(IAudioEndpointVolumeCallback *iface)
{
    return 2;
}

static ULONG WINAPI
Callback_Release(IAudioEndpointVolumeCallback *iface)
{
    return 1;
}

static HRESULT WINAPI
Callback_OnNotify(IAudioEndpointVolumeCallback *iface, AUDIO_VOLUME_NOTIFICATION_DATA *Data)
{
    LONG Index = InterlockedIncrement(&RecordCount) - 1;

    if (Index < MAX_RECORDS)
    {
        Records[Index].Context = Data->guidEventContext;
        Records[Index].Muted = Data->bMuted;
        Records[Index].Channels = Data->nChannels;
        Records[Index].Master = Data->fMasterVolume;
        Records[Index].Thread = GetCurrentThreadId();
    }
    if (IsEqualGUID(&Data->guidEventContext, &OwnContext))
        SetEvent(OwnSeen);
    return S_OK;
}

static IAudioEndpointVolumeCallbackVtbl CallbackVtbl =
{
    Callback_QueryInterface,
    Callback_AddRef,
    Callback_Release,
    Callback_OnNotify
};
static IAudioEndpointVolumeCallback Callback = { &CallbackVtbl };

static IAudioEndpointVolume *
OpenVolume(void)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IAudioEndpointVolume *Volume = NULL;
    IMMDevice *Device = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&Enumerator);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eMultimedia, &Device);
    if (SUCCEEDED(hr))
        hr = IMMDevice_Activate(Device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (void **)&Volume);
    ok(hr == S_OK, "no endpoint volume: 0x%08lx\n", hr);
    if (Device) IMMDevice_Release(Device);
    if (Enumerator) IMMDeviceEnumerator_Release(Enumerator);
    return Volume;
}

static VOID
SetFromAnotherProcess(UINT Percent, BOOL Mute)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    DWORD ExitCode = MAXDWORD;
    BOOL Created;

    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" volumenotify set %u %u", Path, Percent, Mute);
    Created = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Created, "cannot start the other process: %lu\n", GetLastError());
    if (!Created)
        return;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "the other process returned 0x%08lx\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static HRESULT
SetAsOtherProcess(UINT Percent, BOOL Mute)
{
    IAudioEndpointVolume *Volume = OpenVolume();
    HRESULT hr;

    if (!Volume)
        return E_FAIL;
    hr = IAudioEndpointVolume_SetMasterVolumeLevelScalar(Volume, Percent / 100.0f, &OtherContext);
    if (SUCCEEDED(hr))
        hr = IAudioEndpointVolume_SetMute(Volume, Mute, &OtherContext);
    IAudioEndpointVolume_Release(Volume);
    return FAILED(hr) ? hr : S_OK;
}

static UINT
Percent(float Level)
{
    return (UINT)(Level * 100.0f + 0.5f);
}

START_TEST(volumenotify)
{
    IAudioEndpointVolume *Volume;
    float SavedLevel = 0.0f;
    BOOL SavedMute = FALSE;
    UINT Channels = 0;
    LONG Count, i, Others = 0, Last = -1;
    char **argv;
    int argc;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    argc = winetest_get_mainargs(&argv);
    if (argc == 5 && !strcmp(argv[2], "set"))
        ExitProcess(SetAsOtherProcess(strtoul(argv[3], NULL, 10), strtoul(argv[4], NULL, 10) != 0));

    OwnSeen = CreateEventW(NULL, FALSE, FALSE, NULL);
    Volume = OpenVolume();
    if (!Volume)
        return;
    IAudioEndpointVolume_GetMasterVolumeLevelScalar(Volume, &SavedLevel);
    IAudioEndpointVolume_GetMute(Volume, &SavedMute);
    IAudioEndpointVolume_GetChannelCount(Volume, &Channels);
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Volume, 0.5f, NULL);
    IAudioEndpointVolume_SetMute(Volume, FALSE, NULL);

    hr = IAudioEndpointVolume_RegisterControlChangeNotify(Volume, &Callback);
    ok(hr == S_OK, "RegisterControlChangeNotify: 0x%08lx\n", hr);
    SetFromAnotherProcess(30, TRUE);

    /* Notifications arrive in the order of the changes, so nothing is still missing once this one is here */
    hr = IAudioEndpointVolume_SetMasterVolumeLevelScalar(Volume, 0.7f, &OwnContext);
    ok(hr == S_OK, "SetMasterVolumeLevelScalar: 0x%08lx\n", hr);
    WaitForSingleObject(OwnSeen, INFINITE);

    Count = min(RecordCount, MAX_RECORDS);
    for (i = 0; i < Count; ++i)
    {
        trace("%ld: %s %u%% muted %d, %u channels, on %s thread\n", i,
              IsEqualGUID(&Records[i].Context, &OtherContext) ? "other" : IsEqualGUID(&Records[i].Context, &OwnContext) ? "own" : "no context",
              Percent(Records[i].Master), Records[i].Muted, Records[i].Channels,
              Records[i].Thread == GetCurrentThreadId() ? "the calling" : "another");
        ok(Records[i].Channels == Channels, "notification %ld: %u channels, expected %u\n", i, Records[i].Channels, Channels);
        if (!IsEqualGUID(&Records[i].Context, &OtherContext))
            continue;
        Others++;
        Last = i;
    }
    ok(Others == 2, "%ld notifications of the other process's two changes\n", Others);
    if (Last >= 0)
    {
        ok(Percent(Records[Last].Master) == 30, "the other process's volume is %u%%\n", Percent(Records[Last].Master));
        ok(Records[Last].Muted == TRUE, "the other process's mute is %d\n", Records[Last].Muted);
    }

    hr = IAudioEndpointVolume_UnregisterControlChangeNotify(Volume, &Callback);
    ok(hr == S_OK, "UnregisterControlChangeNotify: 0x%08lx\n", hr);
    Count = RecordCount;
    SetFromAnotherProcess(40, FALSE);
    ok(RecordCount == Count, "%ld notifications after unregistering\n", RecordCount - Count);

    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Volume, SavedLevel, NULL);
    IAudioEndpointVolume_SetMute(Volume, SavedMute, NULL);
    IAudioEndpointVolume_Release(Volume);
    CloseHandle(OwnSeen);
    CoUninitialize();
}
