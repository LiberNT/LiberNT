/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Read access to NTFS volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _NR_VOLUME NR_VOLUME, *PNR_VOLUME;
typedef struct _NR_STREAM NR_STREAM, *PNR_STREAM;

PNR_VOLUME
NrMountVolume(
    _In_ PDK_DEVICE Device);

VOID
NrReleaseVolume(
    _In_ PNR_VOLUME Volume);

PNR_STREAM
NrOpenPath(
    _In_ PNR_VOLUME Volume,
    _In_ PCSTR Path,
    _Out_ PULONGLONG Size);

PNR_STREAM
NrOpenPathW(
    _In_ PNR_VOLUME Volume,
    _In_ PCWSTR Path,
    _Out_ PULONGLONG Size);

BOOLEAN
NrReadStream(
    _In_ PNR_STREAM Stream,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length);

VOID
NrCloseStream(
    _In_ PNR_STREAM Stream);

PVOID
NrLoadPath(
    _In_ PNR_VOLUME Volume,
    _In_ PCSTR Path,
    _Out_ PULONG Size);

PVOID
NrLoadPathW(
    _In_ PNR_VOLUME Volume,
    _In_ PCWSTR Path,
    _Out_ PULONG Size);
