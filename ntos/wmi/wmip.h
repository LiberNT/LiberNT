/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WMI internal declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <ntwmi.h>

extern POBJECT_TYPE WmipGuidObjectType;

extern GENERIC_MAPPING WmipGenericMapping;

#define GUID_STRING_LENGTH 36

typedef struct _WMIP_IRP_CONTEXT
{
    LIST_ENTRY GuidObjectListHead;
} WMIP_IRP_CONTEXT, *PWMIP_IRP_CONTEXT;

typedef struct _WMIP_GUID_OBJECT
{
    KEVENT Event;
    GUID Guid;
    PIRP Irp;
    LIST_ENTRY IrpLink;
    LIST_ENTRY NotificationLink;
    WMI_NOTIFICATION_CALLBACK NotificationCallback;
    PVOID NotificationContext;
    BOOLEAN EventConsumer;
} WMIP_GUID_OBJECT, *PWMIP_GUID_OBJECT;

extern EX_PUSH_LOCK WmipNotificationLock;

extern LIST_ENTRY WmipNotificationList;

_Function_class_(DRIVER_INITIALIZE)
_IRQL_requires_same_
NTSTATUS
NTAPI
WmipDriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath);

struct _WMI_LOGGER_INFORMATION;

NTSTATUS
EtwpFindLoggerByName(
    _In_ PCUNICODE_STRING LoggerName,
    _Out_ PULONG LoggerId);

ULONG
EtwpLoggerIdFromTraceHandle(
    _In_ TRACEHANDLE TraceHandle);

NTSTATUS
EtwpQueryLoggerById(
    _In_ ULONG LoggerId,
    _Out_opt_ struct _WMI_LOGGER_INFORMATION *Information,
    _Out_opt_ PULONG EventsLogged);

NTSTATUS
EtwpCheckControlAccess(
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ BOOLEAN KernelLogger);

NTSTATUS
EtwpTraceClassicEvent(
    _In_opt_ HANDLE TraceHandle,
    _In_ ULONG FieldSize,
    _In_ PVOID Fields,
    _In_ KPROCESSOR_MODE PreviousMode);

TRACEHANDLE
EtwpTraceHandleFromLoggerId(
    _In_ ULONG LoggerId);

NTSTATUS
NTAPI
EtwpInitializeRegistrations(VOID);

NTSTATUS
NTAPI
EtwpInitializeConsumers(VOID);

VOID
NTAPI
EtwpCreateActivityId(
    _Out_ PGUID ActivityId);

NTSTATUS
NTAPI
WmipInitializeGuidObjectType(VOID);

NTSTATUS
NTAPI
WmipOpenGuidObject(
    _In_ LPCGUID Guid,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PHANDLE OutGuidObjectHandle,
    _Outptr_ PVOID *OutGuidObject);

NTSTATUS
NTAPI
WmipOpenGuidObjectByName(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PHANDLE OutGuidObjectHandle,
    _Outptr_ PVOID *OutGuidObject);

NTSTATUS
NTAPI
WmipAllocateInstanceIds(
    _In_ LPCGUID Guid,
    _In_ ULONG InstanceCount,
    _Out_ PULONG FirstInstanceId);

NTSTATUS
NTAPI
WmipDeviceObjectToInstanceName(
    _In_ LPCGUID Guid,
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PUNICODE_STRING InstanceName);

NTSTATUS
NTAPI
WmipExecuteMethod(
    _In_ LPCGUID Guid,
    _In_ PCUNICODE_STRING InstanceName,
    _In_ ULONG MethodId,
    _In_ ULONG InBufferSize,
    _Inout_ PULONG OutBufferSize,
    _Inout_ PUCHAR InOutBuffer);

VOID
NTAPI
WmipGuidObjectCreated(
    _In_ LPCGUID Guid);

VOID
NTAPI
WmipGuidObjectDeleted(
    _In_ PWMIP_GUID_OBJECT GuidObject);

VOID
NTAPI
WmipInitializeProviders(VOID);

BOOLEAN
WmipIsGuidRegistered(
    _In_ LPCGUID Guid);

PWNODE_HEADER
NTAPI
WmipNameEventInstance(
    _In_ PWNODE_HEADER Wnode);

NTSTATUS
NTAPI
WmipQueryAllData(
    _In_ LPCGUID Guid,
    _Inout_ PULONG InOutBufferSize,
    _Out_opt_ PVOID OutBuffer);

NTSTATUS
NTAPI
WmipQuerySingleInstance(
    _In_ LPCGUID Guid,
    _In_ PCUNICODE_STRING InstanceName,
    _Inout_ PULONG InOutBufferSize,
    _Out_opt_ PVOID OutBuffer);

VOID
NTAPI
WmipSetEventConsumer(
    _In_ PWMIP_GUID_OBJECT GuidObject,
    _In_ BOOLEAN Consumer);

VOID
NTAPI
WmipCaptureSMBiosFromLoader(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock);

NTSTATUS
NTAPI
WmipQueryRawSMBiosTables(
    _Inout_ ULONG *InOutBufferSize,
    _Out_opt_ PVOID OutBuffer);

BOOLEAN
NTAPI
WmipIsDataBlockRegistered(
    _In_ LPCGUID Guid);

ULONG
EtwpCollectKernelProviderGuids(
    _Out_writes_opt_(Capacity) GUID *Guids,
    _In_ ULONG Capacity);

NTSTATUS
EtwpEnumTraceGuidList(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode);

ULONG
EtwpEnumerateLoggers(
    _Out_writes_to_(Count, return) PULONG LoggerIds,
    _In_ ULONG Count);

NTSTATUS
EtwpGetTraceGuidInfo(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode);

VOID
EtwpInitializeEnable(VOID);

ULONG
EtwpLookupEnables(
    _In_ LPCGUID ProviderId,
    _Out_writes_to_(Capacity, return) PETW_SESSION_ENABLE Sessions,
    _In_ ULONG Capacity);

VOID
EtwpNotifyRegistrations(
    _In_ LPCGUID Guid,
    _In_ ULONG ControlCode,
    _In_ const ETW_SESSION_ENABLE *Session);

NTSTATUS
EtwpQueryRegistrationState(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
EtwpAckRegistrationState(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
EtwpWaitForRegistrations(
    _In_ LPCGUID Guid,
    _In_ ULONG Timeout,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
EtwpEnableGuid(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
EtwpSetPeriodicCapture(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
EtwpQueryProfileSources(
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
EtwpTraceEventRecord(
    _In_opt_ HANDLE TraceHandle,
    _In_ ULONG InfoSize,
    _In_ PVOID Info,
    _In_ KPROCESSOR_MODE PreviousMode);

VOID
EtwpLoggerStopped(
    _In_ ULONG LoggerId);

NTSTATUS
EtwpRegisterGuid(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode);

NTSTATUS
NTAPI
WmipSetInstance(
    _In_ LPCGUID Guid,
    _In_ PCUNICODE_STRING InstanceName,
    _In_ BOOLEAN SingleItem,
    _In_ ULONG DataItemId,
    _In_ ULONG Version,
    _In_ ULONG ValueBufferSize,
    _In_reads_bytes_(ValueBufferSize) PVOID ValueBuffer);
