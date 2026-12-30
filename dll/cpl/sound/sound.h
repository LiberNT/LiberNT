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
LPCWSTR DeviceGlyph(_In_ IPropertyStore *Store, _In_ EDataFlow Flow);

/* Shows the properties of one device */
void ShowDevice(_In_ HWND Parent, _In_ IMMDevice *Device, _In_ EDataFlow Flow);

/* Plays the sound for tests on a device */
BOOL PlayTest(_In_ IMMDevice *Device);
