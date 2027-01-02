/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The raw input devices the raw input thread and the raw input manager share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _W32K_RAW_DEVICE
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY Link;
    RID_DEVICE_INFO Info;
    UNICODE_STRING Name;
    /* A HID collection: its preparsed data and the length of one input report */
    PHIDP_PREPARSED_DATA Preparsed;
    ULONG PreparsedSize;
    ULONG ReportLength;
    /* The device the reader opened, referenced so the device services can send it requests */
    PFILE_OBJECT File;
    /* What a keyboard or a mouse reported of itself when it was opened */
    union
    {
        KEYBOARD_ATTRIBUTES Keyboard;
        MOUSE_ATTRIBUTES Mouse;
    } Attributes;
    /* The device instance of the parent: the collections of one physical device share it */
    UNICODE_STRING Parent;
    BOOLEAN MonitorMapped;
    /* The next record ends the two-part sequence of the Pause key */
    BOOLEAN PauseLead;
    PVOID ExtendedProperty;
    ULONG ExtendedPropertySize;
    /* A collection an injection service made: it has no reader, the process owns it */
    PW32K_PROCESS Injector;
    struct _W32K_RAW_INJECTION *Injection;
} W32K_RAW_DEVICE, *PW32K_RAW_DEVICE;

/* The state of an injected collection: the usages it was built from, its last input and its feature answer */
typedef struct _W32K_RAW_INJECTION
{
    GUID ContainerId;
    HANDLE Parent;
    HMONITOR Monitor;
    DWORD VisualMode;
    ULONG UsageCount;
    PUSAGE_PROPERTIES Usages;
    PLONG Values;
    PRAWHID Report;
    PUCHAR Feature;
    ULONG FeatureLength;
    PINPUT_INJECTION_VALUE FeatureValues;
    ULONG FeatureValueCount;
} W32K_RAW_INJECTION, *PW32K_RAW_INJECTION;

typedef VOID (*PW32K_RAW_DEVICE_VISIT)(_In_ PW32K_RAW_DEVICE Device, _In_opt_ PVOID Context);

VOID W32kForEachRawDevice(_In_ PW32K_RAW_DEVICE_VISIT Visit, _In_opt_ PVOID Context);
PW32K_RAW_DEVICE W32kFindRawDeviceByName(_In_ PCUNICODE_STRING Name);
BOOLEAN W32kRawDeviceHasName(_In_ const W32K_RAW_DEVICE *Device, _In_ PCUNICODE_STRING Name);

/* The raw input manager follows the devices and sees their input before the raw input thread acts on it */
VOID W32kRimDeviceChanged(_In_ PW32K_RAW_DEVICE Device, _In_ DWORD Code);
BOOLEAN W32kRimDeviceInput(_In_ PW32K_RAW_DEVICE Device, _In_reads_bytes_(Bytes) const VOID *Data, _In_ ULONG Bytes);
