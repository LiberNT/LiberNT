/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Holding on to what a crash dump will need
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

ULONG IopNumTriageDumpDataBlocks = 0;
PVOID IopTriageDumpDataBlocks[64];

/* PRIVATE FUNCTIONS **********************************************************/

static
VOID
IopReadCrashControl(VOID)
{
    RTL_QUERY_REGISTRY_TABLE QueryTable[2];
    ULONG DefaultAutoReboot = 0;

    RtlZeroMemory(QueryTable, sizeof(QueryTable));
    QueryTable[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
    QueryTable[0].Name = L"AutoReboot";
    QueryTable[0].EntryContext = &IopAutoReboot;
    QueryTable[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_DWORD;
    QueryTable[0].DefaultData = &DefaultAutoReboot;
    QueryTable[0].DefaultLength = sizeof(DefaultAutoReboot);
    RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"CrashControl", QueryTable, NULL, NULL);
}

static
BOOLEAN
IopIsBootPageFileDisabled(VOID)
{
    static const UNICODE_STRING KeyName =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Session Manager\\Memory Management");
    static const UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"PagingFiles");
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Info;
        UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 2 * sizeof(WCHAR)];
    } Value;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    NTSTATUS Status;
    ULONG Length;
    const WCHAR *Data = (const WCHAR *)Value.Info.Data;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)&KeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return FALSE;

    Status = ZwQueryValueKey(Key, (PUNICODE_STRING)&ValueName, KeyValuePartialInformation,
                             &Value, sizeof(Value), &Length);
    ZwClose(Key);

    return NT_SUCCESS(Status) && Value.Info.Type == REG_MULTI_SZ &&
           (Value.Info.DataLength == sizeof(WCHAR) ||
            Value.Info.DataLength == 2 * sizeof(WCHAR)) &&
           Data[0] == UNICODE_NULL &&
           (Value.Info.DataLength == sizeof(WCHAR) || Data[1] == UNICODE_NULL);
}

/* PUBLIC FUNCTIONS ***********************************************************/

BOOLEAN
NTAPI
IoInitializeCrashDumpCore(
    IN PLOADER_PARAMETER_BLOCK LoaderBlock OPTIONAL)
{
    IopReadCrashControl();

    IopNumTriageDumpDataBlocks = 0;
    RtlZeroMemory(IopTriageDumpDataBlocks, sizeof(IopTriageDumpDataBlocks));

    return KdpInitializeCrashDumpCore(LoaderBlock);
}

BOOLEAN
NTAPI
IoInitializeCrashDump(
    IN HANDLE DumpFileHandle)
{
    PAGED_CODE();

    return KdpInitializeCrashDump(DumpFileHandle);
}

BOOLEAN
NTAPI
IoInitializeDedicatedCrashDump(
    IN PFILE_OBJECT BootFileObject)
{
    PAGED_CODE();

    return KdpInitializeDedicatedCrashDump(BootFileObject);
}

BOOLEAN
NTAPI
IoInitializeBootPageFileCrashDump(
    IN PCUNICODE_STRING BootDeviceName)
{
    PAGED_CODE();

    if (IopIsBootPageFileDisabled())
        return FALSE;

    return KdpInitializeBootPageFileCrashDump(BootDeviceName);
}

BOOLEAN
NTAPI
IoReleaseCrashDumpFile(VOID)
{
    PAGED_CODE();

    return KdpReleaseCrashDumpFile();
}

VOID
NTAPI
IoPublishCrashDumpArtifacts(VOID)
{
    PAGED_CODE();

    KdpPublishCrashDumpArtifacts();
}

/* EOF */
