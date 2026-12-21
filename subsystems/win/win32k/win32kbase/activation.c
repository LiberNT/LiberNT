/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Activation objects: the objects that name an application view for activation and foreground handover
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <pseh/pseh2.h>

#define W32K_ACTIVATION_SIGNATURE 'tcAW'

/* FIXME: the access an activation handle is opened with is not measured; read and write stand in */
#define W32K_ACTIVATION_ACCESS (READ_CONTROL | 0x3)

/* FIXME: the configuration classes and their sizes are not measured; each class keeps up to this many bytes */
#define W32K_ACTIVATION_CLASSES 8
#define W32K_ACTIVATION_CONFIG_MAX 0x40

extern DECLSPEC_IMPORT POBJECT_TYPE ExActivationObjectType;

typedef struct _W32K_ACTIVATION_OBJECT
{
    ULONG Signature;
    HWND Window;
    DWORD Flags;
    HWND ForegroundRedirection;
    ULONG ConfigurationSize[W32K_ACTIVATION_CLASSES];
    UCHAR Configuration[W32K_ACTIVATION_CLASSES][W32K_ACTIVATION_CONFIG_MAX];
} W32K_ACTIVATION_OBJECT, *PW32K_ACTIVATION_OBJECT;

static
NTSTATUS
W32kReferenceActivationObject(
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK Access,
    _Out_ PW32K_ACTIVATION_OBJECT *Object)
{
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(Handle, Access, ExActivationObjectType, UserMode, (PVOID *)Object, NULL);
    if (NT_SUCCESS(Status))
        ASSERT((*Object)->Signature == W32K_ACTIVATION_SIGNATURE);
    return Status;
}

static
BOOL
W32kActivationFailed(
    _In_ NTSTATUS Status)
{
    W32kSetLastNtError(Status);
    return FALSE;
}

/* TODO: activation objects do not take part in activation yet; each one keeps its window, flags and configuration */
/* FIXME: the arguments are not measured: the window, flags and the place for the handle stand in */
BOOL
APIENTRY
NtUserCreateActivationObject(
    _In_opt_ HWND Window,
    _In_ DWORD Flags,
    _Out_ PHANDLE UserHandle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PW32K_ACTIVATION_OBJECT Object;
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Handle;

    PAGED_CODE();

    if (UserHandle == NULL)
        return W32kActivationFailed(STATUS_INVALID_PARAMETER);
    if (Window != NULL)
    {
        W32kEnterUserShared();
        if (W32kValidateUserHandle(Window, W32kUserWindow) == NULL)
            Status = STATUS_INVALID_HANDLE;
        W32kLeaveUser();
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
    }

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    Status = ObCreateObject(KernelMode, ExActivationObjectType, &ObjectAttributes, UserMode, NULL,
                            sizeof(*Object), 0, 0, (PVOID *)&Object);
    if (!NT_SUCCESS(Status))
        return W32kActivationFailed(Status);
    RtlZeroMemory(Object, sizeof(*Object));
    Object->Signature = W32K_ACTIVATION_SIGNATURE;
    Object->Window = Window;
    Object->Flags = Flags;

    Status = ObInsertObject(Object, NULL, W32K_ACTIVATION_ACCESS, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
        return W32kActivationFailed(Status);
    _SEH2_TRY
    {
        ProbeForWrite(UserHandle, sizeof(*UserHandle), sizeof(ULONG));
        *UserHandle = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Handle, UserMode);
        return W32kActivationFailed(Status);
    }
    return TRUE;
}

/* FIXME: the arguments are not measured: the handle, a class, its data and size stand in; the fifth is ignored */
BOOL
APIENTRY
NtUserConfigureActivationObject(
    _In_ HANDLE Handle,
    _In_ DWORD InfoClass,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _In_ DWORD Reserved)
{
    UCHAR Captured[W32K_ACTIVATION_CONFIG_MAX];
    PW32K_ACTIVATION_OBJECT Object;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Reserved);
    if (InfoClass >= W32K_ACTIVATION_CLASSES || Size > sizeof(Captured) || (Size != 0 && Data == NULL))
        return W32kActivationFailed(STATUS_INVALID_PARAMETER);
    RtlZeroMemory(Captured, sizeof(Captured));
    if (Size != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead(Data, Size, sizeof(UCHAR));
            RtlCopyMemory(Captured, Data, Size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            return W32kActivationFailed(Status);
    }
    Status = W32kReferenceActivationObject(Handle, 0x2, &Object);
    if (!NT_SUCCESS(Status))
        return W32kActivationFailed(Status);
    W32kEnterUserExclusive();
    RtlCopyMemory(Object->Configuration[InfoClass], Captured, sizeof(Captured));
    Object->ConfigurationSize[InfoClass] = Size;
    W32kLeaveUser();
    ObDereferenceObject(Object);
    return TRUE;
}

/* FIXME: whether the object outlives its other handles is not measured; the handle is closed */
BOOL
APIENTRY
NtUserDestroyActivationObject(
    _In_ HANDLE Handle)
{
    PW32K_ACTIVATION_OBJECT Object;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kReferenceActivationObject(Handle, 0, &Object);
    if (!NT_SUCCESS(Status))
        return W32kActivationFailed(Status);
    ObDereferenceObject(Object);
    Status = ObCloseHandle(Handle, UserMode);
    if (!NT_SUCCESS(Status))
        return W32kActivationFailed(Status);
    return TRUE;
}

/* TODO: the foreground is not handed to the redirection window when the object is activated; the window is only kept */
BOOL
APIENTRY
NtUserSetForegroundRedirectionForActivationObject(
    _In_ HANDLE Handle,
    _In_opt_ HWND Window)
{
    PW32K_ACTIVATION_OBJECT Object;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kReferenceActivationObject(Handle, 0x2, &Object);
    if (!NT_SUCCESS(Status))
        return W32kActivationFailed(Status);
    W32kEnterUserExclusive();
    if (Window != NULL && W32kValidateUserHandle(Window, W32kUserWindow) == NULL)
    {
        W32kLeaveUser();
        ObDereferenceObject(Object);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Object->ForegroundRedirection = Window;
    W32kLeaveUser();
    ObDereferenceObject(Object);
    return TRUE;
}
