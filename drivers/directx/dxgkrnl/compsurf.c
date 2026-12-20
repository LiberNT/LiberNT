/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Composition surface objects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "dxgkrnl_private.h"
#include <ndk/obfuncs.h>
#include <libernt/rddm/rxgkioctl.h>

C_ASSERT(sizeof(RXGK_COMPOSITIONSURFACE_PACKET) == RXGK_COMPOSITIONSURFACE_PACKET_V1_SIZE);

#define DXGK_COMPOSITIONOBJECT_READ        0x0001
#define DXGK_COMPOSITIONOBJECT_WRITE       0x0002
#define DXGK_COMPOSITIONOBJECT_ALL_ACCESS  (STANDARD_RIGHTS_ALL | DXGK_COMPOSITIONOBJECT_READ | DXGK_COMPOSITIONOBJECT_WRITE)
#define DXGK_COMPOSITIONOBJECT_GENERIC_ALL (STANDARD_RIGHTS_REQUIRED | DXGK_COMPOSITIONOBJECT_READ | DXGK_COMPOSITIONOBJECT_WRITE)

typedef struct _DXGKRNL_COMPOSITION_SURFACE_OBJECT
{
    ULONG Reserved;
} DXGKRNL_COMPOSITION_SURFACE_OBJECT, *PDXGKRNL_COMPOSITION_SURFACE_OBJECT;

static POBJECT_TYPE DxgkCompositionObjectType;

NTSTATUS
DxgkCompositionSurfaceInitialize(VOID)
{
    OBJECT_TYPE_INITIALIZER TypeInitializer;
    UNICODE_STRING TypeName;

    PAGED_CODE();
    if (DxgkCompositionObjectType != NULL)
        return STATUS_SUCCESS;
    RtlZeroMemory(&TypeInitializer, sizeof(TypeInitializer));
    RtlInitUnicodeString(&TypeName, L"DxgkCompositionObject");
    TypeInitializer.Length = sizeof(TypeInitializer);
    TypeInitializer.InvalidAttributes = OBJ_OPENLINK;
    TypeInitializer.GenericMapping.GenericRead = STANDARD_RIGHTS_READ | DXGK_COMPOSITIONOBJECT_READ;
    TypeInitializer.GenericMapping.GenericWrite = STANDARD_RIGHTS_WRITE | DXGK_COMPOSITIONOBJECT_WRITE;
    TypeInitializer.GenericMapping.GenericExecute = STANDARD_RIGHTS_EXECUTE;
    TypeInitializer.GenericMapping.GenericAll = DXGK_COMPOSITIONOBJECT_GENERIC_ALL;
    TypeInitializer.ValidAccessMask = DXGK_COMPOSITIONOBJECT_ALL_ACCESS;
    TypeInitializer.PoolType = NonPagedPoolNx;
    TypeInitializer.DefaultNonPagedPoolCharge = sizeof(DXGKRNL_COMPOSITION_SURFACE_OBJECT);
    TypeInitializer.UseDefaultObject = TRUE;
    TypeInitializer.SecurityRequired = TRUE;
    return ObCreateObjectType(&TypeName, &TypeInitializer, NULL, &DxgkCompositionObjectType);
}

NTSTATUS
DxgkCompositionSurfaceCreate(
    _Inout_ PRXGK_COMPOSITIONSURFACE_PACKET Packet)
{
    PDXGKRNL_COMPOSITION_SURFACE_OBJECT Surface;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Packet != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (DxgkCompositionObjectType == NULL)
        return STATUS_NOT_SUPPORTED;
    if (Packet->Size != sizeof(*Packet) || Packet->Version != RXGK_WDDM_PACKET_VERSION_1)
        return STATUS_INVALID_PARAMETER;

    Packet->Handle = (ULONGLONG)(LONGLONG)-1;
    Status = ObCreateObject(ExGetPreviousMode(), DxgkCompositionObjectType,
                            (POBJECT_ATTRIBUTES)(ULONG_PTR)Packet->ObjectAttributes, KernelMode, NULL,
                            sizeof(*Surface), 0, 0, (PVOID *)&Surface);
    if (!NT_SUCCESS(Status))
    {
        Packet->Result = Status;
        return STATUS_SUCCESS;
    }
    RtlZeroMemory(Surface, sizeof(*Surface));

    Packet->Handle = 0;
    if ((Packet->DesiredAccess & ACCESS_SYSTEM_SECURITY) &&
        ExGetPreviousMode() != KernelMode &&
        !SeSinglePrivilegeCheck(RtlConvertLongToLuid(SE_SECURITY_PRIVILEGE), UserMode))
    {
        ObDereferenceObject(Surface);
        Packet->Result = STATUS_PRIVILEGE_NOT_HELD;
        return STATUS_SUCCESS;
    }
    Status = ObInsertObject(Surface, NULL,
                            Packet->DesiredAccess & (DXGK_COMPOSITIONOBJECT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY | MAXIMUM_ALLOWED |
                                                     GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL),
                            0, NULL, &Handle);
    Packet->Result = Status;
    if (NT_SUCCESS(Status))
    {
        ASSERT(Handle != NULL);
        Packet->Handle = (ULONGLONG)(ULONG_PTR)Handle;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkReferenceCompositionObject(
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG ObjectType,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PVOID *Object)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Object != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(AccessMode == KernelMode || AccessMode == UserMode);

    *Object = NULL;
    if (DxgkCompositionObjectType == NULL)
        return STATUS_NOT_SUPPORTED;
    /* FIXME: the composition object kind in ObjectType is not checked; composition surfaces are the only kind */
    UNREFERENCED_PARAMETER(ObjectType);
    Status = ObReferenceObjectByHandle(Handle, DesiredAccess, DxgkCompositionObjectType, AccessMode, Object, NULL);
    ASSERT(NT_SUCCESS(Status) == (*Object != NULL));
    return Status;
}

VOID
DxgkReleaseCompositionObjectReference(
    _In_ PVOID Object)
{
    ASSERT(Object != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    ObDereferenceObject(Object);
}

NTSTATUS
DxgkOpenDwmHandleForCompositionObjectReference(
    _In_ PVOID Object,
    _Out_ PHANDLE Handle)
{
    PAGED_CODE();
    ASSERT(Object != NULL);
    ASSERT(Handle != NULL);

    *Handle = NULL;
    /* TODO: open a handle to the composition object for the desktop window manager */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
DxgkSetCompositionSurfaceInkCookie(
    _In_ PVOID Object,
    _In_ UINT InkCookie)
{
    PAGED_CODE();
    ASSERT(Object != NULL);

    UNREFERENCED_PARAMETER(InkCookie);
    /* TODO: keep the ink cookie of a composition surface */
    return STATUS_NOT_SUPPORTED;
}
