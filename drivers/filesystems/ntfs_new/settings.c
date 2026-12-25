/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Select mount defaults before registering the file system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

BOOLEAN gShowVersionInfo;

typedef struct
{
    ULONG DisableShortNames;
    ULONG ShowMetadata;
    ULONG ShowVersion;
} NTFS_MOUNT_DEFAULTS;

static RTL_QUERY_REGISTRY_ROUTINE NtfsCaptureOption;

#ifdef ALLOC_PRAGMA
#pragma alloc_text(INIT, NtfsCaptureOption)
#pragma alloc_text(INIT, GetGlobalSettingsFromRegistry)
#endif

static NTSTATUS NTAPI
NtfsCaptureOption(
    _In_z_ PWSTR ValueName,
    _In_ ULONG ValueType,
    _In_reads_bytes_opt_(ValueLength) PVOID ValueData,
    _In_ ULONG ValueLength,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID EntryContext)
{
    NTFS_MOUNT_DEFAULTS *Defaults = Context;

    UNREFERENCED_PARAMETER(ValueName);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Defaults != NULL);
    ASSERT(EntryContext == &Defaults->DisableShortNames ||
           EntryContext == &Defaults->ShowMetadata ||
           EntryContext == &Defaults->ShowVersion);

    if (!ValueData || ValueLength != sizeof(ULONG))
        return STATUS_SUCCESS;

    /* Windows also accepts a four-byte binary short-name policy. */
    if (ValueType == REG_DWORD ||
        (ValueType == REG_BINARY && EntryContext == &Defaults->DisableShortNames))
    {
        RtlCopyMemory(EntryContext, ValueData, sizeof(ULONG));
    }
    return STATUS_SUCCESS;
}

_IRQL_requires_(PASSIVE_LEVEL)
VOID
GetGlobalSettingsFromRegistry(VOID)
{
    NTFS_MOUNT_DEFAULTS Defaults = {0};
    RTL_QUERY_REGISTRY_TABLE Query[] =
    {
        {NtfsCaptureOption, RTL_QUERY_REGISTRY_NOEXPAND, L"NtfsDisable8dot3NameCreation", &Defaults.DisableShortNames},
        {NtfsCaptureOption, RTL_QUERY_REGISTRY_NOEXPAND, L"NtfsShowMetadataFiles", &Defaults.ShowMetadata},
        {NtfsCaptureOption, RTL_QUERY_REGISTRY_NOEXPAND, L"NtfsShowVersionInfo", &Defaults.ShowVersion},
        {0}
    };
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"FileSystem", Query, &Defaults, NULL);
    if (!NT_SUCCESS(Status))
        RtlZeroMemory(&Defaults, sizeof(Defaults));

    /* FIXME: Modes 2 and 3 need a decision for each mounted volume. */
    NtfsSetGenerate8dot3Names(Defaults.DisableShortNames == 0);
    NtfsSetShowMetadataFiles(Defaults.ShowMetadata != 0);
    gShowVersionInfo = Defaults.ShowVersion != 0;
}
