/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Windows Hardware Error Architecture error source registry, device driver error reports and notification registrations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define TAG_WHEA_SOURCE 'sAHW'
#define TAG_WHEA_REPORT 'rAHW'
#define WHEAP_REPORT_SIGNATURE 0x50524857
#define WHEAP_FIRST_DRIVER_SOURCE_ID 0x10000

typedef struct _WHEAP_ERROR_SOURCE
{
    LIST_ENTRY Links;
    ULONG ErrorSourceId;
    WHEA_ERROR_SOURCE_TYPE Type;
    WHEA_ERROR_SOURCE_STATE State;
    BOOLEAN DeviceDriver;
    PVOID Context;
    WHEA_ERROR_SOURCE_UNINITIALIZE_DEVICE_DRIVER Uninitialize;
    ULONG MaxSectionDataLength;
    ULONG MaxSectionsPerReport;
    ULONG ErrorCount;
    WHEA_ERROR_SOURCE_DESCRIPTOR Descriptor;
} WHEAP_ERROR_SOURCE, *PWHEAP_ERROR_SOURCE;

typedef struct _WHEAP_SECTION
{
    LIST_ENTRY Links;
    GUID SectionType;
    UCHAR FriendlyName[WHEA_GENERIC_ENTRY_TEXT_LEN];
    UCHAR Flags;
    ULONG DataLength;
    UCHAR Data[ANYSIZE_ARRAY];
} WHEAP_SECTION, *PWHEAP_SECTION;

typedef struct _WHEAP_REPORT
{
    ULONG Signature;
    ULONG ErrorSourceId;
    PDEVICE_OBJECT DeviceObject;
    WHEA_ERROR_SEVERITY Severity;
    ULONG SectionCount;
    LIST_ENTRY Sections;
} WHEAP_REPORT, *PWHEAP_REPORT;

typedef struct _WHEAP_OVERRIDE
{
    WHEA_ERROR_SOURCE_TYPE Type;
    ULONG ErrorSourceId;
    WHEA_SIGNAL_HANDLER_OVERRIDE_CALLBACK Callback;
} WHEAP_OVERRIDE;

static KSPIN_LOCK WheapLock;
static LIST_ENTRY WheapSources = { &WheapSources, &WheapSources };
static ULONG WheapNextSourceId = WHEAP_FIRST_DRIVER_SOURCE_ID;
static LONG64 WheapNextRecordId;
static ULONG WheapConfiguredTypes;
static WHEAP_OVERRIDE WheapOverrides[WheaErrSrcTypeMax];
static PFN_IN_USE_PAGE_OFFLINE_NOTIFY WheapOfflineCallback;
static PFN_WHEA_HIGH_IRQL_LOG_SEL_EVENT_HANDLER WheapSelHandler;

static
PWHEAP_ERROR_SOURCE
WheapFindSource(
    _In_ ULONG ErrorSourceId)
{
    PLIST_ENTRY Entry;

    for (Entry = WheapSources.Flink; Entry != &WheapSources; Entry = Entry->Flink)
    {
        PWHEAP_ERROR_SOURCE Source = CONTAINING_RECORD(Entry, WHEAP_ERROR_SOURCE, Links);

        if (Source->ErrorSourceId == ErrorSourceId && Source->State != WheaErrSrcStateRemoved)
            return Source;
    }
    return NULL;
}

static
NTSTATUS
WheapInsertSource(
    _In_ PWHEAP_ERROR_SOURCE Source,
    _In_ BOOLEAN AssignId)
{
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    KeAcquireSpinLock(&WheapLock, &OldIrql);
    if (AssignId)
    {
        do
        {
            Source->ErrorSourceId = WheapNextSourceId++;
        } while (WheapFindSource(Source->ErrorSourceId) != NULL);
    }
    else if (WheapFindSource(Source->ErrorSourceId) != NULL)
    {
        Status = STATUS_OBJECT_NAME_COLLISION;
    }
    if (NT_SUCCESS(Status))
        InsertTailList(&WheapSources, &Source->Links);
    KeReleaseSpinLock(&WheapLock, OldIrql);
    return Status;
}

static
PWHEAP_ERROR_SOURCE
WheapRemoveSource(
    _In_ ULONG ErrorSourceId,
    _In_ BOOLEAN DeviceDriver)
{
    PWHEAP_ERROR_SOURCE Source;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WheapLock, &OldIrql);
    Source = WheapFindSource(ErrorSourceId);
    if (Source != NULL && Source->DeviceDriver == DeviceDriver)
        RemoveEntryList(&Source->Links);
    else
        Source = NULL;
    KeReleaseSpinLock(&WheapLock, OldIrql);
    return Source;
}

NTSTATUS
NTAPI
WheaAddErrorSource(
    _In_ PWHEA_ERROR_SOURCE_DESCRIPTOR ErrorSource,
    _In_opt_ PVOID Context)
{
    PWHEAP_ERROR_SOURCE Source;
    NTSTATUS Status;

    if (ErrorSource == NULL || ErrorSource->Length < FIELD_OFFSET(WHEA_ERROR_SOURCE_DESCRIPTOR, Flags) ||
        ErrorSource->Type >= WheaErrSrcTypeMax)
        return STATUS_INVALID_PARAMETER;

    Source = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Source), TAG_WHEA_SOURCE);
    if (Source == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Source->ErrorSourceId = ErrorSource->ErrorSourceId;
    Source->Type = ErrorSource->Type;
    Source->State = WheaErrSrcStateStarted;
    Source->Context = Context;
    Source->MaxSectionDataLength = ErrorSource->MaxRawDataLength;
    Source->MaxSectionsPerReport = ErrorSource->MaxSectionsPerRecord;
    RtlCopyMemory(&Source->Descriptor, ErrorSource, min(ErrorSource->Length, (ULONG)sizeof(Source->Descriptor)));

    Status = WheapInsertSource(Source, FALSE);
    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Source, TAG_WHEA_SOURCE);
    return Status;
}

VOID
NTAPI
WheaRemoveErrorSource(
    _In_ ULONG ErrorSourceId)
{
    PWHEAP_ERROR_SOURCE Source = WheapRemoveSource(ErrorSourceId, FALSE);

    if (Source != NULL)
        ExFreePoolWithTag(Source, TAG_WHEA_SOURCE);
}

static
NTSTATUS
WheapAddDeviceDriverSource(
    _Inout_opt_ PVOID Context,
    _In_ PWHEA_ERROR_SOURCE_CONFIGURATION_DEVICE_DRIVER Configuration,
    _In_ ULONG MaxDataLength,
    _In_ ULONG MaxSections)
{
    PWHEAP_ERROR_SOURCE Source;
    NTSTATUS Status;

    PAGED_CODE();

    if (Configuration == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Configuration->Version != WHEA_DEVICE_DRIVER_CONFIG_V1 && Configuration->Version != WHEA_DEVICE_DRIVER_CONFIG_V2)
        return STATUS_INVALID_PARAMETER_2;

    Source = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Source), TAG_WHEA_SOURCE);
    if (Source == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Source->Type = WheaErrSrcTypeDeviceDriver;
    Source->State = WheaErrSrcStateStopped;
    Source->DeviceDriver = TRUE;
    Source->Context = Context;
    Source->Uninitialize = Configuration->Uninitialize;
    Source->MaxSectionDataLength = MaxDataLength;
    Source->MaxSectionsPerReport = MaxSections;

    Status = WheapInsertSource(Source, TRUE);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Source, TAG_WHEA_SOURCE);
        return Status;
    }

    Source->Descriptor.Length = sizeof(Source->Descriptor);
    Source->Descriptor.Version = WHEA_ERROR_SOURCE_DESCRIPTOR_VERSION_11;
    Source->Descriptor.Type = WheaErrSrcTypeDeviceDriver;
    Source->Descriptor.State = WheaErrSrcStateStopped;
    Source->Descriptor.MaxRawDataLength = MaxDataLength;
    Source->Descriptor.MaxSectionsPerRecord = MaxSections;
    Source->Descriptor.ErrorSourceId = Source->ErrorSourceId;

    if (Configuration->Initialize != NULL)
    {
        Status = Configuration->Initialize(Context, Source->ErrorSourceId);
        if (!NT_SUCCESS(Status))
        {
            Source = WheapRemoveSource(Source->ErrorSourceId, TRUE);
            if (Source != NULL)
                ExFreePoolWithTag(Source, TAG_WHEA_SOURCE);
            return Status;
        }
    }
    InterlockedExchange((volatile LONG *)&Source->State, WheaErrSrcStateStarted);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaAddErrorSourceDeviceDriver(
    _Inout_opt_ PVOID Context,
    _In_ PWHEA_ERROR_SOURCE_CONFIGURATION_DEVICE_DRIVER Configuration,
    _In_ ULONG NumberPreallocatedErrorReports)
{
    UNREFERENCED_PARAMETER(NumberPreallocatedErrorReports);

    if (Configuration == NULL || Configuration->Initialize == NULL || Configuration->Uninitialize == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Configuration->Version != WHEA_DEVICE_DRIVER_CONFIG_V2)
        return STATUS_INVALID_PARAMETER_2;
    return WheapAddDeviceDriverSource(Context, Configuration, Configuration->MaxSectionDataLength,
                                      Configuration->MaxSectionsPerReport);
}

NTSTATUS
NTAPI
WheaAddErrorSourceDeviceDriverV1(
    _Inout_opt_ PVOID Context,
    _In_ PWHEA_ERROR_SOURCE_CONFIGURATION_DEVICE_DRIVER Configuration,
    _In_ ULONG NumBuffersToPreallocate,
    _In_ ULONG MaxDataLength)
{
    UNREFERENCED_PARAMETER(NumBuffersToPreallocate);

    if (Configuration == NULL || Configuration->Version != WHEA_DEVICE_DRIVER_CONFIG_V1)
        return STATUS_INVALID_PARAMETER;
    return WheapAddDeviceDriverSource(Context, Configuration, MaxDataLength, 1);
}

NTSTATUS
NTAPI
WheaRemoveErrorSourceDeviceDriver(
    _In_ ULONG ErrorSourceId)
{
    PWHEAP_ERROR_SOURCE Source;

    PAGED_CODE();

    Source = WheapRemoveSource(ErrorSourceId, TRUE);
    if (Source == NULL)
        return STATUS_SUCCESS;
    if (Source->Uninitialize != NULL)
        Source->Uninitialize(Source->Context);
    ExFreePoolWithTag(Source, TAG_WHEA_SOURCE);
    return STATUS_SUCCESS;
}

WHEA_ERROR_SOURCE_STATE
NTAPI
WheaErrorSourceGetState(
    _In_ ULONG ErrorSourceId)
{
    PWHEAP_ERROR_SOURCE Source;
    WHEA_ERROR_SOURCE_STATE State = WheaErrSrcStateRemoved;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WheapLock, &OldIrql);
    Source = WheapFindSource(ErrorSourceId);
    if (Source != NULL)
        State = Source->State;
    KeReleaseSpinLock(&WheapLock, OldIrql);
    if (State == WheaErrSrcStateRemovePending)
        State = WheaErrSrcStateRemoved;
    return State;
}

NTSTATUS
NTAPI
WheaGetErrorSourceInfo(
    _In_ WHEA_ERROR_SOURCE_TYPE SourceType,
    _Out_ PULONG ErrorCount,
    _Out_ PERROR_SOURCE_INFO *SourceInfo,
    _In_ ULONG PoolTag)
{
    PERROR_SOURCE_INFO Info;
    PLIST_ENTRY Entry;
    ULONG Count = 0, Index = 0;
    KIRQL OldIrql;

    if (ErrorCount == NULL || SourceInfo == NULL || SourceType >= WheaErrSrcTypeMax)
        return STATUS_INVALID_PARAMETER;
    *ErrorCount = 0;
    *SourceInfo = NULL;

    for (;;)
    {
        Info = NULL;
        if (Count != 0)
        {
            Info = ExAllocatePoolZero(NonPagedPoolNx, Count * sizeof(*Info), PoolTag);
            if (Info == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;
        }

        KeAcquireSpinLock(&WheapLock, &OldIrql);
        Index = 0;
        for (Entry = WheapSources.Flink; Entry != &WheapSources; Entry = Entry->Flink)
        {
            PWHEAP_ERROR_SOURCE Source = CONTAINING_RECORD(Entry, WHEAP_ERROR_SOURCE, Links);

            if (Source->Type != SourceType)
                continue;
            if (Info != NULL && Index < Count)
            {
                Info[Index].ErrorSourceId = Source->ErrorSourceId;
                Info[Index].ErrorCount = Source->ErrorCount;
            }
            Index++;
        }
        KeReleaseSpinLock(&WheapLock, OldIrql);

        if (Index <= Count)
            break;
        if (Info != NULL)
            ExFreePoolWithTag(Info, PoolTag);
        Count = Index;
    }

    if (Index == 0 && Info != NULL)
    {
        ExFreePoolWithTag(Info, PoolTag);
        Info = NULL;
    }
    *ErrorCount = Index;
    *SourceInfo = Info;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaConfigureErrorSource(
    _In_ WHEA_ERROR_SOURCE_TYPE SourceType,
    _In_ PWHEA_ERROR_SOURCE_CONFIGURATION Configuration)
{
    if (SourceType >= WheaErrSrcTypeMax || SourceType >= 32 || Configuration == NULL)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedOr((volatile LONG *)&WheapConfiguredTypes, 1UL << SourceType) & (1UL << SourceType))
        return STATUS_UNSUCCESSFUL;
    /* TODO: no platform error source exists to hand the configuration callbacks to */
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaUnconfigureErrorSource(
    _In_ WHEA_ERROR_SOURCE_TYPE SourceType)
{
    if (SourceType >= WheaErrSrcTypeMax || SourceType >= 32)
        return STATUS_INVALID_PARAMETER;
    InterlockedAnd((volatile LONG *)&WheapConfiguredTypes, ~(1UL << SourceType));
    return STATUS_UNSUCCESSFUL;
}

static
PWHEAP_REPORT
WheapReportFromHandle(
    _In_ WHEA_ERROR_HANDLE ErrorHandle)
{
    PWHEAP_REPORT Report = (PWHEAP_REPORT)ErrorHandle;

    if (Report == NULL || Report->Signature != WHEAP_REPORT_SIGNATURE)
        return NULL;
    return Report;
}

static
VOID
WheapFreeReport(
    _In_ PWHEAP_REPORT Report)
{
    while (!IsListEmpty(&Report->Sections))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Report->Sections), WHEAP_SECTION, Links), TAG_WHEA_REPORT);
    Report->Signature = 0;
    ExFreePoolWithTag(Report, TAG_WHEA_REPORT);
}

WHEA_ERROR_HANDLE
NTAPI
WheaCreateHwErrorReportDeviceDriver(
    _In_ ULONG ErrorSourceId,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PWHEAP_ERROR_SOURCE Source;
    PWHEAP_REPORT Report;
    BOOLEAN Valid;
    KIRQL OldIrql;

    if (DeviceObject == NULL)
        return (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID;
    KeAcquireSpinLock(&WheapLock, &OldIrql);
    Source = WheapFindSource(ErrorSourceId);
    Valid = (BOOLEAN)(Source != NULL && Source->DeviceDriver && Source->State == WheaErrSrcStateStarted);
    KeReleaseSpinLock(&WheapLock, OldIrql);
    if (!Valid)
        return (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID;

    Report = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Report), TAG_WHEA_REPORT);
    if (Report == NULL)
        return (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID;
    Report->Signature = WHEAP_REPORT_SIGNATURE;
    Report->ErrorSourceId = ErrorSourceId;
    Report->DeviceObject = DeviceObject;
    Report->Severity = WheaErrSevInformational;
    InitializeListHead(&Report->Sections);
    return (WHEA_ERROR_HANDLE)Report;
}

NTSTATUS
NTAPI
WheaAddHwErrorReportSectionDeviceDriver(
    _In_ WHEA_ERROR_HANDLE ErrorHandle,
    _In_ ULONG SectionDataLength,
    _Out_ PWHEA_DRIVER_BUFFER_SET BufferSet)
{
    PWHEAP_REPORT Report = WheapReportFromHandle(ErrorHandle);
    PWHEAP_ERROR_SOURCE Source;
    PWHEAP_SECTION Section;
    ULONG MaxLength = 0, MaxSections = 0;
    KIRQL OldIrql;

    if (Report == NULL)
        return STATUS_INVALID_HANDLE;
    if (BufferSet == NULL)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&WheapLock, &OldIrql);
    Source = WheapFindSource(Report->ErrorSourceId);
    if (Source != NULL)
    {
        MaxLength = Source->MaxSectionDataLength;
        MaxSections = Source->MaxSectionsPerReport;
    }
    KeReleaseSpinLock(&WheapLock, OldIrql);
    if (Source == NULL)
        return STATUS_DEVICE_REMOVED;
    if (SectionDataLength > MaxLength)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Report->SectionCount >= MaxSections)
        return STATUS_INSUFFICIENT_RESOURCES;

    Section = ExAllocatePoolZero(NonPagedPoolNx, FIELD_OFFSET(WHEAP_SECTION, Data) + max(SectionDataLength, 1),
                                 TAG_WHEA_REPORT);
    if (Section == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Section->DataLength = SectionDataLength;
    InsertTailList(&Report->Sections, &Section->Links);
    Report->SectionCount++;

    BufferSet->Version = 1;
    BufferSet->Data = Section->Data;
    BufferSet->DataSize = SectionDataLength;
    BufferSet->SectionTypeGuid = &Section->SectionType;
    BufferSet->SectionFriendlyName = Section->FriendlyName;
    BufferSet->Flags = &Section->Flags;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaHwErrorReportSetSectionNameDeviceDriver(
    _In_ PWHEA_DRIVER_BUFFER_SET BufferSet,
    _In_ ULONG NameLength,
    _In_reads_bytes_(NameLength) PUCHAR Name)
{
    if (BufferSet == NULL)
        return STATUS_INVALID_PARAMETER_1;
    if (NameLength > WHEA_GENERIC_ENTRY_TEXT_LEN)
        return STATUS_INVALID_PARAMETER_2;
    if (Name == NULL)
        return STATUS_INVALID_PARAMETER_3;
    ASSERT(BufferSet->SectionFriendlyName != NULL);
    RtlZeroMemory(BufferSet->SectionFriendlyName, WHEA_GENERIC_ENTRY_TEXT_LEN);
    if (NameLength != 0)
    {
        ULONG Copy = 0;

        while (Copy < NameLength - 1 && Name[Copy] != ANSI_NULL)
            Copy++;
        RtlCopyMemory(BufferSet->SectionFriendlyName, Name, Copy);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaHwErrorReportSetSeverityDeviceDriver(
    _In_ WHEA_ERROR_HANDLE ErrorHandle,
    _In_ WHEA_ERROR_SEVERITY ErrorSeverity)
{
    PWHEAP_REPORT Report = WheapReportFromHandle(ErrorHandle);

    if (Report == NULL)
        return STATUS_INVALID_HANDLE;
    Report->Severity = ErrorSeverity;
    return STATUS_SUCCESS;
}

static
VOID
WheapCountError(
    _In_ ULONG ErrorSourceId)
{
    PWHEAP_ERROR_SOURCE Source;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WheapLock, &OldIrql);
    Source = WheapFindSource(ErrorSourceId);
    if (Source != NULL)
        Source->ErrorCount++;
    KeReleaseSpinLock(&WheapLock, OldIrql);
}

NTSTATUS
NTAPI
WheaHwErrorReportSubmitDeviceDriver(
    _In_ WHEA_ERROR_HANDLE ErrorHandle)
{
    PWHEAP_REPORT Report = WheapReportFromHandle(ErrorHandle);

    if (Report == NULL)
        return STATUS_INVALID_HANDLE;
    if (WheaErrorSourceGetState(Report->ErrorSourceId) == WheaErrSrcStateRemoved)
        return STATUS_DEVICE_REMOVED;
    WheapCountError(Report->ErrorSourceId);
    DPRINT1("WHEA: device driver error source %lu reported %lu section(s), severity %d\n",
            Report->ErrorSourceId, Report->SectionCount, Report->Severity);
    /* TODO: reports are counted and traced but not persisted to an event log consumer */
    WheapFreeReport(Report);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaHwErrorReportAbandonDeviceDriver(
    _In_ WHEA_ERROR_HANDLE ErrorHandle)
{
    PWHEAP_REPORT Report = WheapReportFromHandle(ErrorHandle);

    if (Report == NULL)
        return STATUS_INVALID_HANDLE;
    WheapFreeReport(Report);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaReportHwErrorDeviceDriver(
    _In_ ULONG ErrorSourceId,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_reads_bytes_(ErrorDataLength) PUCHAR ErrorData,
    _In_ ULONG ErrorDataLength,
    _In_ LPGUID SectionTypeGuid,
    _In_ WHEA_ERROR_SEVERITY ErrorSeverity,
    _In_ LPSTR DeviceFriendlyName)
{
    WHEA_DRIVER_BUFFER_SET BufferSet;
    WHEA_ERROR_HANDLE Handle;
    NTSTATUS Status;

    if (ErrorData == NULL || SectionTypeGuid == NULL)
        return STATUS_INVALID_PARAMETER;
    Handle = WheaCreateHwErrorReportDeviceDriver(ErrorSourceId, DeviceObject);
    if (Handle == (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID)
        return STATUS_INVALID_PARAMETER;
    Status = WheaAddHwErrorReportSectionDeviceDriver(Handle, ErrorDataLength, &BufferSet);
    if (!NT_SUCCESS(Status))
    {
        WheaHwErrorReportAbandonDeviceDriver(Handle);
        return Status;
    }
    RtlCopyMemory(BufferSet.Data, ErrorData, ErrorDataLength);
    *BufferSet.SectionTypeGuid = *SectionTypeGuid;
    if (DeviceFriendlyName != NULL)
    {
        SIZE_T Length = strnlen(DeviceFriendlyName, WHEA_GENERIC_ENTRY_TEXT_LEN);

        WheaHwErrorReportSetSectionNameDeviceDriver(&BufferSet, (ULONG)Length, (PUCHAR)DeviceFriendlyName);
    }
    WheaHwErrorReportSetSeverityDeviceDriver(Handle, ErrorSeverity);
    return WheaHwErrorReportSubmitDeviceDriver(Handle);
}

static
NTSTATUS
WheapReportDeviceDriverError(
    _In_ ULONG ErrorSourceId,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_reads_bytes_(ErrorDataLength) PUCHAR ErrorData,
    _In_ ULONG ErrorDataLength,
    _In_ LPGUID SectionTypeGuid,
    _In_ WHEA_ERROR_SEVERITY ErrorSeverity,
    _In_opt_ LPSTR DeviceFriendlyName)
{
    WHEA_DRIVER_BUFFER_SET BufferSet;
    WHEA_ERROR_HANDLE Handle;
    NTSTATUS Status;

    Handle = WheaCreateHwErrorReportDeviceDriver(ErrorSourceId, DeviceObject);
    if (Handle == (WHEA_ERROR_HANDLE)WHEA_ERROR_HANDLE_INVALID)
        return STATUS_INSUFFICIENT_RESOURCES;

    WheaHwErrorReportSetSeverityDeviceDriver(Handle, ErrorSeverity);

    Status = WheaAddHwErrorReportSectionDeviceDriver(Handle, ErrorDataLength, &BufferSet);
    if (!NT_SUCCESS(Status))
    {
        WheaHwErrorReportAbandonDeviceDriver(Handle);
        return Status;
    }

    RtlCopyMemory(BufferSet.Data, ErrorData, ErrorDataLength);
    *BufferSet.SectionTypeGuid = *SectionTypeGuid;
    if (DeviceFriendlyName != NULL)
    {
        SIZE_T Length = strnlen(DeviceFriendlyName, WHEA_GENERIC_ENTRY_TEXT_LEN);

        WheaHwErrorReportSetSectionNameDeviceDriver(&BufferSet, (ULONG)Length, (PUCHAR)DeviceFriendlyName);
    }

    return WheaHwErrorReportSubmitDeviceDriver(Handle);
}

NTSTATUS
NTAPI
WheaReportHwErrorDeviceDriverEx(
    _In_ ULONG ErrorSourceId,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_reads_bytes_(ErrorDataLength) PUCHAR ErrorData,
    _In_ ULONG ErrorDataLength,
    _In_reads_bytes_opt_(AdditionalDataLength) PUCHAR AdditionalData,
    _In_ ULONG AdditionalDataLength,
    _In_ LPGUID SectionTypeGuid,
    _In_ ULONG Reserved,
    _In_ WHEA_ERROR_SEVERITY ErrorSeverity,
    _In_opt_ LPSTR DeviceFriendlyName)
{
    /* TODO: what the eighth argument carries is not known; WheaReportHwErrorDeviceDriver passes zero */
    UNREFERENCED_PARAMETER(Reserved);
    /* TODO: the additional log data is dropped, reports having no log data buffer */
    UNREFERENCED_PARAMETER(AdditionalData);
    UNREFERENCED_PARAMETER(AdditionalDataLength);

    return WheapReportDeviceDriverError(ErrorSourceId,
                                        DeviceObject,
                                        ErrorData,
                                        ErrorDataLength,
                                        SectionTypeGuid,
                                        ErrorSeverity,
                                        DeviceFriendlyName);
}

NTSTATUS
NTAPI
WheaReportFatalHwErrorDeviceDriverEx(
    _In_ ULONG ErrorSourceId,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_reads_bytes_(ErrorDataLength) PUCHAR ErrorData,
    _In_ ULONG ErrorDataLength,
    _In_reads_bytes_opt_(AdditionalDataLength) PUCHAR AdditionalData,
    _In_ ULONG AdditionalDataLength,
    _In_ LPGUID SectionTypeGuid,
    _In_ ULONG Reserved,
    _In_ ULONG_PTR Unused,
    _In_opt_ LPSTR DeviceFriendlyName,
    _In_opt_ PVOID FatalContext)
{
    NTSTATUS Status;

    /* TODO: what the eighth, ninth and last arguments tell the fatal path is not known */
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(AdditionalData);
    UNREFERENCED_PARAMETER(Unused);
    UNREFERENCED_PARAMETER(AdditionalDataLength);
    UNREFERENCED_PARAMETER(FatalContext);

    Status = WheapReportDeviceDriverError(ErrorSourceId,
                                          DeviceObject,
                                          ErrorData,
                                          ErrorDataLength,
                                          SectionTypeGuid,
                                          WheaErrSevFatal,
                                          DeviceFriendlyName);
    if (!NT_SUCCESS(Status))
        return Status;

    /* FIXME: no error record is built for the stop */
    KeBugCheckEx(WHEA_UNCORRECTABLE_ERROR, WheaErrSrcTypeDeviceDriver, 0, ErrorSourceId, 0);
}

PWHEA_ERROR_SOURCE_DESCRIPTOR
NTAPI
WheaGetErrorSource(
    _In_ ULONG ErrorSourceId)
{
    PWHEAP_ERROR_SOURCE Source;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WheapLock, &OldIrql);
    Source = WheapFindSource(ErrorSourceId);
    KeReleaseSpinLock(&WheapLock, OldIrql);

    return (Source != NULL) ? &Source->Descriptor : NULL;
}

NTSTATUS
NTAPI
WheaReportHwError(
    _Inout_ PWHEA_ERROR_PACKET ErrorPacket)
{
    if (ErrorPacket == NULL || ErrorPacket->Signature != WHEA_ERROR_PACKET_SIGNATURE ||
        ErrorPacket->Length < sizeof(WHEA_ERROR_PACKET))
        return STATUS_INVALID_PARAMETER;
    if (ErrorPacket->ErrorSeverity == WheaErrSevFatal)
    {
        KeBugCheckEx(WHEA_UNCORRECTABLE_ERROR, (ULONG_PTR)ErrorPacket->ErrorType, (ULONG_PTR)ErrorPacket,
                     ErrorPacket->ErrorSourceId, ErrorPacket->ErrorSourceType);
    }
    if (KeGetCurrentIrql() <= DISPATCH_LEVEL)
        WheapCountError(ErrorPacket->ErrorSourceId);
    return STATUS_SUCCESS;
}

static const GUID WheapRecordCreatorGuid =
    {0xcf07c4bd, 0xb789, 0x4e18, {0xb3, 0xc4, 0x1f, 0x73, 0x2c, 0xb5, 0x71, 0x31}};

NTSTATUS
NTAPI
WheaInitializeRecordHeader(
    _Out_ PWHEA_ERROR_RECORD_HEADER Header)
{
    LARGE_INTEGER SystemTime;
    TIME_FIELDS Fields;

    if (Header == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Header, sizeof(*Header));
    Header->Signature = WHEA_ERROR_RECORD_SIGNATURE;
    Header->Revision.AsUSHORT = WHEA_ERROR_RECORD_REVISION;
    Header->SignatureEnd = WHEA_ERROR_RECORD_SIGNATURE_END;
    Header->Severity = WheaErrSevInformational;
    Header->RecordId = (ULONGLONG)InterlockedIncrement64(&WheapNextRecordId);
    Header->CreatorId = WheapRecordCreatorGuid;

    KeQuerySystemTime(&SystemTime);
    RtlTimeToTimeFields(&SystemTime, &Fields);
    Header->Timestamp.Seconds = Fields.Second;
    Header->Timestamp.Minutes = Fields.Minute;
    Header->Timestamp.Hours = Fields.Hour;
    Header->Timestamp.Day = Fields.Day;
    Header->Timestamp.Month = Fields.Month;
    Header->Timestamp.Year = Fields.Year % 100;
    Header->Timestamp.Century = Fields.Year / 100;
    Header->ValidBits.Timestamp = 1;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
WheaIsCriticalState(VOID)
{
    return FALSE;
}

BOOLEAN
NTAPI
WheaGetNotifyAllOfflinesPolicy(VOID)
{
    return TRUE;
}

VOID
NTAPI
WheaLogInternalEvent(
    _In_ PWHEA_EVENT_LOG_ENTRY Entry)
{
    ASSERT(Entry != NULL);
    UNREFERENCED_PARAMETER(Entry);
    /* TODO: internal WHEA events are not written to an event log channel */
}

VOID
NTAPI
WheaAttemptRowOffline(
    _In_ PFN_NUMBER Page,
    _In_opt_ PMEMORY_DEFECT MemDefect,
    _In_ ULONG PageCount,
    _In_ PWHEA_RECOVERY_CONTEXT Context)
{
    UNREFERENCED_PARAMETER(Page);
    UNREFERENCED_PARAMETER(MemDefect);
    UNREFERENCED_PARAMETER(PageCount);
    UNREFERENCED_PARAMETER(Context);
    /* FIXME: the memory manager cannot take physical pages offline */
}

NTSTATUS
NTAPI
WheaPrmTranslateDimmAddress(
    _Inout_ PVOID DimmAddress,
    _Out_ PUINT64 PhysicalAddress)
{
    if (DimmAddress == NULL || PhysicalAddress == NULL)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: no platform runtime mechanism handler is available to translate addresses */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
WheaPrmTranslatePhysicalAddress(
    _In_ UINT64 PhysicalAddress,
    _Out_ PVOID DimmAddress)
{
    UNREFERENCED_PARAMETER(PhysicalAddress);
    if (DimmAddress == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
WheaRegisterErrorSourceOverride(
    _In_ WHEA_ERROR_SOURCE_OVERRIDE_SETTINGS OverrideSettings,
    _In_ PWHEA_ERROR_SOURCE_CONFIGURATION OverrideConfig,
    _In_ WHEA_SIGNAL_HANDLER_OVERRIDE_CALLBACK OverrideCallback)
{
    WHEA_ERROR_SOURCE_TYPE Type = OverrideSettings.Type;

    if (Type >= WheaErrSrcTypeMax || Type == WheaErrSrcTypeDeviceDriver)
        return STATUS_INVALID_PARAMETER_1;
    if (OverrideConfig == NULL || OverrideConfig->Correct == NULL || OverrideConfig->Initialize == NULL ||
        OverrideConfig->CreateRecord == NULL || OverrideConfig->Recover == NULL || OverrideConfig->Uninitialize == NULL)
        return STATUS_INVALID_PARAMETER_2;
    if (InterlockedCompareExchangePointer((PVOID *)&WheapOverrides[Type].Callback, (PVOID)OverrideCallback, NULL) != NULL)
        return STATUS_ALREADY_REGISTERED;
    WheapOverrides[Type].Type = Type;
    WheapOverrides[Type].ErrorSourceId = WHEAP_FIRST_DRIVER_SOURCE_ID - 1 - Type;
    return STATUS_SUCCESS;
}

VOID
NTAPI
WheaUnregisterErrorSourceOverride(
    _In_ WHEA_ERROR_SOURCE_TYPE Type,
    _In_ ULONG32 OverrideErrorSourceId)
{
    UNREFERENCED_PARAMETER(OverrideErrorSourceId);
    if (Type < WheaErrSrcTypeMax)
        InterlockedExchangePointer((PVOID *)&WheapOverrides[Type].Callback, NULL);
}

BOOLEAN
NTAPI
WheaSignalHandlerOverride(
    _In_ WHEA_ERROR_SOURCE_TYPE SourceType,
    _Inout_opt_ UINT_PTR Context)
{
    WHEA_SIGNAL_HANDLER_OVERRIDE_CALLBACK Callback;

    if (SourceType >= WheaErrSrcTypeMax)
        return FALSE;
    Callback = (WHEA_SIGNAL_HANDLER_OVERRIDE_CALLBACK)ReadPointerAcquire((PVOID *)&WheapOverrides[SourceType].Callback);
    return Callback != NULL ? Callback(Context) : FALSE;
}

NTSTATUS
NTAPI
WheaRegisterInUsePageOfflineNotification(
    _In_ PFN_IN_USE_PAGE_OFFLINE_NOTIFY Callback,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    if (Callback == NULL)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchangePointer((PVOID *)&WheapOfflineCallback, (PVOID)Callback, NULL) != NULL)
        return STATUS_OBJECT_NAME_COLLISION;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WheaUnregisterInUsePageOfflineNotification(
    _In_ PFN_IN_USE_PAGE_OFFLINE_NOTIFY Callback)
{
    if (Callback == NULL ||
        InterlockedCompareExchangePointer((PVOID *)&WheapOfflineCallback, NULL, (PVOID)Callback) != (PVOID)Callback)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
WheaHighIrqlLogSelEventHandlerRegister(
    _In_ PFN_WHEA_HIGH_IRQL_LOG_SEL_EVENT_HANDLER Handler,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    if (Handler == NULL)
        return FALSE;
    return InterlockedCompareExchangePointer((PVOID *)&WheapSelHandler, (PVOID)Handler, NULL) == NULL;
}

VOID
NTAPI
WheaHighIrqlLogSelEventHandlerUnregister(VOID)
{
    InterlockedExchangePointer((PVOID *)&WheapSelHandler, NULL);
}

BOOLEAN
NTAPI
WheaIsLogSelHandlerInitialized(VOID)
{
    return ReadPointerAcquire((PVOID *)&WheapSelHandler) != NULL;
}

NTSTATUS
NTAPI
HvlRegisterWheaErrorNotification(
    _In_ PHVL_WHEA_ERROR_NOTIFICATION Callback)
{
    UNREFERENCED_PARAMETER(Callback);
    /* FIXME: LiberNT does not run as a hypervisor root partition, so no hypervisor error is ever delivered */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
HvlUnregisterWheaErrorNotification(
    _In_ PHVL_WHEA_ERROR_NOTIFICATION Callback)
{
    UNREFERENCED_PARAMETER(Callback);
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS
NTAPI
VslCreateSecureSection(
    _Out_ PHANDLE Handle,
    _In_ PEPROCESS TargetProcess,
    _In_ PMDL Mdl,
    _In_ ULONG DevicePageProtection,
    _In_ ULONG Attributes)
{
    UNREFERENCED_PARAMETER(TargetProcess);
    UNREFERENCED_PARAMETER(DevicePageProtection);
    UNREFERENCED_PARAMETER(Attributes);
    if (Handle == NULL || Mdl == NULL)
        return STATUS_INVALID_PARAMETER;
    *Handle = NULL;
    /* FIXME: virtual secure mode is not available */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
VslDeleteSecureSection(
    _In_ HANDLE GlobalHandle)
{
    UNREFERENCED_PARAMETER(GlobalHandle);
    return STATUS_NOT_SUPPORTED;
}
