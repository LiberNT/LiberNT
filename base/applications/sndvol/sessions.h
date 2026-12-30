/*
 * PROJECT:     LiberNT Volume Mixer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sound device and application sessions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <audiopolicy.h>

typedef struct _MIXER_DEVICE
{
    IMMDeviceEnumerator *Enumerator;
    IMMDevice *Device;
    IAudioEndpointVolume *Volume;
    IAudioMeterInformation *Meter;
    IAudioSessionManager2 *Manager;
    PWSTR Id;
    WCHAR FriendlyName[256];
    WCHAR ShortName[128];
} MIXER_DEVICE, *PMIXER_DEVICE;

typedef struct _MIXER_SESSION
{
    IAudioSessionControl2 *Control;
    ISimpleAudioVolume *Volume;
    IAudioMeterInformation *Meter;
    BOOL SystemSounds;
    DWORD Process;
} MIXER_SESSION, *PMIXER_SESSION;

HRESULT DeviceOpen(_Out_ PMIXER_DEVICE Device);
BOOL DeviceIsCurrent(_In_ const MIXER_DEVICE *Device);
VOID DeviceClose(_Inout_ PMIXER_DEVICE Device);

ULONG SessionsCollect(_In_ const MIXER_DEVICE *Device, _Outptr_result_maybenull_ PMIXER_SESSION *Sessions);
VOID SessionRelease(_Inout_ PMIXER_SESSION Session);
VOID SessionGetName(_In_ const MIXER_SESSION *Session, _Out_writes_(Count) PWSTR Name, _In_ ULONG Count);
HICON SessionLoadIcon(_In_ const MIXER_SESSION *Session, _In_ int Size);
