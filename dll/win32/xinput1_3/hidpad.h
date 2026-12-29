/*
 * PROJECT:     LiberNT XInput
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bluetooth gamepads that XInput reads through their HID reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <winternl.h>
#include <hidusage.h>
#include <hidpi.h>
#include <xinput.h>

#define HIDPAD_BUTTONS 26

typedef enum _HIDPAD_AXIS
{
    HidPadLeftX,
    HidPadLeftY,
    HidPadRightX,
    HidPadRightY,
    HidPadLeftTrigger,
    HidPadRightTrigger,
    HidPadHat,
    HidPadAxes
} HIDPAD_AXIS;

typedef struct _HIDPAD_FIELD
{
    USAGE UsagePage;
    USAGE Usage;
    USHORT LinkCollection;
    UCHAR ReportId;
    ULONG Minimum;
    ULONG Maximum;
} HIDPAD_FIELD;

typedef struct _HIDPAD_BUTTON
{
    USAGE UsagePage;
    USAGE Usage;
    WORD Button;
    UCHAR ReportId;
} HIDPAD_BUTTON;

typedef struct _HIDPAD_TRIGGERS
{
    WORD Left;
    WORD Right;
} HIDPAD_TRIGGERS;

typedef struct _HIDPAD
{
    BOOL Active;
    ULONG ButtonCount;
    ULONG Pressed;
    HIDPAD_BUTTON Buttons[HIDPAD_BUTTONS];
    HIDPAD_FIELD Axes[HidPadAxes];
    BOOL Rumble;
    HIDPAD_FIELD Magnitude;
} HIDPAD, *PHIDPAD;

BOOL HidPadIsCandidate(_In_ PCWSTR DevicePath);
BOOL HidPadInitialize(_Out_ PHIDPAD Pad, _In_ PHIDP_PREPARSED_DATA Preparsed, _In_ const HIDP_CAPS *Caps, _Out_ XINPUT_CAPABILITIES *Capabilities);
BOOL HidPadTranslate(_Inout_ PHIDPAD Pad, _In_ PHIDP_PREPARSED_DATA Preparsed, _In_reads_bytes_(Length) PCHAR Report, _In_ ULONG Length, _Inout_ XINPUT_GAMEPAD *Gamepad);
BOOL HidPadBuildRumble(_In_ const HIDPAD *Pad, _In_ PHIDP_PREPARSED_DATA Preparsed, _In_ const XINPUT_VIBRATION *Vibration, _In_opt_ const HIDPAD_TRIGGERS *Triggers, _Out_writes_bytes_(Length) PCHAR Report, _In_ ULONG Length);
