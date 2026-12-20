/*
 * PROJECT:     LiberNT Volume Mixer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds the default sound device and the sessions that play on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "sessions.h"

#include <stdlib.h>
#include <wchar.h>
#include <winver.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <propsys.h>
#include <devpkey.h>

#include "resource.h"

static VOID
ReadDeviceName(_In_ IPropertyStore *Properties, _In_ const DEVPROPKEY *Key, _Out_writes_(Count) PWSTR Name, _In_ ULONG Count)
{
    PROPVARIANT Value;

    Name[0] = UNICODE_NULL;
    PropVariantInit(&Value);
    if (SUCCEEDED(IPropertyStore_GetValue(Properties, (const PROPERTYKEY *)Key, &Value)) && Value.vt == VT_LPWSTR && Value.pwszVal)
        lstrcpynW(Name, Value.pwszVal, Count);
    PropVariantClear(&Value);
}

HRESULT
DeviceOpen(_Out_ PMIXER_DEVICE Device)
{
    IPropertyStore *Properties;
    HRESULT Result;

    ZeroMemory(Device, sizeof(*Device));
    Result = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                              (PVOID *)&Device->Enumerator);
    if (SUCCEEDED(Result))
        Result = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Device->Enumerator, eRender, eConsole, &Device->Device);
    if (SUCCEEDED(Result))
        Result = IMMDevice_GetId(Device->Device, &Device->Id);
    if (SUCCEEDED(Result))
        Result = IMMDevice_Activate(Device->Device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL,
                                    (PVOID *)&Device->Volume);
    if (SUCCEEDED(Result))
        Result = IMMDevice_Activate(Device->Device, &IID_IAudioSessionManager2, CLSCTX_INPROC_SERVER, NULL,
                                    (PVOID *)&Device->Manager);
    if (FAILED(Result))
    {
        DeviceClose(Device);
        return Result;
    }
    if (FAILED(IMMDevice_Activate(Device->Device, &IID_IAudioMeterInformation, CLSCTX_INPROC_SERVER, NULL,
                                  (PVOID *)&Device->Meter)))
        Device->Meter = NULL;
    if (SUCCEEDED(IMMDevice_OpenPropertyStore(Device->Device, STGM_READ, &Properties)))
    {
        ReadDeviceName(Properties, &DEVPKEY_Device_FriendlyName, Device->FriendlyName, ARRAYSIZE(Device->FriendlyName));
        ReadDeviceName(Properties, &DEVPKEY_Device_DeviceDesc, Device->ShortName, ARRAYSIZE(Device->ShortName));
        IPropertyStore_Release(Properties);
    }
    if (!Device->ShortName[0])
        lstrcpynW(Device->ShortName, Device->FriendlyName, ARRAYSIZE(Device->ShortName));
    return S_OK;
}

BOOL
DeviceIsCurrent(_In_ const MIXER_DEVICE *Device)
{
    IMMDeviceEnumerator *Enumerator = Device->Enumerator;
    IMMDevice *Default;
    PWSTR Id = NULL;
    BOOL Same;

    if (!Enumerator)
        return FALSE;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Default)))
        return FALSE;
    Same = SUCCEEDED(IMMDevice_GetId(Default, &Id)) && !wcscmp(Id, Device->Id);
    CoTaskMemFree(Id);
    IMMDevice_Release(Default);
    return Same;
}

VOID
DeviceClose(_Inout_ PMIXER_DEVICE Device)
{
    if (Device->Manager)
        IAudioSessionManager2_Release(Device->Manager);
    if (Device->Meter)
        IAudioMeterInformation_Release(Device->Meter);
    if (Device->Volume)
        IAudioEndpointVolume_Release(Device->Volume);
    if (Device->Device)
        IMMDevice_Release(Device->Device);
    if (Device->Enumerator)
        IMMDeviceEnumerator_Release(Device->Enumerator);
    CoTaskMemFree(Device->Id);
    ZeroMemory(Device, sizeof(*Device));
}

static BOOL
OpenSession(_In_ IAudioSessionEnumerator *Enumerator, _In_ int Index, _Out_ PMIXER_SESSION Session)
{
    IAudioSessionControl *Control;
    AudioSessionState State;

    ZeroMemory(Session, sizeof(*Session));
    if (FAILED(IAudioSessionEnumerator_GetSession(Enumerator, Index, &Control)))
        return FALSE;
    if (FAILED(IAudioSessionControl_QueryInterface(Control, &IID_IAudioSessionControl2, (PVOID *)&Session->Control)))
        Session->Control = NULL;
    if (FAILED(IAudioSessionControl_QueryInterface(Control, &IID_ISimpleAudioVolume, (PVOID *)&Session->Volume)))
        Session->Volume = NULL;
    if (FAILED(IAudioSessionControl_QueryInterface(Control, &IID_IAudioMeterInformation, (PVOID *)&Session->Meter)))
        Session->Meter = NULL;
    IAudioSessionControl_Release(Control);
    if (!Session->Control || !Session->Volume || FAILED(IAudioSessionControl2_GetState(Session->Control, &State)) ||
        State == AudioSessionStateExpired)
    {
        SessionRelease(Session);
        return FALSE;
    }
    Session->SystemSounds = IAudioSessionControl2_IsSystemSoundsSession(Session->Control) == S_OK;
    if (!Session->SystemSounds && FAILED(IAudioSessionControl2_GetProcessId(Session->Control, &Session->Process)))
        Session->Process = 0;
    return TRUE;
}

ULONG
SessionsCollect(_In_ const MIXER_DEVICE *Device, _Outptr_result_maybenull_ PMIXER_SESSION *Sessions)
{
    IAudioSessionEnumerator *Enumerator;
    ULONG Found = 0;
    int Count, Index;

    *Sessions = NULL;
    if (FAILED(IAudioSessionManager2_GetSessionEnumerator(Device->Manager, &Enumerator)))
        return 0;
    if (SUCCEEDED(IAudioSessionEnumerator_GetCount(Enumerator, &Count)) && Count > 0)
        *Sessions = calloc(Count, sizeof(**Sessions));
    if (*Sessions)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            if (OpenSession(Enumerator, Index, &(*Sessions)[Found]))
                ++Found;
        }
    }
    IAudioSessionEnumerator_Release(Enumerator);
    return Found;
}

VOID
SessionRelease(_Inout_ PMIXER_SESSION Session)
{
    if (Session->Meter)
        IAudioMeterInformation_Release(Session->Meter);
    if (Session->Volume)
        ISimpleAudioVolume_Release(Session->Volume);
    if (Session->Control)
        IAudioSessionControl2_Release(Session->Control);
    ZeroMemory(Session, sizeof(*Session));
}

static BOOL
GetProgramPath(_In_ DWORD Process, _Out_writes_(Count) PWSTR Path, _In_ DWORD Count)
{
    HANDLE Handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Process);
    BOOL Success;

    Path[0] = UNICODE_NULL;
    if (!Handle)
        return FALSE;
    Success = QueryFullProcessImageNameW(Handle, 0, Path, &Count);
    CloseHandle(Handle);
    return Success;
}

static BOOL
ReadDescription(_In_ PCWSTR Path, _Out_writes_(Count) PWSTR Name, _In_ ULONG Count)
{
    struct { WORD Language; WORD CodePage; } *Translation;
    DWORD Handle, Size = GetFileVersionInfoSizeW(Path, &Handle);
    PVOID Version = Size ? malloc(Size) : NULL;
    WCHAR Block[64];
    PWSTR Text;
    UINT Length;

    Name[0] = UNICODE_NULL;
    if (Version && GetFileVersionInfoW(Path, 0, Size, Version) &&
        VerQueryValueW(Version, L"\\VarFileInfo\\Translation", (PVOID *)&Translation, &Length) &&
        Length >= sizeof(*Translation))
    {
        _snwprintf(Block, ARRAYSIZE(Block), L"\\StringFileInfo\\%04x%04x\\FileDescription", Translation->Language,
                   Translation->CodePage);
        if (VerQueryValueW(Version, Block, (PVOID *)&Text, &Length) && Length)
            lstrcpynW(Name, Text, Count);
    }
    free(Version);
    return Name[0] != UNICODE_NULL;
}

VOID
SessionGetName(_In_ const MIXER_SESSION *Session, _Out_writes_(Count) PWSTR Name, _In_ ULONG Count)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    WCHAR Path[MAX_PATH];
    PWSTR Text = NULL;

    Name[0] = UNICODE_NULL;
    if (SUCCEEDED(IAudioSessionControl2_GetDisplayName(Session->Control, &Text)) && Text && Text[0] &&
        (Text[0] != L'@' || FAILED(SHLoadIndirectString(Text, Name, Count, NULL))))
        lstrcpynW(Name, Text[0] == L'@' ? L"" : Text, Count);
    CoTaskMemFree(Text);
    if (Name[0])
        return;
    if (Session->SystemSounds)
        LoadStringW(Instance, IDS_SYSTEM_SOUND, Name, Count);
    else if (!GetProgramPath(Session->Process, Path, ARRAYSIZE(Path)))
        LoadStringW(Instance, IDS_NO_NAME, Name, Count);
    else if (!ReadDescription(Path, Name, Count))
    {
        PathStripPathW(Path);
        PathRemoveExtensionW(Path);
        lstrcpynW(Name, Path, Count);
    }
}

HICON
SessionLoadIcon(_In_ const MIXER_SESSION *Session, _In_ int Size)
{
    WCHAR Path[MAX_PATH], Full[MAX_PATH];
    HICON Icon = NULL;
    PWSTR Text = NULL;
    int Index;

    if (SUCCEEDED(IAudioSessionControl2_GetIconPath(Session->Control, &Text)) && Text && Text[0])
    {
        lstrcpynW(Path, Text[0] == L'@' ? Text + 1 : Text, ARRAYSIZE(Path));
        Index = PathParseIconLocationW(Path);
        if (ExpandEnvironmentStringsW(Path, Full, ARRAYSIZE(Full)))
            PrivateExtractIconsW(Full, Index, Size, Size, &Icon, NULL, 1, 0);
    }
    CoTaskMemFree(Text);
    if (!Icon && !Session->SystemSounds && GetProgramPath(Session->Process, Full, ARRAYSIZE(Full)))
        PrivateExtractIconsW(Full, 0, Size, Size, &Icon, NULL, 1, 0);
    if (!Icon)
        Icon = LoadImageW(Session->SystemSounds ? GetModuleHandleW(NULL) : NULL,
                          Session->SystemSounds ? MAKEINTRESOURCEW(IDI_MAIN) : IDI_APPLICATION, IMAGE_ICON, Size, Size,
                          LR_SHARED);
    return Icon;
}
