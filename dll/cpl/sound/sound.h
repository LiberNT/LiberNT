/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations of the panel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <cpl.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ks.h>
#include <ksmedia.h>
#include <devicetopology.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <algorithm>
#include <string>
#include <vector>
#include <libernt/mmdevdefault.h>
#include <libernt/reference.h>
#include <shellframe.h>
#include "resource.h"

extern HINSTANCE Instance;

std::wstring LoadText(_In_ UINT Id);
std::wstring ReadText(_In_ IPropertyStore *Store, _In_ const PROPERTYKEY &Key);

/* Pages of the panel; each needs COM on its thread */
INT_PTR CALLBACK PlaybackPage(_In_ HWND Dialog, _In_ UINT Message, _In_ WPARAM Parameter, _In_ LPARAM Data);
INT_PTR CALLBACK RecordingPage(_In_ HWND Dialog, _In_ UINT Message, _In_ WPARAM Parameter, _In_ LPARAM Data);
INT_PTR CALLBACK SchemePage(_In_ HWND Dialog, _In_ UINT Message, _In_ WPARAM Parameter, _In_ LPARAM Data);
INT_PTR CALLBACK CommunicationsPage(_In_ HWND Dialog, _In_ UINT Message, _In_ WPARAM Parameter, _In_ LPARAM Data);

/* Where the user's choice of a device is kept, and the parts of its name */
BOOL SetDefaultDevice(_In_ EDataFlow Flow, _In_ BOOL Communications, _In_ LPCWSTR Id);
HICON DeviceIcon(_In_opt_ IPropertyStore *Store, _In_ EDataFlow Flow, _In_ int Size, _In_ COLORREF Color);

typedef struct _PROPERTIES
{
    Reference<IMMDevice> Device;
    EDataFlow Flow;
    DWORD State;
    std::wstring Id;
    std::wstring Name;
    std::wstring Adapter;
    std::wstring IconPath;
    HICON Icon;
    Reference<IAudioEndpointVolume> Volume;
    Reference<IAudioEndpointVolumeCallback> Sink;
    std::vector<WAVEFORMATEXTENSIBLE> Formats;
} PROPERTIES;

/* Shows the properties of one device */
void ShowDevice(_In_ HWND Parent, _In_ IMMDevice *Device, _In_ EDataFlow Flow);
INT_PTR CALLBACK EffectsPage(_In_ HWND Dialog, _In_ UINT Message, _In_ WPARAM Parameter, _In_ LPARAM Data);
INT_PTR CALLBACK ListenPage(_In_ HWND Dialog, _In_ UINT Message, _In_ WPARAM Parameter, _In_ LPARAM Data);
PROPERTIES *PropertiesOf(_In_ HWND Dialog, _In_ UINT Message, _In_ LPARAM Data);

void ConfigureSpeakers(_In_ HWND Parent, _In_ IMMDevice *Device);

void ReadFormats(_In_ IMMDevice *Device, _In_ WORD Channels, _Out_ std::vector<WAVEFORMATEXTENSIBLE> *Formats);
DWORD SpeakerMask(_In_ WORD Channels);
BOOL ReadDeviceFormat(_In_ IMMDevice *Device, _In_ LPCWSTR Id, _Out_ WAVEFORMATEXTENSIBLE *Format);

BOOL PlayTest(_In_ IMMDevice *Device);
void StopTest(void);
UINT TestLength(void);

HRESULT WriteProperty(_In_ IMMDevice *Device, _In_ const PROPERTYKEY &Key, _In_ const PROPVARIANT &Value);
HRESULT WriteText(_In_ IMMDevice *Device, _In_ const PROPERTYKEY &Key, _In_ LPCWSTR Text);
HRESULT WriteNumber(_In_ IMMDevice *Device, _In_ const PROPERTYKEY &Key, _In_ ULONG Number);
HRESULT WriteBool(_In_ IMMDevice *Device, _In_ const PROPERTYKEY &Key, _In_ BOOL Set);
ULONG ReadNumber(_In_opt_ IPropertyStore *Store, _In_ const PROPERTYKEY &Key, _In_ ULONG Default);
HRESULT EnableDevice(_In_ LPCWSTR Id, _In_ EDataFlow Flow, _In_ BOOL Enable);
BOOL AreEffectsOff(_In_ LPCWSTR Id, _In_ EDataFlow Flow);
HRESULT SetEffectsOff(_In_ LPCWSTR Id, _In_ EDataFlow Flow, _In_ BOOL Off);
void ReportFailure(_In_ HWND Dialog, _In_ HRESULT Result);
