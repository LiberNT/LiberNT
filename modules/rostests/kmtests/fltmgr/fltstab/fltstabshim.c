/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Higher-altitude companion minifilter for the filter manager
 *              stability test: issues the name query that reaches the
 *              name-provider test filter below it
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <ntifs.h>
#include <fltkernel.h>
#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

#include "fltstab.h"

#define FLTSTAB_SHIM_ALTITUDE L"370210"

static PFLT_FILTER ShimFilter;
static WCHAR ShimServicePath[260];

DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD ShimDriverUnload;

static
BOOLEAN
ShimIsTestName(
    _In_ PFILE_OBJECT FileObject)
{
    UNICODE_STRING Suffix, End;

    RtlInitUnicodeString(&Suffix, FLTSTAB_FILE_NAME);
    if (FileObject == NULL || FileObject->FileName.Length < Suffix.Length)
    {
        return FALSE;
    }

    End.Length = End.MaximumLength = Suffix.Length;
    End.Buffer = (PWCH)((PUCHAR)FileObject->FileName.Buffer + FileObject->FileName.Length - Suffix.Length);
    return RtlEqualUnicodeString(&Suffix, &End, TRUE);
}

/*
 * While this pre-create runs, the callback data target instance is still this
 * higher-altitude instance, so the name query is handed to the highest name
 * provider below it. This is the position an antivirus scanner is in when it
 * resolves names inside its create path.
 */
static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
ShimPreCreate(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Outptr_result_maybenull_ PVOID *CompletionContext)
{
    PFLT_FILE_NAME_INFORMATION NameInfo = NULL;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(CompletionContext);

    if (!ShimIsTestName(Data->Iopb->TargetFileObject))
    {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    Status = FltGetFileNameInformation(Data,
                                       FLT_FILE_NAME_NORMALIZED | FLT_FILE_NAME_QUERY_DEFAULT,
                                       &NameInfo);
    if (NT_SUCCESS(Status))
    {
        FltReleaseFileNameInformation(NameInfo);
    }

    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
ShimPreNetworkQueryOpen(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Outptr_result_maybenull_ PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(CompletionContext);

    if (!ShimIsTestName(Data->Iopb->TargetFileObject))
    {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }

    return FLT_PREOP_DISALLOW_FASTIO;
}

static CONST FLT_OPERATION_REGISTRATION ShimOperations[] =
{
    { IRP_MJ_CREATE, 0, ShimPreCreate, NULL },
    { IRP_MJ_NETWORK_QUERY_OPEN, 0, ShimPreNetworkQueryOpen, NULL },
    { IRP_MJ_OPERATION_END }
};

static
NTSTATUS
FLTAPI
ShimFilterUnload(
    _In_ FLT_FILTER_UNLOAD_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(Flags);

    if (ShimFilter != NULL)
    {
        FltUnregisterFilter(ShimFilter);
        ShimFilter = NULL;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
FLTAPI
ShimInstanceSetup(
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_ FLT_INSTANCE_SETUP_FLAGS Flags,
    _In_ DEVICE_TYPE VolumeDeviceType,
    _In_ FLT_FILESYSTEM_TYPE VolumeFilesystemType)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(VolumeDeviceType);
    UNREFERENCED_PARAMETER(VolumeFilesystemType);

    return STATUS_SUCCESS;
}

static CONST FLT_REGISTRATION ShimRegistration =
{
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,
    NULL,
    ShimOperations,
    ShimFilterUnload,
    ShimInstanceSetup,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
#if FLT_MGR_LONGHORN
    NULL,
    NULL,
#endif
#if FLT_MGR_WIN8
    NULL,
#endif
};

static
NTSTATUS
WriteShimInstanceRegistry(VOID)
{
    static WCHAR InstanceName[] = L"FltStabShim Instance";
    WCHAR Path[320];
    ULONG Flags = 0;
    NTSTATUS Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances", ShimServicePath);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE,
                                   Path,
                                   L"DefaultInstance",
                                   REG_SZ,
                                   InstanceName,
                                   sizeof(InstanceName));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances\\%ls", ShimServicePath, InstanceName);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Altitude", REG_SZ,
                                   FLTSTAB_SHIM_ALTITUDE, sizeof(FLTSTAB_SHIM_ALTITUDE));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    return RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Flags", REG_DWORD, &Flags, sizeof(Flags));
}

static
VOID
NTAPI
ShimDriverUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (ShimFilter != NULL)
    {
        FltUnregisterFilter(ShimFilter);
        ShimFilter = NULL;
    }
}

NTSTATUS
NTAPI
DriverEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PUNICODE_STRING RegistryPath)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (RegistryPath->Length >= sizeof(ShimServicePath))
    {
        return STATUS_NAME_TOO_LONG;
    }
    RtlCopyMemory(ShimServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ShimServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    Status = WriteShimInstanceRegistry();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("FltStabShim: instance registry write failed 0x%lx\n", Status);
        return Status;
    }

    Status = FltRegisterFilter(DriverObject, &ShimRegistration, &ShimFilter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("FltStabShim: FltRegisterFilter failed 0x%lx\n", Status);
        ShimFilter = NULL;
        return Status;
    }

    Status = FltStartFiltering(ShimFilter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("FltStabShim: FltStartFiltering failed 0x%lx\n", Status);
        FltUnregisterFilter(ShimFilter);
        ShimFilter = NULL;
        return Status;
    }

    DriverObject->DriverUnload = ShimDriverUnload;
    return STATUS_SUCCESS;
}
