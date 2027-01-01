/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Persistent memory, driver proxy, stream identifier, container notification and partition entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

#define IOP_CONTAINER_TAG 'nCoI'

#ifndef DEVICE_RESET_KEEP_STACK
#define DEVICE_RESET_RESERVED_0 0x1
#define DEVICE_RESET_RESERVED_1 0x2
#define DEVICE_RESET_KEEP_STACK 0x4
#endif

typedef struct _IOP_CONTAINER_REGISTRATION
{
    LIST_ENTRY Links;
    IO_CONTAINER_NOTIFICATION_CLASS Class;
    PIO_CONTAINER_NOTIFICATION_FUNCTION Callback;
    IO_SESSION_STATE_NOTIFICATION Notification;
} IOP_CONTAINER_REGISTRATION, *PIOP_CONTAINER_REGISTRATION;

static LIST_ENTRY IopContainerRegistrations = { &IopContainerRegistrations, &IopContainerRegistrations };
static KSPIN_LOCK IopContainerLock;

/* FIXME: no kernel soft-restart provider is registered, so no memory survives a restart */

NTSTATUS
NTAPI
IoReserveKsrPersistentMemory(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ SIZE_T Size,
    _In_ ULONG Flags,
    _Out_ PVOID *DataHandle)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);
    UNREFERENCED_PARAMETER(Flags);

    if (DataHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *DataHandle = NULL;
    if (DriverObject == NULL || Size == 0)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
IoReserveKsrPersistentMemoryEx(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PUNICODE_STRING PhysicalDeviceId,
    _In_opt_ PUSHORT DataTag,
    _In_ ULONG DataVersion,
    _In_ SIZE_T Size,
    _In_ ULONG Flags,
    _Out_ PVOID *DataHandle)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceId);
    UNREFERENCED_PARAMETER(DataTag);
    UNREFERENCED_PARAMETER(DataVersion);
    return IoReserveKsrPersistentMemory(DriverObject, PhysicalDeviceObject, Size, Flags, DataHandle);
}

NTSTATUS
NTAPI
IoWriteKsrPersistentMemory(
    _In_ PVOID DataHandle,
    _In_reads_bytes_(Size) PVOID Buffer,
    _In_ SIZE_T Size)
{
    UNREFERENCED_PARAMETER(DataHandle);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Size);

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);
    /* FIXME: no persistent memory is reserved across soft restarts, so no handle is ever valid */
    return STATUS_INVALID_PARAMETER_1;
}

NTSTATUS
NTAPI
IoQueryKsrPersistentMemorySize(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _Out_ PSIZE_T BufferSize)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);

    if (DriverObject == NULL || BufferSize == NULL)
        return STATUS_INVALID_PARAMETER;
    *BufferSize = 0;
    return STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
IoQueryKsrPersistentMemorySizeEx(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PUNICODE_STRING PhysicalDeviceId,
    _In_opt_ PUSHORT DataTag,
    _Out_opt_ PULONG DataVersion,
    _Out_ PSIZE_T BufferSize)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceId);
    UNREFERENCED_PARAMETER(DataTag);

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);
    if (DataVersion != NULL)
        *DataVersion = 0;
    return IoQueryKsrPersistentMemorySize(DriverObject, PhysicalDeviceObject, BufferSize);
}

NTSTATUS
NTAPI
IoAcquireKsrPersistentMemory(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _Out_writes_bytes_(*Size) PVOID Buffer,
    _Inout_ PSIZE_T Size)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);

    if (DriverObject == NULL || Buffer == NULL || Size == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
IoAcquireKsrPersistentMemoryEx(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PUNICODE_STRING PhysicalDeviceId,
    _In_opt_ PUSHORT DataTag,
    _Out_opt_ PULONG DataVersion,
    _Out_writes_bytes_(*Size) PVOID Buffer,
    _Inout_ PSIZE_T Size)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);
    UNREFERENCED_PARAMETER(PhysicalDeviceId);
    UNREFERENCED_PARAMETER(DataTag);

    if (DataVersion != NULL)
        *DataVersion = 0;
    return IoAcquireKsrPersistentMemory(DriverObject, PhysicalDeviceObject, Buffer, Size);
}

NTSTATUS
NTAPI
IoMapKsrPersistentMemoryEx(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PUNICODE_STRING PhysicalDeviceId,
    _In_opt_ PUSHORT DataTag,
    _Out_opt_ PULONG DataVersion,
    _Out_ PVOID *DataHandle)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);
    UNREFERENCED_PARAMETER(PhysicalDeviceId);
    UNREFERENCED_PARAMETER(DataTag);

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);
    if (DataVersion != NULL)
        *DataVersion = 0;
    if (DataHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *DataHandle = NULL;
    if (DriverObject == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
IoGetKsrPersistentMemoryBuffer(
    _In_ PVOID DataHandle,
    _Out_ PVOID *BufferPtr,
    _Out_ PSIZE_T BufferSize)
{
    UNREFERENCED_PARAMETER(DataHandle);
    UNREFERENCED_PARAMETER(BufferPtr);
    UNREFERENCED_PARAMETER(BufferSize);

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);
    /* FIXME: no persistent memory is reserved across soft restarts, so no handle is ever valid */
    return STATUS_INVALID_PARAMETER_1;
}

NTSTATUS
NTAPI
IoFreeKsrPersistentMemory(
    _In_ PVOID DataHandle)
{
    UNREFERENCED_PARAMETER(DataHandle);

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);
    /* FIXME: no persistent memory is reserved across soft restarts, so no handle is ever valid */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
IoEnumerateKsrPersistentMemoryEx(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PUNICODE_STRING PhysicalDeviceId,
    _In_ PIO_PERSISTED_MEMORY_ENUMERATION_CALLBACK Callback,
    _In_ PVOID CallbackContext)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);
    UNREFERENCED_PARAMETER(PhysicalDeviceId);
    UNREFERENCED_PARAMETER(CallbackContext);

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        KeBugCheckEx(DRIVER_VIOLATION, 1, KeGetCurrentIrql(), 0, 0);
    if (DriverObject == NULL || Callback == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

/* FIXME: drivers are never hot-swapped behind a proxy, so the proxy routines refuse every request */

NTSTATUS
NTAPI
IoCreateDriverProxyExtension(
    _In_opt_ PDRIVER_OBJECT OwningDriverObject,
    _In_ DRIVER_PROXY_EXTENSION_CREATION_FLAGS Flags,
    _Out_ PDRIVER_PROXY_EXTENSION *DriverProxyExtension)
{
    UNREFERENCED_PARAMETER(OwningDriverObject);

    if (DriverProxyExtension == NULL)
        return STATUS_INVALID_PARAMETER;
    UNREFERENCED_PARAMETER(Flags);
    *DriverProxyExtension = NULL;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
IoRegisterDriverProxyEndpoints(
    _In_ PDRIVER_PROXY_EXTENSION DriverProxyExtension,
    _Inout_count_(Count) PDRIVER_PROXY_ENDPOINT_INFORMATION EndpointInfo,
    _In_ ULONG Count,
    _In_opt_ PDRIVER_PROXY_REGISTER_CALLBACK PhasedCallback,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(PhasedCallback);
    UNREFERENCED_PARAMETER(Context);

    if (DriverProxyExtension == NULL || EndpointInfo == NULL || Count == 0)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

PDRIVER_PROXY_WRAPPED_ENDPOINT_FUNCTION
NTAPI
IoGetDriverProxyEndpointWrapper(
    _In_ PDRIVER_PROXY_EXTENSION DriverProxyExtension,
    _In_ DRIVER_PROXY_ENDPOINT_FUNCTION_ID FunctionId)
{
    UNREFERENCED_PARAMETER(DriverProxyExtension);
    UNREFERENCED_PARAMETER(FunctionId);
    return NULL;
}

NTSTATUS
NTAPI
IofGetDriverProxyWrapperFromEndpoint(
    _In_ PDRIVER_PROXY_EXTENSION DriverProxyExtension,
    _In_ PDRIVER_PROXY_ENDPOINT_FUNCTION Endpoint,
    _Out_ PDRIVER_PROXY_WRAPPED_ENDPOINT_FUNCTION *Wrapper)
{
    UNREFERENCED_PARAMETER(DriverProxyExtension);
    UNREFERENCED_PARAMETER(Endpoint);
    UNREFERENCED_PARAMETER(Wrapper);
    return STATUS_NOT_IMPLEMENTED;
}

VOID
NTAPI
IoGetDriverProxyFeatures(
    _In_opt_ PDRIVER_OBJECT DriverObject,
    _Out_ PDRIVER_PROXY_FEATURE_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(DriverObject);
    Flags->AsUlong = 0;
}

NTSTATUS
NTAPI
IoDriverProxyCreateHotSwappableWorkerThread(
    _In_ PDRIVER_PROXY_EXTENSION DriverProxyExtension,
    _Out_ PHANDLE ThreadHandle,
    _In_ ULONG DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ HANDLE ProcessHandle,
    _Out_opt_ PCLIENT_ID ClientId,
    _In_ PDRIVER_PROXY_HOTSWAP_WORKER_ROUTINE_START_CONTEXT WorkerStartContext)
{
    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(ObjectAttributes);
    UNREFERENCED_PARAMETER(ProcessHandle);
    UNREFERENCED_PARAMETER(ClientId);

    if (ThreadHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *ThreadHandle = NULL;
    if (DriverProxyExtension == NULL || WorkerStartContext == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

/* FIXME: no file system asks for per-stream identifiers, so none is ever allocated */

NTSTATUS
NTAPI
IoAllocateSfioStreamIdentifier(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG Length,
    _In_ PVOID Signature,
    _Out_ PVOID *StreamIdentifier)
{
    if (FileObject == NULL)
        return STATUS_INVALID_PARAMETER_1;
    if (Length == 0 || Length > 0xFFFFFFDF)
        return STATUS_INVALID_PARAMETER_2;
    if (Signature == NULL)
        return STATUS_INVALID_PARAMETER_3;
    ASSERT(StreamIdentifier != NULL);
    *StreamIdentifier = NULL;
    /* FIXME: stream identifiers are not kept in the file object extension */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
IoFreeSfioStreamIdentifier(
    _In_ PFILE_OBJECT FileObject,
    _In_ PVOID Signature)
{
    if (FileObject == NULL || Signature == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_FOUND;
}

PVOID
NTAPI
IoGetSfioStreamIdentifier(
    _In_ PFILE_OBJECT FileObject,
    _In_ PVOID Signature)
{
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(Signature);
    return NULL;
}

NTSTATUS
NTAPI
IoRegisterContainerNotification(
    _In_ IO_CONTAINER_NOTIFICATION_CLASS NotificationClass,
    _In_ PIO_CONTAINER_NOTIFICATION_FUNCTION CallbackFunction,
    _In_reads_bytes_opt_(NotificationInformationLength) PVOID NotificationInformation,
    _In_ ULONG NotificationInformationLength,
    _Out_ PVOID CallbackRegistration)
{
    PIOP_CONTAINER_REGISTRATION Registration;
    PIO_SESSION_STATE_NOTIFICATION Notification = NotificationInformation;
    KIRQL OldIrql;

    PAGED_CODE();

    if (CallbackRegistration == NULL)
        return STATUS_INVALID_PARAMETER;
    *(PVOID *)CallbackRegistration = NULL;
    if (NotificationClass != IoSessionStateNotification)
        return STATUS_INVALID_PARAMETER_1;
    if (Notification == NULL || NotificationInformationLength != sizeof(IO_SESSION_STATE_NOTIFICATION) ||
        Notification->Size != sizeof(IO_SESSION_STATE_NOTIFICATION))
        return STATUS_INVALID_PARAMETER_4;
    if (CallbackFunction == NULL || Notification->Flags != 0 || Notification->IoObject == NULL ||
        (Notification->EventMask & ~IO_SESSION_STATE_VALID_EVENT_MASK))
        return STATUS_INVALID_PARAMETER;

    Registration = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Registration), IOP_CONTAINER_TAG);
    if (Registration == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Registration->Class = NotificationClass;
    Registration->Callback = CallbackFunction;
    Registration->Notification = *Notification;
    ObReferenceObject(Notification->IoObject);

    KeAcquireSpinLock(&IopContainerLock, &OldIrql);
    InsertTailList(&IopContainerRegistrations, &Registration->Links);
    KeReleaseSpinLock(&IopContainerLock, OldIrql);

    /* TODO: session creation, connection and logon changes are not delivered to the registered routines */
    *(PVOID *)CallbackRegistration = Registration;
    return STATUS_SUCCESS;
}

VOID
NTAPI
IoUnregisterContainerNotification(
    _In_ PVOID CallbackRegistration)
{
    PIOP_CONTAINER_REGISTRATION Registration = CallbackRegistration;
    PLIST_ENTRY Link;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    PAGED_CODE();

    if (Registration == NULL)
        return;
    KeAcquireSpinLock(&IopContainerLock, &OldIrql);
    for (Link = IopContainerRegistrations.Flink; Link != &IopContainerRegistrations; Link = Link->Flink)
    {
        if (Link == &Registration->Links)
        {
            RemoveEntryList(Link);
            Found = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&IopContainerLock, OldIrql);
    ASSERT(Found);
    if (!Found)
        return;
    ObDereferenceObject(Registration->Notification.IoObject);
    ExFreePoolWithTag(Registration, IOP_CONTAINER_TAG);
}

NTSTATUS
NTAPI
IoGetContainerInformation(
    _In_ IO_CONTAINER_INFORMATION_CLASS InformationClass,
    _In_opt_ PVOID ContainerObject,
    _Inout_updates_bytes_opt_(BufferLength) PVOID Buffer,
    _In_ ULONG BufferLength)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(ContainerObject);
    UNREFERENCED_PARAMETER(Buffer);

    if (InformationClass != IoSessionStateInformation)
        return STATUS_INVALID_PARAMETER_1;
    if (BufferLength < sizeof(IO_SESSION_STATE_INFORMATION))
        return STATUS_INVALID_PARAMETER_4;
    /* FIXME: no session object keeps its IO_SESSION_STATE, so no session can be described */
    return STATUS_INVALID_PARAMETER_2;
}

NTSTATUS
NTAPI
IoGetBootDiskInformationLite(
    _Outptr_ PBOOTDISK_INFORMATION_LITE *BootDiskInformation)
{
    PAGED_CODE();

    if (ExpInitializationPhase >= 2)
        return STATUS_TOO_LATE;
    if (BootDiskInformation == NULL)
        return STATUS_INVALID_PARAMETER;
    *BootDiskInformation = NULL;
    /* FIXME: boot-start drivers get no boot and system disk list from the loader block yet */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
IoReplacePartitionUnit(
    _In_ PDEVICE_OBJECT TargetPdo,
    _In_ PDEVICE_OBJECT SparePdo,
    _In_ ULONG Flags)
{
    PAGED_CODE();

    if (TargetPdo == NULL || SparePdo == NULL || TargetPdo == SparePdo || Flags != 0)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: hot replacement of memory and processor partition units is not supported */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
IoRequestDeviceRemovalForReset(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ ULONG Flags)
{
    PAGED_CODE();

    if (PhysicalDeviceObject == NULL || IopGetDeviceNode(PhysicalDeviceObject) == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Flags & ~(ULONG)(DEVICE_RESET_RESERVED_0 | DEVICE_RESET_RESERVED_1 | DEVICE_RESET_KEEP_STACK))
        return STATUS_INVALID_PARAMETER;
    IoInvalidateDeviceState(PhysicalDeviceObject);
    /* TODO: the device stack is not torn down and rebuilt for a function-level reset */
    return STATUS_SUCCESS;
}

/* Observed on Windows 11: the driver object flag a registered priority callback sets, and eight callbacks at most */
#define IOP_DRVO_PRIORITY_CALLBACK 0x00000200
#define IOP_PRIORITY_CALLBACK_COUNT 8

typedef struct _IOP_PRIORITY_CALLBACK
{
    PDRIVER_OBJECT DriverObject;
    PDRIVER_PRIORITY_CALLBACK Callback;
} IOP_PRIORITY_CALLBACK;

static EX_PUSH_LOCK IopPriorityCallbackLock;
static IOP_PRIORITY_CALLBACK IopPriorityCallbacks[IOP_PRIORITY_CALLBACK_COUNT];

NTSTATUS
NTAPI
IoRegisterPriorityCallback(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDRIVER_PRIORITY_CALLBACK Callback)
{
    NTSTATUS Status = STATUS_INVALID_PARAMETER;
    ULONG i;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&IopPriorityCallbackLock);

    if (DriverObject->Flags & IOP_DRVO_PRIORITY_CALLBACK)
    {
        Status = STATUS_ALREADY_REGISTERED;
    }
    else
    {
        for (i = 0; i < IOP_PRIORITY_CALLBACK_COUNT; i++)
        {
            if (IopPriorityCallbacks[i].DriverObject != NULL) continue;

            IopPriorityCallbacks[i].DriverObject = DriverObject;
            IopPriorityCallbacks[i].Callback = Callback;
            InterlockedOr((PLONG)&DriverObject->Flags, IOP_DRVO_PRIORITY_CALLBACK);
            Status = STATUS_SUCCESS;
            break;
        }
    }

    ExReleasePushLockExclusive(&IopPriorityCallbackLock);
    KeLeaveCriticalRegion();
    return Status;
}

VOID
NTAPI
IoUnregisterPriorityCallback(
    _In_ PDRIVER_OBJECT DriverObject)
{
    ULONG i;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&IopPriorityCallbackLock);

    if (DriverObject->Flags & IOP_DRVO_PRIORITY_CALLBACK)
    {
        for (i = 0; i < IOP_PRIORITY_CALLBACK_COUNT; i++)
        {
            if (IopPriorityCallbacks[i].DriverObject != DriverObject) continue;

            IopPriorityCallbacks[i].DriverObject = NULL;
            IopPriorityCallbacks[i].Callback = NULL;
            break;
        }

        InterlockedAnd((PLONG)&DriverObject->Flags, ~IOP_DRVO_PRIORITY_CALLBACK);
    }

    ExReleasePushLockExclusive(&IopPriorityCallbackLock);
    KeLeaveCriticalRegion();
}

NTSTATUS
NTAPI
IoBoostThreadIo(
    _In_ PETHREAD Thread,
    _In_ IO_PRIORITY_HINT TargetPriority,
    _In_ BOOLEAN Unboost,
    _In_ ULONG Flags)
{
    if (Flags != 0)
        return STATUS_INVALID_PARAMETER;

    if (Unboost)
    {
        ASSERT(Thread->IoBoostCount != 0);
        InterlockedDecrement((PLONG)&Thread->IoBoostCount);
        return STATUS_SUCCESS;
    }

    /* TODO: when the registered drivers are called is not known; none is for a thread whether or not it has a request pending with one */
    UNREFERENCED_PARAMETER(TargetPriority);

    InterlockedIncrement((PLONG)&Thread->IoBoostCount);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoConvertFileHandleToKernelHandle(
    _In_opt_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ BOOLEAN OverrideAccessCheck,
    _Out_ HANDLE *KernelHandle)
{
    OBJECT_HANDLE_INFORMATION HandleInformation;
    PFILE_OBJECT FileObject;
    PFILE_OBJECT Duplicated;
    HANDLE NewHandle;
    NTSTATUS Status;

    PAGED_CODE();

    *KernelHandle = NULL;

    if (Handle == NULL)
        return STATUS_SUCCESS;

    Status = ObReferenceObjectByHandle(Handle, 0, IoFileObjectType, PreviousMode, (PVOID *)&FileObject, &HandleInformation);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!OverrideAccessCheck && (DesiredAccess & ~HandleInformation.GrantedAccess) != 0)
    {
        ObDereferenceObject(FileObject);
        return STATUS_ACCESS_DENIED;
    }

    Status = ObDuplicateObject(PsGetCurrentProcess(),
                               Handle,
                               PsInitialSystemProcess,
                               &NewHandle,
                               DesiredAccess,
                               OBJ_KERNEL_HANDLE,
                               0,
                               KernelMode);
    if (NT_SUCCESS(Status))
    {
        /* The handle may have been closed and reused between the two looks at it */
        Status = ObReferenceObjectByHandle(NewHandle, 0, IoFileObjectType, KernelMode, (PVOID *)&Duplicated, NULL);
        if (!NT_SUCCESS(Status))
        {
            ObCloseHandle(NewHandle, KernelMode);
        }
        else
        {
            if (Duplicated == FileObject)
            {
                *KernelHandle = NewHandle;
            }
            else
            {
                Status = STATUS_OBJECT_TYPE_MISMATCH;
                ObCloseHandle(NewHandle, KernelMode);
            }

            ObDereferenceObject(Duplicated);
        }
    }

    ObDereferenceObject(FileObject);
    return Status;
}
