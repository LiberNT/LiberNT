/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdarg.h>
#include <assert.h>
#include <stdlib.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <winioctl.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <mmddk.h>
#include <setupapi.h>
#include <ks.h>
#include <ksmedia.h>

/* A pin that plays or records MIDI */
typedef struct _MIDI_DEVICE
{
    WCHAR Path[MAX_PATH];
    ULONG PinId;
    WCHAR Name[MAXPNAMELEN];
} MIDI_DEVICE, *PMIDI_DEVICE;

/* device.c */
VOID DeviceInit(VOID);
VOID DeviceExit(VOID);
UINT DeviceCount(_In_ BOOL Capture);
BOOL DeviceGet(_In_ BOOL Capture, _In_ UINT Index, _Out_ PMIDI_DEVICE Device);
MMRESULT DeviceOpen(_In_ const MIDI_DEVICE *Device, _In_ BOOL Capture, _Out_ PHANDLE Pin);
BOOL DeviceSetState(_In_ HANDLE Pin, _In_ KSSTATE State);
