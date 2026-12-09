/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter manager stability test driver: name-provider recursion
 *              depth and balanced file object references in post-create
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <kmt_test.h>
#include <fltkernel.h>
#include <ndk/obtypes.h>

#define NDEBUG
#include <debug.h>

#include "fltstab.h"

#define FLTSTAB_TAG         'btsF'
#define FLTSTAB_DEPTH_LIMIT 4

static WCHAR ServicePath[260];
static PDRIVER_OBJECT TestDriverObject;
static PFLT_FILTER Filter;

static LONG PostCreateHits;
static LONG RefDerefPairs;
static LONG RefDerefImbalance;
static LONG GenerateCalls;
static LONG GenerateTestHits;
static LONG GenerateCompleted;
static LONG NestedQueries;
static LONG GenDepth;
static LONG MaxDepth;
static LONG DepthAtLimit;

static KMT_MESSAGE_HANDLER TestMessageHandler;

static
BOOLEAN
IsTestName(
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

static
NTSTATUS
GenerateTrivialName(
    _In_ PFLT_INSTANCE Instance,
    _In_ PFILE_OBJECT FileObject,
    _Out_ PFLT_NAME_CONTROL FileName)
{
    WCHAR VolumeBuffer[64];
    UNICODE_STRING VolumeName;
    PFLT_VOLUME Volume = NULL;
    ULONG NameLength, VolumeLength = 0;
    NTSTATUS Status;

    RtlInitEmptyUnicodeString(&VolumeName, VolumeBuffer, sizeof(VolumeBuffer) - sizeof(WCHAR));
    Status = FltGetVolumeFromInstance(Instance, &Volume);
    if (NT_SUCCESS(Status))
    {
        Status = FltGetVolumeName(Volume, &VolumeName, NULL);
        if (NT_SUCCESS(Status))
        {
            VolumeLength = VolumeName.Length;
        }
        FltObjectDereference(Volume);
    }

    NameLength = VolumeLength + FileObject->FileName.Length;
    if (FileObject->FileName.Length == 0)
    {
        NameLength = VolumeLength + sizeof(WCHAR);
    }

    FileName->Name.Buffer = FltAllocatePoolAlignedWithTag(Instance, PagedPool, NameLength + sizeof(WCHAR), FLTSTAB_TAG);
    if (FileName->Name.Buffer == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    FileName->Name.MaximumLength = (USHORT)(NameLength + sizeof(WCHAR));
    FileName->Name.Length = 0;
    if (VolumeLength != 0)
    {
        RtlCopyMemory(FileName->Name.Buffer, VolumeName.Buffer, VolumeLength);
        FileName->Name.Length = (USHORT)VolumeLength;
    }
    if (FileObject->FileName.Length != 0)
    {
        RtlCopyMemory((PUCHAR)FileName->Name.Buffer + FileName->Name.Length,
                      FileObject->FileName.Buffer,
                      FileObject->FileName.Length);
    }
    else
    {
        *(PWCH)((PUCHAR)FileName->Name.Buffer + FileName->Name.Length) = L'\\';
    }
    FileName->Name.Length = (USHORT)NameLength;
    FileName->Name.Buffer[NameLength / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

/* The test provider never rewrites components; registration only requires these entry points. */
static
NTSTATUS
StabCopyNormalizedComponent(
    _In_ PCUNICODE_STRING Component,
    _Out_writes_bytes_(ExpandComponentNameLength) PFILE_NAMES_INFORMATION ExpandComponentName,
    _In_ ULONG ExpandComponentNameLength)
{
    ULONG Needed = (ULONG)FIELD_OFFSET(FILE_NAMES_INFORMATION, FileName) + Component->Length;

    if (ExpandComponentNameLength < Needed)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    ExpandComponentName->NextEntryOffset = 0;
    ExpandComponentName->FileIndex = 0;
    ExpandComponentName->FileNameLength = Component->Length;
    RtlCopyMemory(ExpandComponentName->FileName, Component->Buffer, Component->Length);
    return STATUS_SUCCESS;
}

static
NTSTATUS
FLTAPI
StabNormalizeNameComponent(
    _In_ PFLT_INSTANCE Instance,
    _In_ PCUNICODE_STRING ParentDirectory,
    _In_ USHORT VolumeNameLength,
    _In_ PCUNICODE_STRING Component,
    _Out_writes_bytes_(ExpandComponentNameLength) PFILE_NAMES_INFORMATION ExpandComponentName,
    _In_ ULONG ExpandComponentNameLength,
    _In_ FLT_NORMALIZE_NAME_FLAGS Flags,
    _Inout_ PVOID *NormalizationContext)
{
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(ParentDirectory);
    UNREFERENCED_PARAMETER(VolumeNameLength);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(NormalizationContext);

    return StabCopyNormalizedComponent(Component, ExpandComponentName, ExpandComponentNameLength);
}

#if FLT_MGR_LONGHORN
static
NTSTATUS
FLTAPI
StabNormalizeNameComponentEx(
    _In_ PFLT_INSTANCE Instance,
    _In_ PFILE_OBJECT FileObject,
    _In_ PCUNICODE_STRING ParentDirectory,
    _In_ USHORT VolumeNameLength,
    _In_ PCUNICODE_STRING Component,
    _Out_writes_bytes_(ExpandComponentNameLength) PFILE_NAMES_INFORMATION ExpandComponentName,
    _In_ ULONG ExpandComponentNameLength,
    _In_ FLT_NORMALIZE_NAME_FLAGS Flags,
    _Inout_ PVOID *NormalizationContext)
{
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(ParentDirectory);
    UNREFERENCED_PARAMETER(VolumeNameLength);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(NormalizationContext);

    return StabCopyNormalizedComponent(Component, ExpandComponentName, ExpandComponentNameLength);
}
#endif

/*
 * Name-provider callback. The companion higher-altitude filter issues a name
 * query for the test file in its pre-create, which arrives here because this
 * filter is the only name provider below it. Following the documented
 * Microsoft name-provider pattern, the callback queries the name of the
 * original callback data again; the query must be satisfied below this
 * provider, so the nesting depth must never exceed one. The depth limiter
 * keeps a broken filter manager from overflowing the kernel stack: instead of
 * a double fault, the recursion stops at the limit and the depth counters
 * record the misbehavior as a test failure.
 */
static
NTSTATUS
FLTAPI
StabGenerateFileName(
    _In_ PFLT_INSTANCE Instance,
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PFLT_CALLBACK_DATA CallbackData,
    _In_ FLT_FILE_NAME_OPTIONS NameOptions,
    _Out_ PBOOLEAN CacheFileNameInformation,
    _Out_ PFLT_NAME_CONTROL FileName)
{
    BOOLEAN IsTest;
    LONG Depth = 0;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(NameOptions);

    *CacheFileNameInformation = FALSE;
    RtlInitEmptyUnicodeString(&FileName->Name, NULL, 0);

    InterlockedIncrement(&GenerateCalls);

    IsTest = CallbackData != NULL && IsTestName(FileObject);

    if (IsTest)
    {
        LONG Previous;

        InterlockedIncrement(&GenerateTestHits);
        Depth = InterlockedIncrement(&GenDepth);
        for (;;)
        {
            Previous = InterlockedCompareExchange(&MaxDepth, 0, 0);
            if (Depth <= Previous ||
                InterlockedCompareExchange(&MaxDepth, Depth, Previous) == Previous)
            {
                break;
            }
        }

        if (Depth < FLTSTAB_DEPTH_LIMIT)
        {
            PFLT_FILE_NAME_INFORMATION Nested = NULL;

            InterlockedIncrement(&NestedQueries);
            Status = FltGetFileNameInformation(CallbackData,
                                               FLT_FILE_NAME_NORMALIZED | FLT_FILE_NAME_QUERY_DEFAULT,
                                               &Nested);
            if (NT_SUCCESS(Status))
            {
                FltReleaseFileNameInformation(Nested);
            }
        }
        else
        {
            InterlockedIncrement(&DepthAtLimit);
        }
    }

    Status = GenerateTrivialName(Instance, FileObject, FileName);

    if (IsTest)
    {
        InterlockedDecrement(&GenDepth);
        if (NT_SUCCESS(Status))
        {
            InterlockedIncrement(&GenerateCompleted);
        }
    }

    return Status;
}

static
FLT_POSTOP_CALLBACK_STATUS
FLTAPI
StabPostCreate(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_opt_ PVOID CompletionContext,
    _In_ FLT_POST_OPERATION_FLAGS Flags)
{
    POBJECT_HEADER ObjectHeader;
    LONG CountBefore, CountDuring, CountAfter;

    UNREFERENCED_PARAMETER(CompletionContext);
    UNREFERENCED_PARAMETER(Flags);

    if (!IsTestName(FltObjects->FileObject))
    {
        return FLT_POSTOP_FINISHED_PROCESSING;
    }

    InterlockedIncrement(&PostCreateHits);

    /*
     * A minifilter taking a balanced reference on the file object in
     * post-create is documented, legitimate behavior. On a query-only or
     * delete-only open the object lives inside DUMMY_FILE_OBJECT on the
     * opener's stack; if its header layout is wrong, the balanced pair
     * reaches a zero count in the wrong slot and the object manager runs
     * its deletion path on the stack dummy.
     */
    if (NT_SUCCESS(Data->IoStatus.Status) && Data->IoStatus.Status != STATUS_REPARSE)
    {
        ObjectHeader = OBJECT_TO_OBJECT_HEADER(FltObjects->FileObject);
        CountBefore = (LONG)ObjectHeader->PointerCount;
        ObfReferenceObject(FltObjects->FileObject);
        CountDuring = (LONG)ObjectHeader->PointerCount;
        ObfDereferenceObject(FltObjects->FileObject);
        CountAfter = (LONG)ObjectHeader->PointerCount;
        InterlockedIncrement(&RefDerefPairs);
        if (CountDuring != CountBefore + 1 || CountAfter != CountBefore)
        {
            InterlockedIncrement(&RefDerefImbalance);
            DPRINT1("FltStab: unbalanced pair before=%ld during=%ld after=%ld\n",
                    CountBefore, CountDuring, CountAfter);
        }
    }

    return FLT_POSTOP_FINISHED_PROCESSING;
}

static CONST FLT_OPERATION_REGISTRATION Operations[] =
{
    { IRP_MJ_CREATE, 0, NULL, StabPostCreate },
    { IRP_MJ_OPERATION_END }
};

static
NTSTATUS
FLTAPI
StabInstanceSetup(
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

static CONST FLT_REGISTRATION Registration =
{
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    FLTFL_REGISTRATION_DO_NOT_SUPPORT_SERVICE_STOP,
    NULL,
    Operations,
    NULL,
    StabInstanceSetup,
    NULL,
    NULL,
    NULL,
    StabGenerateFileName,
    StabNormalizeNameComponent,
    NULL,
#if FLT_MGR_LONGHORN
    NULL,
    StabNormalizeNameComponentEx,
#endif
#if FLT_MGR_WIN8
    NULL,
#endif
};

static
NTSTATUS
WriteInstanceRegistry(VOID)
{
    static WCHAR InstanceName[] = L"FltStab Instance";
    static WCHAR Altitude[] = L"370200";
    WCHAR Path[320];
    ULONG Flags = 0;
    NTSTATUS Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances", ServicePath);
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

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances\\%ls", ServicePath, InstanceName);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Altitude", REG_SZ, Altitude, sizeof(Altitude));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    return RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Flags", REG_DWORD, &Flags, sizeof(Flags));
}

static
VOID
TestRegister(VOID)
{
    NTSTATUS Status;

    Status = WriteInstanceRegistry();
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = FltRegisterFilter(TestDriverObject, &Registration, &Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        Filter = NULL;
        return;
    }

    Status = FltStartFiltering(Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
}

static
VOID
TestArm(VOID)
{
    InterlockedExchange(&PostCreateHits, 0);
    InterlockedExchange(&RefDerefPairs, 0);
    InterlockedExchange(&RefDerefImbalance, 0);
    InterlockedExchange(&GenerateCalls, 0);
    InterlockedExchange(&GenerateTestHits, 0);
    InterlockedExchange(&GenerateCompleted, 0);
    InterlockedExchange(&NestedQueries, 0);
    InterlockedExchange(&GenDepth, 0);
    InterlockedExchange(&MaxDepth, 0);
    InterlockedExchange(&DepthAtLimit, 0);
}

static
VOID
TestUnregister(VOID)
{
    if (Filter != NULL)
    {
        FltUnregisterFilter(Filter);
        Filter = NULL;
    }
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);

    TestDriverObject = DriverObject;
    if (RegistryPath->Length >= sizeof(ServicePath))
    {
        return STATUS_NAME_TOO_LONG;
    }
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    *DeviceName = L"FltStab";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    TestUnregister();
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    PFLTSTAB_STATS Stats;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(InLength);

    switch (ControlCode)
    {
        case IOCTL_FLTSTAB_REGISTER:
            TestRegister();
            *OutLength = 0;
            break;

        case IOCTL_FLTSTAB_ARM:
            TestArm();
            *OutLength = 0;
            break;

        case IOCTL_FLTSTAB_CHECK:
            if (Buffer == NULL || *OutLength < sizeof(FLTSTAB_STATS))
            {
                return STATUS_BUFFER_TOO_SMALL;
            }
            Stats = Buffer;
            Stats->PostCreateHits = (ULONG)InterlockedCompareExchange(&PostCreateHits, 0, 0);
            Stats->RefDerefPairs = (ULONG)InterlockedCompareExchange(&RefDerefPairs, 0, 0);
            Stats->RefDerefImbalance = (ULONG)InterlockedCompareExchange(&RefDerefImbalance, 0, 0);
            Stats->GenerateCalls = (ULONG)InterlockedCompareExchange(&GenerateCalls, 0, 0);
            Stats->GenerateTestHits = (ULONG)InterlockedCompareExchange(&GenerateTestHits, 0, 0);
            Stats->GenerateCompleted = (ULONG)InterlockedCompareExchange(&GenerateCompleted, 0, 0);
            Stats->NestedQueries = (ULONG)InterlockedCompareExchange(&NestedQueries, 0, 0);
            Stats->MaxDepth = (ULONG)InterlockedCompareExchange(&MaxDepth, 0, 0);
            Stats->DepthAtLimit = (ULONG)InterlockedCompareExchange(&DepthAtLimit, 0, 0);
            *OutLength = sizeof(FLTSTAB_STATS);
            break;

        case IOCTL_FLTSTAB_UNREGISTER:
            TestUnregister();
            *OutLength = 0;
            break;

        default:
            return STATUS_NOT_SUPPORTED;
    }

    return STATUS_SUCCESS;
}
