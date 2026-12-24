/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a manifest declares
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "wevtutil.h"

typedef enum _CHANNEL_NUMBER
{
    NumberMaxSize,
    NumberBufferSize,
    NumberMinBuffers,
    NumberMaxBuffers,
    NumberLatency,
    NumberFileMax,
    NumberLevel,
    NumberKeywords,
    NumberCountOf
} CHANNEL_NUMBER;

typedef struct _CHANNEL
{
    PWSTR Name;
    PWSTR Access;
    BOOL Imported;
    BOOL Enabled;
    DWORD Id;
    DWORD Type;
    DWORD Isolation;
    BOOL HasRetention;
    BOOL Retention;
    BOOL HasAutoBackup;
    BOOL AutoBackup;
    BOOL HasClock;
    DWORD Clock;
    BOOL HasNumber[NumberCountOf];
    ULONGLONG Numbers[NumberCountOf];
} CHANNEL, *PCHANNEL;

typedef struct _PROVIDER
{
    PWSTR Name;
    PWSTR HelpLink;
    PWSTR ResourceFile;
    PWSTR MessageFile;
    PWSTR ParameterFile;
    WCHAR Guid[39];
    ULONG ChannelCount;
    PCHANNEL Channels;
} MANIFEST_PROVIDER, *PMANIFEST_PROVIDER;

DWORD FindChannel(PCWSTR Name);
BOOL IsInstalled(PCWSTR Guid);
BOOL FindOtherProvider(PCWSTR Name, PCWSTR Guid, WCHAR Other[39]);
BOOL FindOtherOwner(PCWSTR Channel, PCWSTR Guid, WCHAR Other[39]);
VOID GetProviderName(PCWSTR Guid, WCHAR Name[256]);
DWORD RegisterProvider(const MANIFEST_PROVIDER *Provider);
DWORD UnregisterProvider(PCWSTR Guid);
