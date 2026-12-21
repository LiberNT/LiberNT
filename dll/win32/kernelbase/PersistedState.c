/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Persisted locations of the system state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <winternl.h>

typedef enum _STATE_LOCATION_TYPE
{
    LocationTypeRegistry,
    LocationTypeFileSystem,
    LocationTypeMaximum
} STATE_LOCATION_TYPE;

NTSYSAPI
NTSTATUS
NTAPI
RtlGetPersistedStateLocation(
    _In_opt_ PCWSTR SourceID,
    _In_opt_ PCWSTR CustomValue,
    _In_opt_ PCWSTR DefaultPath,
    _In_ STATE_LOCATION_TYPE StateLocationType,
    _Out_writes_bytes_to_opt_(BufferLengthIn, *BufferLengthOut) PWCHAR TargetPath,
    _In_ ULONG BufferLengthIn,
    _Out_opt_ PULONG BufferLengthOut);

LSTATUS
WINAPI
GetPersistedRegistryLocationW(
    _In_opt_ PCWSTR SourceId,
    _In_opt_ PCWSTR DefaultPath,
    _Out_writes_bytes_to_opt_(BufferLength, *BufferLengthOut) PWSTR TargetPath,
    _In_ DWORD BufferLength,
    _Out_opt_ PDWORD BufferLengthOut)
{
    NTSTATUS Status;

    Status = RtlGetPersistedStateLocation(SourceId, NULL, DefaultPath, LocationTypeRegistry, TargetPath, BufferLength, BufferLengthOut);
    return (LSTATUS)RtlNtStatusToDosError(Status);
}
