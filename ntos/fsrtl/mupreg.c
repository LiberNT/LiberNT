/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Telling the multiple UNC provider that a redirector is here
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

#define FSRTL_MUP_TAG 'nuSF'

/* Registrations go to MUP one at a time */
static KSEMAPHORE FsRtlpUncSemaphore;

/* PRIVATE FUNCTIONS **********************************************************/

CODE_SEG("INIT")
VOID
NTAPI
FsRtlInitializeUncProviders(VOID)
{
    KeInitializeSemaphore(&FsRtlpUncSemaphore, 1, MAXLONG);
}

static
NTSTATUS
FsRtlpOpenDev(
    _Out_ PHANDLE Handle)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Mup");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(Handle,
                          GENERIC_WRITE,
                          &Attributes,
                          &IoStatus,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN,
                          0,
                          NULL,
                          0);
    if (NT_SUCCESS(Status))
        Status = IoStatus.Status;
    if (!NT_SUCCESS(Status))
        *Handle = INVALID_HANDLE_VALUE;
    return Status;
}

static
NTSTATUS
FsRtlpRegisterProviderWithMUP(
    _In_ HANDLE MupHandle,
    _In_ PCUNICODE_STRING RedirectorDeviceName,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_ const FSRTL_UNC_PROVIDER_REGISTRATION *Registration)
{
    PMUP_PROVIDER_REGISTRATION Message;
    IO_STATUS_BLOCK IoStatus;
    ULONG Length;
    NTSTATUS Status;

    Length = sizeof(MUP_PROVIDER_REGISTRATION) + RedirectorDeviceName->Length;
    Message = ExAllocatePoolZero(PagedPool, Length, FSRTL_MUP_TAG);
    if (Message == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Message->RedirectorDeviceName.Buffer = (PWSTR)(Message + 1);
    Message->RedirectorDeviceName.Length = RedirectorDeviceName->Length;
    Message->RedirectorDeviceName.MaximumLength = RedirectorDeviceName->Length;
    Message->DeviceObject = DeviceObject;
    Message->Registration = Registration;
    RtlCopyMemory(Message + 1, RedirectorDeviceName->Buffer, RedirectorDeviceName->Length);

    Status = ZwFsControlFile(MupHandle, NULL, NULL, NULL, &IoStatus, FSCTL_MUP_REGISTER_PROVIDER, Message, Length,
                             NULL, 0);
    if (Status == STATUS_PENDING)
    {
        ZwWaitForSingleObject(MupHandle, FALSE, NULL);
        Status = IoStatus.Status;
    }

    ExFreePoolWithTag(Message, FSRTL_MUP_TAG);
    return Status;
}

/* The routine all three registration entry points share: the handle is INVALID_HANDLE_VALUE on any failure */
static
NTSTATUS
FsRtlpRegisterUncProvider(
    _In_ PCUNICODE_STRING RedirectorDeviceName,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_ const FSRTL_UNC_PROVIDER_REGISTRATION *Registration,
    _Out_ PHANDLE MupHandle)
{
    HANDLE Handle = INVALID_HANDLE_VALUE;
    NTSTATUS Status;

    PAGED_CODE();

    if (RedirectorDeviceName == NULL || RedirectorDeviceName->Buffer == NULL ||
        RedirectorDeviceName->Length == 0 || RedirectorDeviceName->MaximumLength == 0 ||
        (Registration->Version >= MUP_REGISTRATION_VERSION_EX && DeviceObject == NULL))
    {
        *MupHandle = INVALID_HANDLE_VALUE;
        return STATUS_INVALID_PARAMETER;
    }

    KeWaitForSingleObject(&FsRtlpUncSemaphore, Executive, KernelMode, FALSE, NULL);

    Status = FsRtlpOpenDev(&Handle);
    if (NT_SUCCESS(Status))
        Status = FsRtlpRegisterProviderWithMUP(Handle, RedirectorDeviceName, DeviceObject, Registration);

    if (NT_SUCCESS(Status))
    {
        *MupHandle = Handle;
    }
    else
    {
        if (Handle != NULL && Handle != INVALID_HANDLE_VALUE)
            ZwClose(Handle);
        *MupHandle = INVALID_HANDLE_VALUE;
    }

    KeReleaseSemaphore(&FsRtlpUncSemaphore, IO_NO_INCREMENT, 1, FALSE);
    return Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
FsRtlRegisterUncProvider(
    _Out_ PHANDLE MupHandle,
    _In_ PCUNICODE_STRING RedirectorDeviceName,
    _In_ BOOLEAN MailslotsSupported)
{
    FSRTL_UNC_PROVIDER_REGISTRATION Registration;

    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Size = 8;
    Registration.Version = MUP_REGISTRATION_VERSION_LEGACY;
    if (MailslotsSupported)
        Registration.ProviderFlags |= FSRTL_UNC_PROVIDER_FLAGS_MAILSLOTS_SUPPORTED;

    return FsRtlpRegisterUncProvider(RedirectorDeviceName, NULL, &Registration, MupHandle);
}

NTSTATUS
NTAPI
FsRtlRegisterUncProviderEx(
    _Out_ PHANDLE MupHandle,
    _In_ PUNICODE_STRING RedirDevName,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG Flags)
{
    FSRTL_UNC_PROVIDER_REGISTRATION Registration;

    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Size = 8;
    Registration.Version = MUP_REGISTRATION_VERSION_EX;
    Registration.ProviderFlags = Flags;

    return FsRtlpRegisterUncProvider(RedirDevName, DeviceObject, &Registration, MupHandle);
}

NTSTATUS
NTAPI
FsRtlRegisterUncProviderEx2(
    _In_ PCUNICODE_STRING RedirDevName,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ const FSRTL_UNC_PROVIDER_REGISTRATION *Registration,
    _Out_ PHANDLE MupHandle)
{
    if (Registration->Version < FSRTL_UNC_REGISTRATION_VERSION_0200)
    {
        *MupHandle = INVALID_HANDLE_VALUE;
        return STATUS_INVALID_PARAMETER;
    }

    return FsRtlpRegisterUncProvider(RedirDevName, DeviceObject, Registration, MupHandle);
}

VOID
NTAPI
FsRtlDeregisterUncProvider(
    _In_ HANDLE Handle)
{
    PAGED_CODE();

    /* NULL, INVALID_HANDLE_VALUE and the current-thread pseudo handle are never a registration */
    if ((ULONG_PTR)Handle - 1 > (ULONG_PTR)-3)
        return;

    ZwClose(Handle);
}

/* EOF */
